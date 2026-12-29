#include "imageeditor.h"
#include "Pixels.h"
#include "imageprovider.h"
#include "controlled_memory.h"
#include "Sidecar.h"
#include <QCoreApplication>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTimer>
#include <QCryptographicHash>
#include <QJsonDocument>
#include <QJsonObject>
#include <QDataStream>
#include <QElapsedTimer>
#include <atomic>
#include "synthetic_dcp.h"

#include <iostream>

namespace {
bool settle(ImageEditor &editor)
{
    QEventLoop loop;
    QElapsedTimer idle;
    QTimer poll;
    QObject::connect(&poll,&QTimer::timeout,&loop,[&] {
        if (!editor.hasImage() || editor.busy() || editor.imageSource().isEmpty()) {
            idle.invalidate();
        } else if (!idle.isValid()) {
            idle.start();
        } else if (idle.elapsed() >= 150) {
            loop.quit();
        }
    });
    poll.start(10);
    QTimer::singleShot(60000,&loop,&QEventLoop::quit);
    loop.exec();
    return editor.hasImage() && !editor.busy() && !editor.imageSource().isEmpty();
}
bool write(const QString &path, const QByteArray &bytes)
{
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(bytes)==bytes.size();
}

QByteArray matrixDcp(int numerator)
{
    QByteArray bytes;
    QDataStream stream(&bytes, QIODevice::WriteOnly);
    stream.setByteOrder(QDataStream::LittleEndian);
    stream.writeRawData("II", 2);
    stream << quint16(0x4352) << quint32(8) << quint16(1);
    stream << quint16(50964) << quint16(10) << quint32(9) << quint32(26) << quint32(0);
    for (int row = 0; row < 3; ++row)
        for (int col = 0; col < 3; ++col)
            stream << qint32(row == col ? numerator : 0) << qint32(2);
    return bytes;
}
}

int main(int argc,char **argv)
{
    QCoreApplication app(argc,argv);
    QCoreApplication::setOrganizationName(QStringLiteral("IPR-tests"));
    QCoreApplication::setApplicationName(QStringLiteral("editor-raw-development-%1").arg(QCoreApplication::applicationPid()));
    QStandardPaths::setTestModeEnabled(true);   // the remembered profile searches of the user stay
    {
        ImageProvider defaultsProvider;
        ImageEditor defaults(&defaultsProvider);
        if (defaults.rawNormalizationManifest().isEmpty() ||
            !QFileInfo(defaults.rawNormalizationManifest()).isFile() || !defaults.rawNormalizationEnabled()) return 1;
    }
    QTemporaryDir dir;
    if (!dir.isValid()) return 1;
    if (argc == 4) {
        // Private corpus validation uses a temporary RAW copy, so the editor
        // cannot create or overwrite the user's original sidecar.
        const QString copy=dir.filePath(QFileInfo(argv[1]).fileName());
        if (!QFile::copy(QString::fromLocal8Bit(argv[1]),copy)) return 2;
        ImageProvider provider;
        ImageEditor editor(&provider);
        editor.loadImage(QUrl::fromLocalFile(copy));
        if (!settle(editor)) return 3;
        editor.setRawNormalizationEnabled(false);
        if (!settle(editor)) return 3;
        QString neutral;
        QString alternate;
        for (const auto &value:editor.cameraProfiles()) {
            const auto item=value.toMap();
            if (item["name"].toString().endsWith(" Camera Neutral"))
                neutral=item["path"].toString();
            else if (!item["path"].toString().isEmpty())
                alternate=item["path"].toString();
        }
        if (neutral.isEmpty()) return 4;
        const bool fastAvailable = editor.rawProfileFastPathAvailable();
        qint64 profileChangeMs = -1;
        if (fastAvailable && !alternate.isEmpty()) {
            QElapsedTimer timer;
            timer.start();
            editor.setCameraProfile(alternate);
            if (!settle(editor) || !editor.rawProfileFastPathAvailable()) return 11;
            profileChangeMs = timer.elapsed();
        }
        editor.setCameraProfile(neutral);
        if (!settle(editor)) return 5;
        const auto pixelsHash=[](const QImage &image) {
            return QString::fromLatin1(QCryptographicHash::hash(
                QByteArray(reinterpret_cast<const char *>(image.constBits()),image.sizeInBytes()),
                QCryptographicHash::Sha256).toHex());
        };
        const auto before=pixelsHash(provider.originalImage());
        editor.setRawNormalizationManifest(QUrl::fromLocalFile(QString::fromLocal8Bit(argv[2])));
        if (!settle(editor)) return 6;
        editor.setRawNormalizationEnabled(true);
        if (!settle(editor) || !editor.rawDevelopmentStatus().contains("Normalisation appliquée")) return 7;
        const auto after=pixelsHash(provider.originalImage());
        const auto appliedStatus=editor.rawDevelopmentStatus();
        editor.setRawNormalizationEnabled(false);
        if (!settle(editor) || before!=pixelsHash(provider.originalImage()) || before==after) return 8;
        const QJsonObject proof{{"source",QString::fromLocal8Bit(argv[1])},
            {"dcp_fast_path_available",fastAvailable},{"alternate_profile_change_ms",profileChangeMs},
            {"profile",neutral},{"applied_status",appliedStatus},
            {"before_preview_sha256",before},{"normalized_preview_sha256",after},
            {"disabled_restores_original",true},{"original_sidecar_untouched",true}};
        QFile output(QString::fromLocal8Bit(argv[3]));
        if (!output.open(QIODevice::WriteOnly|QIODevice::NewOnly)) return 9;
        const auto bytes=QJsonDocument(proof).toJson();
        if (output.write(bytes)!=bytes.size()) return 10;
        std::cout << bytes.constData();
        return 0;
    }
    const QString raw=dir.filePath("A.uimockraw"), profile=dir.filePath("Camera Neutral.dcp"),
                  manifest=dir.filePath("calibration.json");
    if (!write(raw,"mock") || !write(profile,"mock") || !write(manifest,"{}")) return 1;
    std::atomic<int> decodes{0};
    std::atomic<bool> environmentDisabled{false};
    std::atomic<bool> signedDecode{false};
    const RawDecoder::DecodeFunction mockDecode =
        [&](const QString &,const RawDecoder::Options &options,ImageMetadata *meta,QString *) {
            ++decodes;
            environmentDisabled=!options.useNormalizationEnvironment;
            signedDecode=options.signedDevelopment;
            meta->cameraMake="Mock"; meta->cameraModel="Test camera";
            meta->availableDcpProfiles={profile};
            meta->dcpProfile=options.dcpProfileOverride.isEmpty()?"Adobe Standard":"Camera Neutral";
            meta->rawNormalizationApplied=!options.normalizationManifest.isEmpty() && options.dcpProfileOverride==profile;
            meta->normalizationWhiteLevel=13995;
            meta->normalizationBaselineExposureEv=.26;
            meta->normalizationProvenance="Synthetic wiring test, not a RAW calibration";
            meta->normalizationReason="No matching calibration";
            ColorPipeline::WorkingImage image;
            image.linearRgba=ipr::Image::create({8,8},ipr::Depth::F32,4);
            ipr::fill(image.linearRgba,std::vector<double>{.1f,.2f,.3f,1.f});
            image.colorSpace=ColorPipeline::workingColorSpace();
            return image;
        };
    RawDecoder::registerFormatHandler({"uimockraw"}, mockDecode);
    // A second format that IPR develops signed, as the CR2 and CR3 (P6).
    RawDecoder::FormatOptions signedFormat;
    signedFormat.signedDevelopment = true;
    RawDecoder::registerFormatHandler({"signedmockraw"}, mockDecode, nullptr, signedFormat);
    ImageProvider provider;
    ImageEditor editor(&provider, nullptr, nullptr, controlledMemory);
    if(!editor.imageFileFilters().join(' ').contains("*.uimockraw"))return 1;
    const auto check=[](bool ok,const char *label) {
        if (!ok) std::cerr << "FAILED: " << label << '\n';
        return ok;
    };
    editor.loadImage(QUrl::fromLocalFile(raw));
    if (!settle(editor) || !editor.rawNormalizationEnabled()) return 1;
    // Establish the explicitly disabled fixture for the toggle/cache tests.
    editor.setRawNormalizationEnabled(false);
    if (!settle(editor)) return 1;
    decodes = 1; // Begin counting this workflow after fixture initialization.
    if (!check(settle(editor) && decodes==1 && editor.cameraProfiles().size()==2 && environmentDisabled,
               "initial decode discovers profiles, UI overrides environment")) return 1;
    editor.setCameraProfile(profile);
    if (!check(settle(editor) && decodes==2 && editor.selectedCameraProfile()==profile &&
               editor.rawDevelopmentStatus().contains("Camera Neutral"),
               "profile choice triggers fresh decode and actual status")) return 1;
    editor.setRawNormalizationManifest(QUrl::fromLocalFile(manifest));
    if (!check(settle(editor) && !editor.rawNormalizationEnabled(), "manifest choice does not enable implicitly")) return 1;
    editor.setRawNormalizationEnabled(true);
    if (!check(settle(editor) && decodes==3 && editor.rawDevelopmentStatus().contains("Normalisation appliquée"),
               "opt-in uses new cache key and applies through worker options")) return 1;
    editor.setRawNormalizationEnabled(false);
    if (!check(settle(editor) && decodes==3 && editor.rawDevelopmentStatus().contains("désactivée"),
               "disable restores original cached decode, not corrected pixels")) return 1;
    editor.setRawNormalizationEnabled(true);
    if (!check(settle(editor) && decodes==3, "same calibration safely reuses corrected cache")) return 1;
    if (!write(manifest,"{\"changed\":true}")) return 1;
    editor.setRawNormalizationManifest(QUrl::fromLocalFile(manifest));
    if (!check(settle(editor) && decodes==4, "manifest content changes invalidate decode")) return 1;
    editor.setCameraProfile("");
    if (!check(settle(editor) && decodes==5 && editor.rawDevelopmentStatus().contains("non appliquée"),
               "enabled is not equivalent to applied with another profile")) return 1;
    editor.setCameraProfile("unknown.dcp");
    if (!check(editor.selectedCameraProfile().isEmpty() && decodes==5, "unknown profile rejected")) return 1;
    // The development choices are in the history: undoing one develops again.
    {
        settle(editor);
        const auto stepsBefore = editor.historySteps().size();
        editor.setCameraProfile(profile);
        if (!check(settle(editor) && editor.historySteps().size()==stepsBefore+1 &&
                   editor.historySteps().constLast().toMap().value("changes").toStringList()==QStringList{"rawDevelopment"},
                   "a development choice becomes one step when its development ends")) return 1;
        editor.undo();
        if (!check(settle(editor) && editor.selectedCameraProfile().isEmpty() && editor.canRedo() &&
                   editor.historySteps().size()==stepsBefore+1, "undo restores the development without a new step")) return 1;
        editor.redo();
        if (!check(settle(editor) && editor.selectedCameraProfile()==profile &&
                   editor.historySteps().size()==stepsBefore+1, "redo restores the development")) return 1;
        editor.undo();
        if (!check(settle(editor) && editor.selectedCameraProfile().isEmpty(), "back to the previous development")) return 1;

        // The development follows the format (P6): standard for this one, signed for a format
        // developed signed; the mode used is saved.
        if (!check(!signedDecode && editor.adjustmentValue("denoiseBeforeProfile")==0,
                   "a format developed standard")) return 1;
        const QString known = dir.filePath("R6.signedmockraw");
        if (!write(known, "known")) return 1;
        editor.loadImage(QUrl::fromLocalFile(known));
        if (!check(settle(editor) && signedDecode && editor.adjustmentValue("denoiseBeforeProfile")>0,
                   "a format developed signed")) return 1;
        editor.saveCurrentAdjustments();
        auto savedMode = Sidecar::read(known);
        if (!check(savedMode && savedMode->raw.developmentMode==EditRecipe::SignedDevelopment, "the mode used is saved")) return 1;
        // A recipe saved in standard mode in that format is developed signed, its settings and
        // history kept; restoring a step keeps the format's mode.
        const QString older = dir.filePath("R6older.signedmockraw");
        if (!write(older, "older")) return 1;
        savedMode->raw.developmentMode = EditRecipe::StandardDevelopment;
        if (!Sidecar::write(older, *savedMode)) return 1;
        editor.loadImage(QUrl::fromLocalFile(raw));
        if (!settle(editor)) return 1;
        editor.loadImage(QUrl::fromLocalFile(older));
        if (!check(settle(editor) && signedDecode && editor.adjustmentValue("denoiseBeforeProfile")>0 &&
                   editor.rawDevelopmentStatus().contains(QStringLiteral("désormais développée en signé")) &&
                   editor.historySteps().size()==savedMode->history.size(),
                   "a standard recipe is developed signed in that format, settings and history kept")) return 1;
        if (editor.canUndo()) {
            editor.undo();
            if (!check(settle(editor) && signedDecode && editor.adjustmentValue("denoiseBeforeProfile")>0,
                       "restoring a step keeps the format's mode")) return 1;
        }
        editor.loadImage(QUrl::fromLocalFile(raw));
        // Served from the cache, whose key holds the mode: no new decode to observe.
        if (!check(settle(editor) && editor.adjustmentValue("denoiseBeforeProfile")==0,
                   "the other format is standard again")) return 1;
        decodes = 5;
    }
    // Full restart must restore RAW choices before the first decode.
    editor.setCameraProfile(profile);
    if (!settle(editor)) return 1;
    editor.setColorMixer(6, 23, -17, 31);
    if (!settle(editor)) return 1;
    const QString other = dir.filePath("B.uimockraw");
    if (!write(other, "other")) return 1;
    editor.loadImage(QUrl::fromLocalFile(other));
    if (!check(settle(editor) && editor.selectedCameraProfile().isEmpty() && editor.rawNormalizationEnabled(),
               "new image must not inherit another photo's RAW choices")) return 1;
    // Resource contents change between sessions, while the sidecar still pins
    // the previous manifest digest. Follow live config, not a disabled fallback.
    if (!write(manifest,"{\"updated_configuration\":true}")) return 1;
    {
        ImageProvider restoredProvider;
        ImageEditor restored(&restoredProvider, nullptr, nullptr, controlledMemory);
        restored.loadImage(QUrl::fromLocalFile(raw));
        if (!check(settle(restored) && restored.selectedCameraProfile() == profile &&
                   restored.rawNormalizationEnabled() &&
                   restored.rawNormalizationManifest() == manifest && restored.colorMixerValue(6,0) == 23,
                   "restart restores profile, manifest, activation and mixer")) return 1;
        if (!check(restored.rawDevelopmentStatus().contains("Normalisation appliquée") &&
                   restored.rawDevelopmentStatus().contains("mise à jour automatiquement"),
                   "changed manifest is refreshed automatically without losing calibration or edits")) return 1;
        restored.resetAdjustments();
        if (!check(settle(restored) && restored.selectedCameraProfile() == profile &&
                   restored.rawNormalizationEnabled() &&
                   restored.colorMixerValue(6,0) == 0,
                   "retouch reset preserves RAW development")) return 1;
    }
    if (!write(profile, "modified profile")) return 1;
    {
        ImageProvider changedProvider;
        ImageEditor changed(&changedProvider, nullptr, nullptr, controlledMemory);
        changed.loadImage(QUrl::fromLocalFile(raw));
        if (!check(settle(changed) && changed.rawDevelopmentStatus().contains("absente ou modifiée") &&
                   changed.selectedCameraProfile() == profile,
                   "changed profile warns and preserves saved identity")) return 1;
    }

    // Missing resources must remain identifiable for later restoration.
    if (!QFile::rename(profile, profile + ".backup")) return 1;
    {
        ImageProvider missingProvider;
        ImageEditor missing(&missingProvider, nullptr, nullptr, controlledMemory);
        missing.loadImage(QUrl::fromLocalFile(raw));
        if (!check(settle(missing) && missing.rawDevelopmentStatus().contains("absente ou modifiée") &&
                   missing.selectedCameraProfile() == profile,
                   "missing profile warns without forgetting the saved choice")) return 1;
    }

    // Exercise the real DCP-only fast path with small synthetic camera pixels.
    // No Adobe files or private corpus are needed by this regression test.
    const QString fastRaw = dir.filePath("fast.fastmockraw");
    const QString fastOther = dir.filePath("other.fastmockraw");
    const QString neutral = dir.filePath("Mock Test camera Camera Neutral.dcp");
    const QString alternate = dir.filePath("Mock Test camera Alternate.dcp");
    if (!write(fastRaw,"fast") || !write(fastOther,"other") ||
        !write(neutral,matrixDcp(2)) || !write(alternate,matrixDcp(1))) return 1;
    std::atomic<int> fastDecodes{0};
    RawDecoder::registerFormatHandler({"fastmockraw"},
        [&](const QString &,const RawDecoder::Options &options,ImageMetadata *meta,QString *error) {
            ++fastDecodes;
            auto source = options.retainedDcpSource ? options.retainedDcpSource : std::make_shared<RawDecoder::DcpSource>();
            source->cameraRgb = ipr::Image::create({8,8},ipr::Depth::F32,3);
            ipr::fill(source->cameraRgb, std::vector<double>{.15f,.2f,.1f});
            source->metadata.cameraMake = "Mock";
            source->metadata.cameraModel = "Test camera";
            source->metadata.availableDcpProfiles = {neutral,alternate};
            source->defaultProfile = neutral;
            source->whiteBalanceKelvin = 5200.;
            return RawDecoder::applyProfile(*source,options.dcpProfileOverride,meta,error);
        });
    QImage edited;
    {
        ImageProvider fastProvider;
        ImageEditor fast(&fastProvider, nullptr, nullptr, controlledMemory);
        fast.loadImage(QUrl::fromLocalFile(fastRaw));
        if (!settle(fast)) return 1;
        fast.setRawNormalizationEnabled(false);
        if (!settle(fast)) return 1;
        fastDecodes = 1; // Explicit no-calibration fast-path fixture initialized.
        if (!check(settle(fast) && fastDecodes == 1 && fast.selectedCameraProfile() == neutral,
                   "automatic Camera Neutral is frozen into recipe")) return 1;
        const QImage baseline = fastProvider.originalImage();
        fast.setAdjustment(QStringLiteral("brightness"), .75f);
        fast.setColorMixer(1, 12, 13, 14);
        if (!settle(fast)) return 1;
        bool lostImage = false;
        QObject::connect(&fast,&ImageEditor::hasImageChanged,&fast,[&] { lostImage |= !fast.hasImage(); });
        const QString displayed = fast.imageSource();
        fast.setCameraProfile(alternate);
        if (!check(fast.hasImage() && fast.imageSource() == displayed &&
                   !fastProvider.image().isNull(), "profile edit retains visible pixels during computation")) return 1;
        if (!check(settle(fast) && fastDecodes == 1 && !lostImage &&
                   fast.adjustmentValue("brightness") == .75 && fast.colorMixerValue(1,0) == 12 &&
                   fastProvider.originalImage() != baseline,
                   "profile edit uses camera buffer without RAW decode or adjustment reset")) return 1;
        edited = fastProvider.image();
        fast.resetRawDevelopment();
        if (!check(settle(fast) && fastDecodes == 1 && fastProvider.originalImage() == baseline &&
                   fast.adjustmentValue("brightness") == .75,
                   "RAW-only reset preserves edits and immutable camera buffer")) return 1;
        fast.setCameraProfile(alternate);
        if (!check(settle(fast) && fastProvider.image() == edited, "repeat profile selection is deterministic")) return 1;
        // Destructor flushes even before the sidecar debounce fires.
    }
    {
        ImageProvider fastProvider;
        ImageEditor fast(&fastProvider, nullptr, nullptr, controlledMemory);
        fast.loadImage(QUrl::fromLocalFile(fastRaw));
        if (!check(settle(fast) && fast.selectedCameraProfile() == alternate && fastProvider.image() == edited,
                   "fresh editor reproduces edited pixels from saved RAW recipe")) return 1;
        if (!write(neutral,"broken DCP")) return 1;
        fast.setCameraProfile(neutral);
        if (!check(settle(fast) && fast.selectedCameraProfile() == alternate &&
                   fastProvider.image() == edited && fast.rawDevelopmentStatus().contains("pas pu appliquer le réglage RAW"),
                   "failed profile edit rolls back recipe and pixels")) return 1;
        fast.loadImage(QUrl::fromLocalFile(fastOther));
        fast.loadImage(QUrl::fromLocalFile(fastRaw));
        if (!check(settle(fast) && fast.selectedCameraProfile() == alternate && fastProvider.image() == edited,
                   "rapid navigation coalesces to latest image and restores its recipe")) return 1;
    }
    {
        // The Auto button: one estimate from the camera signal, written into the sliders as
        // one history step; without greys, the as-shot balance stays and the reason is told.
        const QString castRaw = dir.filePath("cast.automockraw");
        const QString colourRaw = dir.filePath("colours.automockraw");
        const QString balanced = dir.filePath("Mock Test camera Balanced.dcp");
        if (!write(castRaw, "cast") || !write(colourRaw, "colours") ||
            !write(balanced, SyntheticDcp::make(true, false, false, false, 0, 0, 0, 0, 1, .8f, true))) return 1;
        RawDecoder::registerFormatHandler({"automockraw"},
            [&](const QString &file, const RawDecoder::Options &options, ImageMetadata *meta, QString *error) {
                auto source = options.retainedDcpSource ? options.retainedDcpSource : std::make_shared<RawDecoder::DcpSource>();
                source->cameraRgb = ipr::Image::create({64, 64}, ipr::Depth::F32, 3);
                const bool greys = file.endsWith(QStringLiteral("cast.automockraw"));
                for (int y = 0; y < 64; ++y) {
                    auto *row = source->cameraRgb.mutableRow<ipr::Vec3f>(y);
                    for (int x = 0; x < 64; ++x)
                        row[x] = greys && y < 40 ? ipr::Vec3f(.14f, .2f, .26f) * (.5f + x / 64.f)
                                                 : (x < 32 ? ipr::Vec3f(.4f, .02f, .01f) : ipr::Vec3f(.01f, .03f, .45f));
                }
                source->metadata.cameraMake = "Canon";   // the camera of the synthetic profile
                source->metadata.cameraModel = "EOS R6 Mark III";
                source->metadata.availableDcpProfiles = {balanced};
                source->defaultProfile = balanced;
                source->whiteBalanceKelvin = 5200.;
                // The white balance context of a RAW: the as-shot balanced signal and its neutral.
                auto context = std::make_shared<CameraProfileEngine::DcpWorkingContext>();
                context->cameraRgb = source->cameraRgb.share();
                context->cameraNeutral = ipr::Vec3d(1, 1, 1);
                context->sourceKelvin = 5200.;
                source->workingContext = std::move(context);
                return RawDecoder::applyProfile(*source, options.dcpProfileOverride, meta, error);
            });
        ImageProvider autoProvider;
        ImageEditor automatic(&autoProvider, nullptr, nullptr, controlledMemory);
        if (!check(!automatic.applyAutoWhiteBalance().isEmpty(), "no photo, no estimate")) return 1;
        automatic.loadImage(QUrl::fromLocalFile(castRaw));
        if (!check(settle(automatic) && automatic.rawImage(), "the cast RAW opens")) return 1;
        const double asShot = automatic.adjustmentValue("temperature");
        int resets = 0;
        QObject::connect(&automatic, &ImageEditor::adjustmentsReset, &automatic, [&] { ++resets; });
        const QString refused = automatic.applyAutoWhiteBalance();
        if (!check(refused.isEmpty() && settle(automatic), "a scene with greys is estimated")) return 1;
        const double estimated = automatic.adjustmentValue("temperature");
        std::cout << "Auto white balance on the cast: " << asShot << " K -> " << estimated << " K, tint "
                  << automatic.adjustmentValue("tint") << '\n';
        if (!check(estimated != asShot && resets == 1 && automatic.canUndo(),
                   "Auto writes the sliders, tells the panel and is one history step")) return 1;
        automatic.undo();
        if (!check(settle(automatic) && automatic.adjustmentValue("temperature") == asShot,
                   "undo brings the as-shot balance back")) return 1;
        automatic.loadImage(QUrl::fromLocalFile(colourRaw));
        if (!check(settle(automatic), "the colour RAW opens")) return 1;
        const double colourShot = automatic.adjustmentValue("temperature");
        if (!check(!automatic.applyAutoWhiteBalance().isEmpty() &&
                   automatic.adjustmentValue("temperature") == colourShot,
                   "without greys the as-shot balance stays and the reason is told")) return 1;
    }
    const QString opticRaw = dir.filePath("optical.opticmockraw");
    const QString lens = dir.filePath("test-lens.lcp");
    if (!write(opticRaw, "optical") || !write(lens, "mock LCP")) return 1;
    std::atomic<int> opticDecodes{0};
    RawDecoder::registerFormatHandler({"opticmockraw"},
        [&](const QString &, const RawDecoder::Options &options, ImageMetadata *meta, QString *) {
            ++opticDecodes;
            const QString path = options.automaticLcpSelection ? lens : options.lcpProfileOverride;
            meta->lcpPath = path;
            meta->lcpProfile = QFileInfo(path).completeBaseName();
            QFile input(path);
            if (input.open(QIODevice::ReadOnly))
                meta->lcpSha256 = QString::fromLatin1(QCryptographicHash::hash(input.readAll(), QCryptographicHash::Sha256).toHex());
            meta->lensGeometryApplied = !path.isEmpty() && options.lensCorrectionEnabled;
            meta->lensVignettingApplied = meta->lensGeometryApplied;
            meta->chromaticAberrationApplied = !path.isEmpty() && options.chromaticAberrationEnabled;
            ColorPipeline::WorkingImage result;
            result.linearRgba = ipr::Image::create({8,8},ipr::Depth::F32,4);
            ipr::fill(result.linearRgba, std::vector<double>{meta->lensGeometryApplied ? .3f : .1f,
                meta->chromaticAberrationApplied ? .4f : .2f, .1f, 1.f});
            result.colorSpace = ColorPipeline::workingColorSpace();
            return result;
        });
    QImage opticalBaseline;
    {
        ImageProvider p;
        ImageEditor optics(&p, nullptr, nullptr, controlledMemory);
        optics.loadImage(QUrl::fromLocalFile(opticRaw));
        if (!check(settle(optics) && optics.opticalDevelopmentStatus().contains("test-lens"),
                   "automatic LCP discovered and frozen on first open")) return 1;
        optics.setAdjustment(QStringLiteral("brightness"), .5f);
        if (!settle(optics)) return 1;
        const QImage beforeOptics = p.image();
        optics.setLensCorrectionEnabled(false);
        if (!check(settle(optics) && opticDecodes == 2 && !optics.lensCorrectionEnabled() &&
                   optics.chromaticAberrationEnabled() && p.image() != beforeOptics &&
                   optics.adjustmentValue("brightness") == .5,
                   "lens toggle invalidates decode, preserves edits, keeps CA")) return 1;
        optics.setChromaticAberrationEnabled(false);
        if (!check(settle(optics) && opticDecodes == 3 && !optics.chromaticAberrationEnabled(),
                   "CA toggle has independent cache identity")) return 1;
        opticalBaseline = p.image();
        optics.setChromaticAberrationEnabled(true);
        if (!settle(optics)) return 1;
        optics.setChromaticAberrationEnabled(false);
        if (!check(settle(optics) && opticDecodes == 3 && p.image() == opticalBaseline,
                   "cached optical states restore exactly without cumulative resampling")) return 1;
    }
    {
        ImageProvider p;
        ImageEditor optics(&p, nullptr, nullptr, controlledMemory);
        optics.loadImage(QUrl::fromLocalFile(opticRaw));
        if (!check(settle(optics) && !optics.lensCorrectionEnabled() && !optics.chromaticAberrationEnabled() &&
                   p.image() == opticalBaseline && optics.opticalDevelopmentStatus().contains("test-lens"),
                   "v6 restart restores saved LCP, toggles and edited pixels")) return 1;
    }
    if (!write(lens, "changed LCP")) return 1;
    {
        ImageProvider p;
        ImageEditor optics(&p, nullptr, nullptr, controlledMemory);
        optics.loadImage(QUrl::fromLocalFile(opticRaw));
        if (!check(settle(optics) && optics.rawDevelopmentStatus().contains("objectif enregistré manque ou a changé") &&
                   optics.opticalDevelopmentStatus().contains("Aucun profil d’objectif"),
                   "modified LCP warns and never silently substitutes bytes")) return 1;
    }
    if (!QFile::rename(lens, lens + ".backup")) return 1;
    {
        ImageProvider p;
        ImageEditor optics(&p, nullptr, nullptr, controlledMemory);
        optics.loadImage(QUrl::fromLocalFile(opticRaw));
        if (!check(settle(optics) && optics.rawDevelopmentStatus().contains("objectif enregistré manque ou a changé"),
                   "missing LCP keeps saved fingerprint and warning")) return 1;
    }
    // The user asks for a new search: the profile there now replaces the recipe's, the rest stays.
    if (!QFile::rename(lens + ".backup", lens)) return 1;
    {
        ImageProvider p;
        ImageEditor optics(&p, nullptr, nullptr, controlledMemory);
        optics.loadImage(QUrl::fromLocalFile(opticRaw));
        if (!settle(optics)) return 1;
        optics.searchLensProfile();
        if (!check(settle(optics) && optics.opticalDevelopmentStatus().contains("test-lens") &&
                   !optics.rawDevelopmentStatus().contains("manque ou a changé") && optics.adjustmentValue("brightness") == .5 &&
                   !optics.lensCorrectionEnabled(), "a new search takes the profile found now and keeps the edits")) return 1;
    }
    {
        ImageProvider p;
        ImageEditor optics(&p, nullptr, nullptr, controlledMemory);
        optics.loadImage(QUrl::fromLocalFile(opticRaw));
        if (!check(settle(optics) && optics.opticalDevelopmentStatus().contains("test-lens") &&
                   !optics.rawDevelopmentStatus().contains("manque ou a changé"), "the profile found is kept in the recipe")) return 1;
    }
    // The user's own camera profiles: made and imported for the photo's camera, applied, kept.
    const QString ownRaw = dir.filePath("own.ownmockraw");
    const QString style = QStringLiteral(IPR_OWN_PROFILE_DIRECTORY "/Canon EOS 60D IPR Neutral.dcp");
    if (!write(ownRaw, "own")) return 1;
    RawDecoder::registerFormatHandler({"ownmockraw"},
        [&](const QString &, const RawDecoder::Options &options, ImageMetadata *meta, QString *) {
            meta->cameraMake = QStringLiteral("Canon");
            meta->cameraModel = QStringLiteral("EOS 60D");
            meta->availableDcpProfiles = {style};
            meta->dcpProfile = QFileInfo(options.dcpProfileOverride.isEmpty() ? style : options.dcpProfileOverride).completeBaseName();
            ColorPipeline::WorkingImage result;
            result.linearRgba = ipr::Image::create({8,8},ipr::Depth::F32,4);
            ipr::fill(result.linearRgba, std::vector<double>{.1, .2, .1, 1.});
            result.colorSpace = ColorPipeline::workingColorSpace();
            return result;
        });
    QString made;
    {
        ImageProvider p;
        ImageEditor editor(&p, nullptr, nullptr, controlledMemory);
        if (!check(!editor.createCameraProfile(style, "Doux", 10, 10).isEmpty() && !editor.importCameraProfile(QUrl::fromLocalFile(style)).isEmpty(),
                   "no profile without a photo")) return 1;
        editor.loadImage(QUrl::fromLocalFile(ownRaw));
        if (!check(settle(editor) && editor.selectedCameraProfile() == style && editor.rawDevelopmentStatus().contains("Profil utilisé : IPR Neutral"),
                   "the profile is named without its camera")) return 1;
        if (!check(!editor.createCameraProfile(style, "", 10, 10).isEmpty() && editor.selectedCameraProfile() == style, "a refusal changes nothing")) return 1;
        if (!check(editor.createCameraProfile(style, "Doux", -20, 10).isEmpty() && settle(editor) && editor.selectedCameraProfile() != style &&
                   editor.cameraProfiles().size() == 3 && editor.rawDevelopmentStatus().contains("Profil utilisé : Doux"),
                   "a new profile is listed and applied")) return 1;
        made = editor.selectedCameraProfile();
        if (!check(!editor.removeCameraProfile(made) && QFileInfo::exists(made), "the photo's profile is not removed")) return 1;
    }
    {
        ImageProvider p;
        ImageEditor editor(&p, nullptr, nullptr, controlledMemory);
        editor.loadImage(QUrl::fromLocalFile(ownRaw));
        if (!check(settle(editor) && editor.selectedCameraProfile() == made, "the photo keeps the user's profile")) return 1;
        editor.setCameraProfile(style);
        if (!check(settle(editor) && editor.selectedCameraProfile() == style, "another one is taken")) return 1;
    }
    QDir(QFileInfo(made).absolutePath()).removeRecursively();
    std::cout << "RAW recipe v6, optics, restart, fingerprints, profile-only processing and rollback passed\n";
    return 0;
}
