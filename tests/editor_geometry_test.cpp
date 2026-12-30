#include "imageeditor.h"
#include "controlled_memory.h"
#include "imageprovider.h"
#include "RecipeCodec.h"
#include "Sidecar.h"

#include <QCborValue>
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QImageReader>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QTimer>

#include <tiffio.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <iostream>
#include <limits>
#include <memory>

namespace {

bool check(bool condition, const char *message)
{
    if (condition)
        return true;
    std::cerr << "FAILED: " << message << '\n';
    return false;
}

bool waitFor(const std::function<bool()> &done, int milliseconds = 60000)
{
    QEventLoop loop;
    QTimer poll;
    QObject::connect(&poll, &QTimer::timeout, &loop, [&] { if (done()) loop.quit(); });
    QTimer::singleShot(milliseconds, &loop, &QEventLoop::quit);
    poll.start(10);
    if (!done()) loop.exec();
    return done();
}

bool settled(ImageEditor &editor)
{
    return waitFor([&] { return !editor.busy(); });
}

bool awaitLoad(ImageEditor &editor, const QString &path, int milliseconds = 60000)
{
    editor.loadImage(QUrl::fromLocalFile(path));
    return waitFor([&] { return editor.hasImage() && !editor.busy() && editor.imageSource().size() > 0; }, milliseconds);
}

// A horizontal ramp on red and a vertical one on green, opaque.
QString writeImage(const QString &directory, const QString &name, int width, int height)
{
    QImage image(width, height, QImage::Format_RGBA8888);
    for (int y = 0; y < height; ++y)
        for (int x = 0; x < width; ++x)
            image.setPixelColor(x, y, QColor(40 + 180 * x / width, 40 + 180 * y / height, 120, 255));
    const QString path = QDir(directory).filePath(name);
    return image.save(path, "PNG") ? QFileInfo(path).canonicalFilePath() : QString();
}

// A horizon leaning by this many degrees, clockwise.
QString writeHorizon(const QString &directory, const QString &name, double degrees)
{
    QImage image(1200, 800, QImage::Format_RGBA8888);
    const double slope = std::tan(degrees * 3.14159265358979323846 / 180.0);
    for (int y = 0; y < image.height(); ++y)
        for (int x = 0; x < image.width(); ++x) {
            const bool below = y > 400.0 + (x - 600.0) * slope;
            image.setPixelColor(x, y, below ? QColor(40, 60, 90, 255) : QColor(210, 220, 235, 255));
        }
    const QString path = QDir(directory).filePath(name);
    return image.save(path, "PNG") ? QFileInfo(path).canonicalFilePath() : QString();
}

QByteArray bytesOf(const QString &path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

// Awaits the end of the export, whose result the status message tells.
QString exported(ImageEditor &editor, const QString &target, const QString &format, int milliseconds = 30000)
{
    QString status;
    QEventLoop loop;
    const auto connection = QObject::connect(&editor, &ImageEditor::statusMessageChanged, &loop, [&] {
        const QString message = editor.statusMessage();
        if (message.startsWith(QStringLiteral("Image exportée")) || message.startsWith(QStringLiteral("Échec"))) {
            status = message;
            loop.quit();
        }
    });
    QTimer::singleShot(milliseconds, &loop, &QEventLoop::quit);
    editor.exportImage(QUrl::fromLocalFile(target), format, 92);
    if (status.isEmpty())
        loop.exec();
    QObject::disconnect(connection);
    return status;
}

QSize exportSize(const QString &path, const QString &format)
{
    if (format != QStringLiteral("DNG"))
        return QImageReader(path).size();
#ifdef Q_OS_WIN
    TIFF *handle = TIFFOpenW(reinterpret_cast<const wchar_t *>(path.utf16()), "r");
#else
    TIFF *handle = TIFFOpen(path.toUtf8().constData(), "r");
#endif
    const std::unique_ptr<TIFF, decltype(&TIFFClose)> tiff(handle, TIFFClose);
    uint32_t width = 0, height = 0;
    if (!tiff || !TIFFGetField(tiff.get(), TIFFTAG_IMAGEWIDTH, &width) ||
        !TIFFGetField(tiff.get(), TIFFTAG_IMAGELENGTH, &height))
        return {};
    return QSize(int(width), int(height));
}

QJsonObject auditFile(const QString &path, const QString &format)
{
    QFile file(path);
    QCryptographicHash hash(QCryptographicHash::Sha256);
    const QSize size = exportSize(path, format);
    if (size.isEmpty() || !file.open(QIODevice::ReadOnly) || !hash.addData(&file))
        return {};
    return {{"width", size.width()}, {"height", size.height()}, {"bytes", file.size()},
            {"sha256", QString::fromLatin1(hash.result().toHex())}};
}

bool recordExport(QJsonArray &results, const QString &path, const QString &state, const QString &format)
{
    QJsonObject row = auditFile(path, format);
    if (row.isEmpty())
        return false;
    row.insert("state", state);
    row.insert("format", format);
    results.append(row);
    return true;
}

int sequencerAudit(const QString &source)
{
    QTemporaryDir temporary;
    const QString photo = QDir(temporary.path()).filePath(QFileInfo(source).fileName());
    if (!check(temporary.isValid() && QFile::copy(source, photo), "copy RAW for parity"))
        return 2;
    ImageProvider provider;
    ImageEditor editor(&provider, nullptr, nullptr, controlledMemory);
    if (!check(awaitLoad(editor, photo, 150000), "RAW developed in the editor"))
        return 2;

    QJsonArray results;
    const auto preview = [&] {
        const QImage image = provider.image().convertToFormat(QImage::Format_RGBA8888);
        if (image.isNull())
            return false;
        QCryptographicHash hash(QCryptographicHash::Sha256);
        for (int y = 0; y < image.height(); ++y)
            hash.addData(QByteArrayView(reinterpret_cast<const char *>(image.constScanLine(y)),
                                        qsizetype(image.width()) * 4));
        results.append(QJsonObject{{"state", "mask-geometry"}, {"format", "preview-rgba8"},
                                   {"width", image.width()}, {"height", image.height()},
                                   {"sha256", QString::fromLatin1(hash.result().toHex())}});
        return true;
    };
    const auto save = [&](const QString &state, const QString &format) {
        const QString path = QDir(temporary.path()).filePath(state + "." + format.toLower());
        if (!exported(editor, path, format, 120000).startsWith(QStringLiteral("Image exportée")))
            return false;
        return recordExport(results, path, state, format);
    };
    if (!check(save("neutral", "TIFF"), "neutral TIFF export"))
        return 2;

    const int mask = editor.maskControls()->add(QStringLiteral("radial"));
    if (!check(mask >= 0 && settled(editor), "radial mask"))
        return 2;
    editor.maskControls()->setShape(mask, 0, {{"center", QVariantList{0.43, 0.52}}, {"radiusX", 0.18}, {"radiusY", 0.15}});
    editor.maskControls()->setValue(mask, QStringLiteral("exposure"), 0.7);
    editor.geometryControls()->setValue(QStringLiteral("rotation"), 11);
    editor.geometryControls()->setValue(QStringLiteral("vertical"), 12);
    editor.geometryControls()->setCrop(0.09, 0.08, 0.82, 0.84);
    if (!check(settled(editor) && preview(), "combined mask and geometry"))
        return 2;
    for (const QString &format : {QStringLiteral("TIFF"), QStringLiteral("PNG"), QStringLiteral("JPEG")})
        if (!check(save("mask-geometry", format), "masked geometry export"))
            return 2;

    editor.saveCurrentAdjustments();
    QJsonObject sidecar = {{"state", "mask-geometry"}, {"format", "sidecar"}};
    const auto saved = Sidecar::read(photo);
    if (!check(saved && saved->settings.localMasks.size() == 1, "mask stored in sidecar"))
        return 2;
    sidecar.insert("mask_count", int(saved->settings.localMasks.size()));
    sidecar.insert("rotation", double(saved->settings.geometry.rotation));
    results.append(sidecar);
    std::cout << QJsonDocument(results).toJson(QJsonDocument::Compact).toStdString() << '\n';
    return 0;
}

int sequencerExportServiceAudit(const QString &source, const QString &target)
{
    QTemporaryDir temporary;
    if (!check(temporary.isValid(), "temporary E3 directory"))
        return 2;
    const QDir directory(temporary.path());
    const QString original = directory.filePath(QFileInfo(source).fileName());
    const QString recipient = directory.filePath(QFileInfo(target).fileName());
    if (!check(QFile::copy(source, original) && QFile::copy(target, recipient), "copy E3 RAWs"))
        return 2;

    ImageProvider provider;
    ImageEditor editor(&provider, nullptr, nullptr, controlledMemory);
    if (!check(awaitLoad(editor, recipient, 150000), "load selection recipient"))
        return 2;
    editor.setImageRating(4);
    editor.setAdjustment(QStringLiteral("contrast"), -18);
    editor.geometryControls()->setValue(QStringLiteral("rotation"), -7);
    const int mask = editor.maskControls()->add(QStringLiteral("radial"));
    if (!check(mask >= 0, "create the recipient's local mask"))
        return 2;
    editor.maskControls()->setValue(mask, QStringLiteral("exposure"), -0.5);
    if (!check(settled(editor), "prepare the recipient's own edits"))
        return 2;
    editor.saveCurrentAdjustments();
    const auto before = Sidecar::read(recipient);
    if (!check(before && before->settings.contrast == -18 && before->settings.localMasks.size() == 1 &&
                   before->settings.geometry.rotation == -7 && before->metadata.rating == 4,
               "read recipient recipe before apply"))
        return 2;

    if (!check(awaitLoad(editor, original, 150000), "load selection source"))
        return 2;
    editor.setAdjustment(QStringLiteral("brightness"), 0.75);
    editor.setAdjustment(QStringLiteral("contrast"), 24);
    editor.geometryControls()->setValue(QStringLiteral("rotation"), 11);
    editor.geometryControls()->setCrop(0.09, 0.08, 0.82, 0.84);
    if (!check(settled(editor), "prepare source tones and geometry"))
        return 2;

    QJsonArray results;
    for (const QString &format : {QStringLiteral("JPEG"), QStringLiteral("PNG"),
                                  QStringLiteral("TIFF"), QStringLiteral("DNG")}) {
        const QString path = directory.filePath(QStringLiteral("single.") +
            (format == QStringLiteral("JPEG") ? QStringLiteral("jpg") : format.toLower()));
        if (!check(exported(editor, path, format, 120000).startsWith(QStringLiteral("Image exportée")) &&
                       recordExport(results, path, QStringLiteral("single"), format),
                   "export selected source format"))
            return 2;
    }

    editor.setImageSelected(QUrl::fromLocalFile(original), true);
    editor.setImageSelected(QUrl::fromLocalFile(recipient), true);
    editor.applyAdjustmentsToSelection();
    if (!check(editor.batchApplying() && waitFor([&] { return !editor.batchApplying(); }, 150000),
               "apply adjustments to the two selected photos"))
        return 2;
    const auto applied = Sidecar::read(recipient);
    const auto saved = Sidecar::read(original);
    if (!check(applied && saved && applied->settings.brightness == 0.75f && applied->settings.contrast == 24 &&
                   saved->settings.brightness == 0.75f && saved->settings.geometry.rotation == 11 &&
                   applied->settings.geometry == before->settings.geometry &&
                   applied->settings.localMasks == before->settings.localMasks &&
                   applied->settings.temperature == before->settings.temperature &&
                   RecipeCodec::encodeRaw(applied->raw) == RecipeCodec::encodeRaw(before->raw) &&
                   RecipeCodec::encodeMetadata(applied->metadata) == RecipeCodec::encodeMetadata(before->metadata) &&
                   applied->history.size() == before->history.size() + 1,
               "copied tones, preserved recipient development, geometry, mask, metadata and prior history"))
        return 2;
    for (const auto *document : {&*saved, &*applied}) {
        const auto recipe = QCborValue(RecipeCodec::encodeRecipe(document->settings, document->raw)).toCbor();
        const auto history = QCborValue(document->history.toCbor()).toCbor();
        const auto digest = [](const QByteArray &bytes) {
            return QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex());
        };
        results.append(QJsonObject{{"state", document == &*saved ? "apply-source" : "apply-recipient"},
                                   {"format", "sidecar"}, {"recipe_sha256", digest(recipe)},
                                   {"history_sha256", digest(history)}, {"history_steps", document->history.size()}});
    }

    if (!check(directory.mkdir(QStringLiteral("batch")), "create batch destination"))
        return 2;
    const QDir output(directory.filePath(QStringLiteral("batch")));
    const QString sourceStem = QFileInfo(original).completeBaseName() + QStringLiteral("-IPR");
    const QString targetStem = QFileInfo(recipient).completeBaseName() + QStringLiteral("-IPR");
    const QString occupied = output.filePath(sourceStem + QStringLiteral(".tiff"));
    if (!check(QFile::copy(directory.filePath(QStringLiteral("single.tiff")), occupied),
               "reserve an existing destination filename"))
        return 2;
    const auto existing = auditFile(occupied, QStringLiteral("TIFF"));
    editor.exportImages(editor.selectedImageUrls(), QUrl::fromLocalFile(output.absolutePath()), QStringLiteral("TIFF"), 92);
    if (!check(editor.batchExporting() && waitFor([&] { return !editor.batchExporting(); }, 240000),
               "wait for the two-file export") ||
        !check(editor.batchExportDone() == 2 && editor.batchExportTotal() == 2, "batch progress reaches two") ||
        !check(existing == auditFile(occupied, QStringLiteral("TIFF")), "preserve the existing output") ||
        !check(recordExport(results, output.filePath(sourceStem + QStringLiteral("-2.tiff")),
                                QStringLiteral("batch-source"), QStringLiteral("TIFF")) &&
                   recordExport(results, output.filePath(targetStem + QStringLiteral(".tiff")),
                                QStringLiteral("batch-recipient"), QStringLiteral("TIFF")),
               "export both selections with unique names"))
        return 2;
    std::cout << QJsonDocument(results).toJson(QJsonDocument::Compact).toStdString() << '\n';
    return 0;
}

QJsonObject comparePreview(const QImage &preview, const QImage &exportedImage)
{
    if (preview.isNull() || exportedImage.isNull())
        return {};
    const auto reduced = exportedImage.scaled(preview.size(), Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    std::array<qint64, 256> histogram{};
    qint64 samples = 0;
    qint64 alphaMismatch = 0;
    for (int y = 0; y < preview.height(); ++y) {
        for (int x = 0; x < preview.width(); ++x) {
            const QRgb a = preview.pixel(x, y), b = reduced.pixel(x, y);
            alphaMismatch += (qAlpha(a) != qAlpha(b));
            if (qAlpha(a) != 255 || qAlpha(b) != 255)
                continue;
            ++samples;
            ++histogram[std::max({std::abs(qRed(a) - qRed(b)), std::abs(qGreen(a) - qGreen(b)),
                                  std::abs(qBlue(a) - qBlue(b))})];
        }
    }
    if (samples == 0)
        return {};
    const auto percentile = [&](double fraction) {
        qint64 accumulated = 0;
        for (int dn = 0; dn < int(histogram.size()); ++dn) {
            accumulated += histogram[dn];
            if (accumulated >= fraction * double(samples))
                return dn;
        }
        return 0;
    };
    return {{QStringLiteral("opaquePixels"), samples}, {QStringLiteral("alphaMismatchPixels"), alphaMismatch},
            {QStringLiteral("maxChannelP50Dn8"), percentile(0.50)},
            {QStringLiteral("maxChannelP95Dn8"), percentile(0.95)},
            {QStringLiteral("maxChannelMaxDn8"), percentile(1.0)},
            {QStringLiteral("previewSize"), QStringLiteral("%1x%2").arg(preview.width()).arg(preview.height())},
            {QStringLiteral("exportSize"), QStringLiteral("%1x%2").arg(exportedImage.width()).arg(exportedImage.height())}};
}

int photoAudit(const QString &source, const QString &destination)
{
    constexpr int decodeTimeout = 240000;
    constexpr int exportTimeout = 120000;
    QTemporaryDir scratch;
    if (!scratch.isValid() || !QDir().mkpath(destination))
        return 2;
    const QString copy = QDir(scratch.path()).filePath(QFileInfo(source).fileName());
    if (!check(QFile::copy(source, copy), "audit source copied to scratch"))
        return 2;
    ImageProvider provider;
    ImageEditor editor(&provider, nullptr, nullptr, controlledMemory);
    const QDir output(destination);
    if (!check(awaitLoad(editor, copy, decodeTimeout), "audit RAW loads")) {
        std::cerr << editor.statusMessage().toStdString() << '\n';
        return 2;
    }
    const int mask = editor.maskControls()->add(QStringLiteral("radial"));
    if (!check(mask >= 0 && settled(editor), "audit mask created"))
        return 2;
    editor.maskControls()->setShape(mask, 0, {{QStringLiteral("center"), QVariantList{0.43, 0.52}},
                                     {QStringLiteral("radiusX"), 0.18}, {QStringLiteral("radiusY"), 0.15}});
    editor.maskControls()->setValue(mask, QStringLiteral("exposure"), 0.7);
    if (!check(settled(editor), "audit mask rendered"))
        return 2;
    editor.geometryControls()->setValue(QStringLiteral("rotation"), 11);
    editor.geometryControls()->setValue(QStringLiteral("vertical"), 12);
    editor.geometryControls()->setCrop(0.09, 0.08, 0.82, 0.84);
    if (!check(settled(editor), "audit geometry rendered"))
        return 2;
    const auto masked = provider.image();
    editor.saveCurrentAdjustments();
    const auto saved = Sidecar::read(copy);
    const bool maskPersisted = saved && saved->settings.localMasks.size() == 1;
    const QString maskedPath = output.filePath(QStringLiteral("masked.png"));
    if (!check(exported(editor, maskedPath, QStringLiteral("PNG"), exportTimeout).startsWith(QStringLiteral("Image exportée")),
               "audit masked PNG exported"))
        return 2;
    editor.maskControls()->setVisible(mask, false);
    if (!check(settled(editor), "audit unmasked image rendered"))
        return 2;
    const auto plain = provider.image();
    const QString plainPath = output.filePath(QStringLiteral("plain.png"));
    if (!check(exported(editor, plainPath, QStringLiteral("PNG"), exportTimeout).startsWith(QStringLiteral("Image exportée")),
               "audit unmasked PNG exported"))
        return 2;
    if (!masked.save(output.filePath(QStringLiteral("masked-preview.png"))) ||
        !plain.save(output.filePath(QStringLiteral("plain-preview.png"))))
        return 2;
    const QJsonObject report{{QStringLiteral("source"), QFileInfo(source).fileName()},
                             {QStringLiteral("maskPersisted"), maskPersisted},
                             {QStringLiteral("masked"), comparePreview(masked, QImage(maskedPath))},
                             {QStringLiteral("plain"), comparePreview(plain, QImage(plainPath))}};
    QFile evidence(output.filePath(QStringLiteral("geometry.json")));
    return evidence.open(QIODevice::WriteOnly | QIODevice::NewOnly) &&
           evidence.write(QJsonDocument(report).toJson()) > 0 ? 0 : 2;
}

} // namespace

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    if (argc == 4 && QString::fromLocal8Bit(argv[1]) == QStringLiteral("--photo-audit"))
        return photoAudit(QString::fromLocal8Bit(argv[2]), QString::fromLocal8Bit(argv[3]));
    if (argc == 3 && QString::fromLocal8Bit(argv[1]) == QStringLiteral("--sequencer-export-audit"))
        return sequencerAudit(QString::fromLocal8Bit(argv[2]));
    if (argc == 4 && QString::fromLocal8Bit(argv[1]) == QStringLiteral("--sequencer-e3-audit"))
        return sequencerExportServiceAudit(QString::fromLocal8Bit(argv[2]), QString::fromLocal8Bit(argv[3]));
    QTemporaryDir directory;
    if (!check(directory.isValid(), "temporary directory")) return 1;
    const QString photo = writeImage(directory.path(), QStringLiteral("photo.png"), 120, 80);
    const QString other = writeImage(directory.path(), QStringLiteral("other.png"), 120, 80);
    if (!check(!photo.isEmpty() && !other.isEmpty(), "inputs written")) return 1;
    const QByteArray photoBytes = bytesOf(photo);

    ImageProvider provider;
    ImageEditor editor(&provider, nullptr, nullptr, controlledMemory);
    if (!check(awaitLoad(editor, photo), "photo loads")) return 1;
    const QImage neutralPreview = provider.image();
    if (!check(editor.geometryControls()->values().value("identity").toBool() && editor.geometryControls()->values().value("canvasWidth").toInt() == 120,
               "a photo opens with a neutral geometry")) return 1;
    if (!check(neutralPreview.size() == QSize(120, 80), "the neutral preview has the photo's size")) return 1;

    // A quarter turn: the canvas, the preview and the original turn.
    editor.geometryControls()->turn();
    if (!check(settled(editor) && provider.image().size() == QSize(80, 120), "a turn swaps the preview's sides")) return 1;
    if (!check(provider.originalImage().size() == QSize(80, 120), "the original turns with it, to stay comparable")) return 1;
    if (!check(editor.geometryControls()->values().value("canvasWidth").toInt() == 80, "the panel reads the turned canvas")) return 1;
    if (!check(editor.historySteps().size() == 2 && editor.canUndo(), "a turn is a history step")) return 1;
    editor.undo();
    if (!check(settled(editor) && provider.image() == neutralPreview, "undoing the turn gives the same preview back")) return 1;
    if (!check(editor.geometryControls()->values().value("identity").toBool(), "and the same geometry")) return 1;

    // Within a gesture the original waits for the release: a drag stays fast.
    editor.beginAdjustmentGesture();
    editor.geometryControls()->turn();
    if (!check(settled(editor) && provider.image().size() == QSize(80, 120) &&
               provider.originalImage().size() == QSize(120, 80), "a gesture does not render the original")) return 1;
    editor.endAdjustmentGesture();
    if (!check(settled(editor) && provider.originalImage().size() == QSize(80, 120), "its release does")) return 1;
    editor.undo();
    if (!check(settled(editor) && provider.originalImage().size() == QSize(120, 80), "and an undo follows")) return 1;

    // A crop: the preview shows it, the edit view shows the whole canvas.
    editor.geometryControls()->setCrop(0.25, 0.25, 0.5, 0.5);
    if (!check(settled(editor) && provider.image().size() == QSize(60, 40), "the preview shows the crop")) return 1;
    if (!check(provider.originalImage().size() == QSize(60, 40), "the original shows the same frame")) return 1;
    const qsizetype stepsBeforeView = editor.historySteps().size();
    editor.setCropEditing(true);
    if (!check(settled(editor) && provider.image().size() == QSize(120, 80), "editing the crop shows the whole canvas")) return 1;
    if (!check(provider.originalImage().size() == QSize(120, 80), "the original too")) return 1;
    if (!check(editor.historySteps().size() == stepsBeforeView, "showing the canvas is no history step")) return 1;
    editor.setCropEditing(false);
    if (!check(settled(editor) && provider.image().size() == QSize(60, 40), "leaving the edit view shows the crop again")) return 1;

    // A rotation leaves empty zones, reported to the panel and transparent.
    editor.geometryControls()->resetCrop();
    editor.geometryControls()->setValue(QStringLiteral("rotation"), 15);
    if (!check(settled(editor) && editor.geometryControls()->values().value("emptyZones").toBool(), "a rotation reports empty zones")) return 1;
    const QImage rotated = provider.image();
    if (!check(rotated.size() == QSize(120, 80) && qAlpha(rotated.pixel(0, 0)) == 0, "they are transparent")) return 1;
    if (!check(qAlpha(rotated.pixel(60, 40)) == 255, "the image stays opaque")) return 1;
    if (!check(editor.histogram().size() == 4, "the histogram is computed")) return 1;

    // The constraint removes them by cropping, not by filling.
    editor.geometryControls()->setConstrain(true);
    if (!check(settled(editor) && !editor.geometryControls()->values().value("emptyZones").toBool() &&
               editor.geometryControls()->values().value("hasCrop").toBool(), "the constraint brings the crop on the image")) return 1;
    const QImage constrained = provider.image();
    if (!check(constrained.width() < 120 && qAlpha(constrained.pixel(0, 0)) == 255, "no empty corner remains")) return 1;
    editor.geometryControls()->setConstrain(false);
    editor.geometryControls()->resetCrop();
    if (!check(settled(editor) && editor.geometryControls()->values().value("emptyZones").toBool(), "without it the empty zones return")) return 1;

    // Export: the formats with transparency keep it, the others say what they do.
    const QString png = QDir(directory.path()).filePath(QStringLiteral("out.png"));
    QString status = exported(editor, png, QStringLiteral("PNG"));
    if (!check(status.startsWith(QStringLiteral("Image exportée")) && !status.contains(QStringLiteral("zones vides")),
               "a PNG exports silently")) return 1;
    const QImage pngImage(png);
    if (!check(pngImage.size() == QSize(120, 80) && qAlpha(pngImage.pixel(0, 0)) == 0, "with its transparency")) return 1;
    const QString jpeg = QDir(directory.path()).filePath(QStringLiteral("out.jpg"));
    status = exported(editor, jpeg, QStringLiteral("JPEG"));
    if (!check(status.contains(QStringLiteral("zones vides")), "a JPEG tells its empty zones are black")) return 1;
    const QImage jpegImage(jpeg);
    if (!check(!jpegImage.isNull() && qRed(jpegImage.pixel(1, 1)) < 16 && qGreen(jpegImage.pixel(1, 1)) < 16,
               "and they are black, not repeated pixels")) return 1;

    editor.geometryControls()->setCrop(0.5, 0.5, 0.5, 0.5);
    const QString tiff = QDir(directory.path()).filePath(QStringLiteral("crop.tif"));
    status = exported(editor, tiff, QStringLiteral("TIFF"));
    QImageReader reader(tiff);
    if (!check(reader.size() == QSize(60, 40), "an export is cut to the crop")) return 1;

    // Reopening brings the geometry back.
    if (!check(settled(editor), "the preview settles")) return 1;
    editor.saveCurrentAdjustments();
    const auto saved = Sidecar::read(photo);
    if (!check(saved && saved->settings.geometry.rotation == 15.f && saved->settings.geometry.cropWidth == 0.5,
               "the geometry is saved in the sidecar")) return 1;
    if (!check(awaitLoad(editor, other) && editor.geometryControls()->values().value("identity").toBool(),
               "another photo has its own geometry")) return 1;
    editor.setAdjustment(QStringLiteral("contrast"), 30);
    if (!check(settled(editor), "the other photo renders")) return 1;
    editor.copyAdjustments();
    if (!check(awaitLoad(editor, photo) && editor.geometryControls()->values().value("rotation").toDouble() == 15,
               "reopening a photo restores its geometry")) return 1;
    if (!check(provider.image().size() == QSize(60, 40), "and its crop")) return 1;

    // Pasting edits leaves the framing of the target.
    editor.pasteAdjustments();
    if (!check(settled(editor) && editor.geometryControls()->values().value("rotation").toDouble() == 15 &&
               editor.adjustmentValue(QStringLiteral("contrast")) == 30, "a paste keeps the target's framing")) return 1;

    // Removing a step of the history replays around the geometry.
    editor.geometryControls()->setValue(QStringLiteral("rotation"), 0);
    if (!check(settled(editor), "the rotation is cleared")) return 1;
    editor.geometryControls()->reset();
    if (!check(settled(editor) && editor.geometryControls()->values().value("identity").toBool(), "the panel's reset clears everything")) return 1;
    if (!check(provider.image().size() == QSize(120, 80), "and the preview follows")) return 1;

    // Invalid values change nothing.
    editor.geometryControls()->setValue(QStringLiteral("rotation"), std::numeric_limits<double>::quiet_NaN());
    editor.geometryControls()->setValue(QStringLiteral("nothing"), 5);
    editor.geometryControls()->setCrop(std::numeric_limits<double>::quiet_NaN(), 0, 1, 1);
    if (!check(editor.geometryControls()->values().value("identity").toBool(), "invalid commands change nothing")) return 1;
    editor.geometryControls()->setValue(QStringLiteral("scale"), 1000);
    if (!check(editor.geometryControls()->values().value("scale").toInt() == 150, "values are bounded")) return 1;

    // Straightening proposes from the photo's lines, and says why when it does not.
    editor.geometryControls()->setValue(QStringLiteral("scale"), 100);
    if (!check(settled(editor), "the scale is back")) return 1;
    const QVariantMap before = editor.geometryControls()->values();
    QString lastError;
    int errors = 0;
    QObject::connect(&editor, &ImageEditor::errorReported, &editor, [&](const QString &message) {
        ++errors;
        lastError = message;
    });
    editor.geometryControls()->proposeStraightening(QStringLiteral("level"));
    if (!check(errors == 1 && lastError == editor.statusMessage(), "a ramp has no line: refused, and reported")) return 1;
    if (!check(editor.geometryControls()->values() == before, "a refusal changes nothing")) return 1;
    editor.geometryControls()->proposeStraightening(QStringLiteral("level"));
    if (!check(errors == 2, "each refused click is reported")) return 1;
    if (!check(editor.statusMessage().contains(QStringLiteral("aucune proposition")), "and it says so")) return 1;
    editor.geometryControls()->proposeStraightening(QStringLiteral("nothing"));
    if (!check(editor.geometryControls()->values() == before, "an unknown mode does nothing")) return 1;
    {
        ImageProvider emptyProvider;
        ImageEditor empty(&emptyProvider, nullptr, nullptr, controlledMemory);
        int emptyErrors = 0;
        QObject::connect(&empty, &ImageEditor::errorReported, &empty, [&] { ++emptyErrors; });
        empty.geometryControls()->proposeStraightening(QStringLiteral("level"));
        if (!check(emptyErrors == 1, "without a photo: reported")) return 1;
        if (!check(empty.statusMessage().contains(QStringLiteral("Attendez la fin du chargement")), "and it says so")) return 1;
        empty.exportImage(QUrl::fromLocalFile(QStringLiteral("x.png")), QStringLiteral("PNG"), 90);
        if (!check(emptyErrors == 2, "an export without a photo is reported")) return 1;
    }

    const QString horizon = writeHorizon(directory.path(), QStringLiteral("horizon.png"), 3.0);
    const QByteArray horizonBytes = bytesOf(horizon);
    if (!check(!horizon.isEmpty() && awaitLoad(editor, horizon), "the horizon loads")) return 1;
    editor.geometryControls()->setValue(QStringLiteral("scale"), 110);
    const int errorsBefore = errors;
    editor.geometryControls()->proposeStraightening(QStringLiteral("level"));
    if (!check(errors == errorsBefore, "a horizon gets a proposal, not an error")) return 1;
    if (!check(settled(editor), "the proposal renders")) return 1;
    if (!check(std::abs(editor.geometryControls()->values().value("rotation").toDouble() + 3.0) < 0.1, "the proposal levels it")) return 1;
    if (!check(editor.geometryControls()->values().value("scale").toInt() == 110, "the rest of the geometry stays")) return 1;
    if (!check(editor.statusMessage().contains(QStringLiteral("Redressement calculé")), "and it says what happened")) return 1;
    if (!check(bytesOf(horizon) == horizonBytes, "the horizon is never written")) return 1;
    for (const char *mode : {"vertical", "full"}) {
        editor.geometryControls()->reset();
        if (!check(settled(editor), "reset before a mode")) return 1;
        editor.geometryControls()->proposeStraightening(QString::fromLatin1(mode));
        if (!check(settled(editor) && std::abs(editor.geometryControls()->values().value("rotation").toDouble() + 3.0) < 0.1, mode)) return 1;
    }
    editor.geometryControls()->reset();
    if (!check(settled(editor), "reset")) return 1;

    editor.beginAdjustmentGesture();
    editor.geometryControls()->setValue(QStringLiteral("rotation"), 11);
    if (!check(editor.geometryPreviewActive() && settled(editor), "geometry gesture publishes a fast preview")) return 1;
    const auto displaySize = provider.image().size();
    editor.endAdjustmentGesture();
    if (!check(!editor.geometryPreviewActive() && settled(editor), "release restores normal rendering")) return 1;
    if (!check(provider.image().size() == displaySize, "fast geometry keeps displayed pixel dimensions stable")) return 1;
    editor.undo();
    if (!check(settled(editor) && editor.geometryControls()->values().value("rotation").toDouble()==0,
               "geometry gesture has one history step")) return 1;

    if (!check(bytesOf(photo) == photoBytes, "the photo is never written")) return 1;
    std::cout << "editor geometry: ok\n";
    return 0;
}
