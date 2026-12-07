#include "RawSelection.h"

#include "Sidecar.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QScopeGuard>
#include <QTemporaryDir>
#include <QUuid>

#include <iostream>

namespace {

bool check(bool condition, const char *message)
{
    if (condition)
        return true;
    std::cerr << "FAILED: " << message << '\n';
    return false;
}

QString writeFile(const QString &path, const QByteArray &bytes)
{
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size()) return {};
    return QFileInfo(path).absoluteFilePath();
}

} // namespace

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    QTemporaryDir directory;
    if (!check(directory.isValid(), "temporary directory")) return 1;
    const QString profile = writeFile(QDir(directory.path()).filePath(QStringLiteral("camera.dcp")), "profile bytes");
    const QString lens = writeFile(QDir(directory.path()).filePath(QStringLiteral("lens.lcp")), "lens bytes");
    const QString other = writeFile(QDir(directory.path()).filePath(QStringLiteral("other.dcp")), "other bytes");
    if (!check(!profile.isEmpty() && !lens.isEmpty() && !other.isEmpty(), "resources written")) return 1;
    const QString profileSha = RawSelection::digest(profile);
    const QString lensSha = RawSelection::digest(lens);
    const QString missing = QDir(directory.path()).filePath(QStringLiteral("missing.dcp"));

    // Digests: the bytes, nothing for a missing file or an empty path.
    if (!check(profileSha.size() == 64 && profileSha != lensSha && RawSelection::digest(missing).isEmpty() &&
                   RawSelection::digest({}).isEmpty(),
               "a digest names the bytes of a readable file")) return 1;

    {
        // Relocation: only a file with the same bytes, under the application's folder.
        const QString folder = QStringLiteral("raw-selection-test-") + QUuid::createUuid().toString(QUuid::WithoutBraces);
        const QString root = QDir(QCoreApplication::applicationDirPath()).filePath(folder);
        const auto cleanup = qScopeGuard([&] { QDir(root).removeRecursively(); });
        if (!check(QDir().mkpath(QDir(root).filePath(QStringLiteral("nested"))), "relocation folder")) return 1;
        const QString moved = writeFile(QDir(root).filePath(QStringLiteral("nested/missing.dcp")), "profile bytes");
        writeFile(QDir(root).filePath(QStringLiteral("missing.dcp.bak")), "profile bytes");
        if (!check(QFileInfo(RawSelection::relocate(missing, profileSha, folder)) == QFileInfo(moved),
                   "a missing resource is found again by its bytes")) return 1;
        if (!check(RawSelection::relocate(missing, lensSha, folder) == missing &&
                       RawSelection::relocate(missing, {}, folder) == missing &&
                       RawSelection::relocate(profile, lensSha, folder) == profile,
                   "never by its name alone, and an existing file stays")) return 1;
    }

    // The recipe keeps the choice; the neural strength only when the network ran.
    RawSelection::RawDevelopment saved;
    saved.profile = profile;
    saved.profileSha256 = profileSha;
    saved.manifest = other;
    saved.manifestSha256 = QStringLiteral("pinned");
    saved.normalizationEnabled = true;
    saved.engineVersion = RawSelection::engineVersion();
    saved.lensProfile = lens;
    saved.lensProfileSha256 = lensSha;
    saved.lensProfileResolved = true;
    saved.lensCorrectionEnabled = false;
    saved.chromaticAberrationEnabled = false;
    saved.developmentMode = EditRecipe::SignedDevelopment;
    saved.neuralStrength = 40;
    saved.neuralModelId = QStringLiteral("model-a");
    {
        const RawSelection::Choice choice = RawSelection::fromRecipe(saved);
        const auto applied = RawSelection::recipe(choice, EditRecipe::SignedDevelopment, true);
        const auto withoutNetwork = RawSelection::recipe(choice, {}, false);
        if (!check(applied.profile == profile && applied.profileSha256 == profileSha && applied.manifest == other &&
                       applied.manifestSha256 == QStringLiteral("pinned") && applied.lensProfile == lens &&
                       applied.lensProfileResolved && !applied.lensCorrectionEnabled &&
                       !applied.chromaticAberrationEnabled && applied.developmentMode == EditRecipe::SignedDevelopment &&
                       applied.neuralStrength == 40 && applied.neuralModelId == QStringLiteral("model-a") &&
                       applied.engineVersion == RawSelection::engineVersion() && choice.warning.isEmpty(),
                   "a recipe round-trips through the choice")) return 1;
        if (!check(withoutNetwork.neuralStrength == 0 && withoutNetwork.neuralModelId.isEmpty() &&
                       withoutNetwork.developmentMode.isEmpty(),
                   "a network that did not run is not recorded")) return 1;
        RawSelection::Choice defaults;
        const auto fallback = RawSelection::recipe(defaults, EditRecipe::StandardDevelopment, false);
        if (!check(fallback.manifest == RawSelection::defaultManifest() &&
                       fallback.manifestSha256 == RawSelection::digest(fallback.manifest),
                   "normalization records the default calibration and its digest")) return 1;
    }
    {
        // Opening: the saved choice, with a warning for each changed resource and another engine.
        RawSelection::RawDevelopment changed = saved;
        changed.profileSha256 = lensSha;
        changed.lensProfile = missing;
        changed.engineVersion = QStringLiteral("older");
        const RawSelection::Choice choice = RawSelection::fromSaved(changed);
        if (!check(choice.warning.contains(QStringLiteral("objectif enregistré manque")) &&
                       choice.warning.contains(QStringLiteral("Repli automatique")) &&
                       choice.warning.contains(QStringLiteral("moteur")),
                   "a missing lens profile, a changed profile and another engine are reported")) return 1;
        if (!check(RawSelection::fromSaved(saved).warning.isEmpty(), "an unchanged choice opens silently")) return 1;
    }
    {
        // A lens profile with a later version beside it: the photo takes that version, and says so.
        const QDir folder(QDir(directory.path()).filePath(QStringLiteral("versions")));
        const QString name = QStringLiteral("Canon (Canon RF 24-105mm F2.8 L IS USM Z)%1 - RAW.lcp");
        if (!check(QDir().mkpath(folder.path()), "versions folder")) return 1;
        const QString first = writeFile(folder.filePath(name.arg(QString())), "first");
        const QString second = writeFile(folder.filePath(name.arg(QStringLiteral(" v2"))), "second");
        const QString tenth = writeFile(folder.filePath(name.arg(QStringLiteral(" v10"))), "tenth");
        const QString otherLens = writeFile(folder.filePath(QStringLiteral("Canon (Canon RF 50mm) v3 - RAW.lcp")), "other lens");
        RawSelection::RawDevelopment raw = saved;
        raw.lensProfile = first;
        raw.lensProfileSha256 = RawSelection::digest(first);
        const auto choice = RawSelection::fromSaved(raw);
        if (!check(!otherLens.isEmpty() && choice.lensProfile == tenth &&
                       choice.lensProfileSha256 == RawSelection::digest(tenth) &&
                       choice.warning.contains(QStringLiteral("version plus récente")),
                   "the latest version of the same profile, with a message")) return 1;
        RawSelection::RawDevelopment latest = raw;
        latest.lensProfile = tenth;
        latest.lensProfileSha256 = RawSelection::digest(tenth);
        if (!check(!RawSelection::takeLaterLensProfile(latest) && RawSelection::fromSaved(latest).warning.isEmpty(),
                   "the latest version opens silently")) return 1;
        // A profile whose bytes changed is reported, not replaced.
        RawSelection::RawDevelopment altered = raw;
        altered.lensProfileSha256 = RawSelection::digest(second);
        if (!check(!RawSelection::takeLaterLensProfile(altered) && altered.lensProfile == first &&
                       RawSelection::fromSaved(altered).warning.contains(QStringLiteral("objectif enregistré manque")),
                   "a changed profile is reported, not replaced")) return 1;
        RawSelection::RawDevelopment without = raw;
        without.lensProfile.clear();
        without.lensProfileSha256.clear();
        if (!check(!RawSelection::takeLaterLensProfile(without) && without.lensProfile.isEmpty(),
                   "a photo without lens profile stays without")) return 1;
        // Background work develops the same version as the opening.
        const QString photo = folder.filePath(QStringLiteral("saved.png"));
        Sidecar::Document document;
        document.raw = raw;
        bool automatic = false;
        QString key;
        if (!check(QImage(8, 8, QImage::Format_RGB32).save(photo, "PNG") && Sidecar::write(photo, document), "photo saved")) return 1;
        const auto options = RawSelection::optionsForFile(photo, &automatic, &key);
        if (!check(options.lcpProfileOverride == tenth && !key.isEmpty(), "background work takes the latest version too")) return 1;
    }
    {
        // IPR's own calibration follows the running IPR; one the user chose stays.
        RawSelection::RawDevelopment raw = saved;
        raw.manifest = QStringLiteral("C:/removed/IPR-0.5/bin/config/raw-normalization.json");
        raw.manifestSha256 = profileSha;
        const QString current = RawSelection::defaultManifest();
        if (!check(!current.isEmpty() && RawSelection::fromSaved(raw).manifest == current &&
                       RawSelection::fromSaved(saved).manifest == other,
                   "the calibration of a removed IPR is replaced by the current one")) return 1;
        const QString photo = QDir(directory.path()).filePath(QStringLiteral("calibrated.png"));
        Sidecar::Document document;
        document.raw = raw;
        bool automatic = false;
        QString key;
        if (!check(QImage(8, 8, QImage::Format_RGB32).save(photo, "PNG") && Sidecar::write(photo, document), "photo saved")) return 1;
        if (!check(RawSelection::optionsForFile(photo, &automatic, &key).normalizationManifest == current,
                   "background work takes the current calibration too")) return 1;
    }
    {
        // Decoder options: a pinned resource whose bytes changed is dropped, never applied.
        RawSelection::Choice choice = RawSelection::fromRecipe(saved);
        choice.manifestSha256.clear();
        auto options = RawSelection::options(choice, true);
        if (!check(options.dcpProfileOverride == profile && options.lcpProfileOverride == lens &&
                       !options.automaticLcpSelection && !options.lensCorrectionEnabled &&
                       options.normalizationManifest == other && options.signedDevelopment &&
                       options.retainPreLensSignal && options.preferCameraNeutral && options.listDcpProfiles &&
                       !options.useNormalizationEnvironment,
                   "the options follow the choice")) return 1;
        choice.profileSha256 = lensSha;
        choice.lensProfileSha256 = profileSha;
        choice.lensProfileResolved = false;
        choice.manifestSha256 = QStringLiteral("changed");
        options = RawSelection::options(choice, false);
        if (!check(options.dcpProfileOverride.isEmpty() && options.lcpProfileOverride.isEmpty() &&
                       !options.automaticLcpSelection && options.normalizationManifest.isEmpty() &&
                       !options.signedDevelopment,
                   "changed bytes are dropped")) return 1;
        choice.normalizationEnabled = false;
        choice.manifestSha256.clear();
        if (!check(RawSelection::options(choice, false).normalizationManifest.isEmpty(),
                   "no manifest without normalization")) return 1;
    }
    {
        // Background work: the sidecar's options, and no cache identity for a changed resource.
        const QString photo = QDir(directory.path()).filePath(QStringLiteral("photo.png"));
        if (!check(QImage(8, 8, QImage::Format_RGB32).save(photo, "PNG"), "photo written")) return 1;
        bool automatic = true;
        QString key;
        auto options = RawSelection::optionsForFile(photo, &automatic, &key);
        if (!check(!automatic && !key.isEmpty() && options.normalizationManifest == RawSelection::defaultManifest() &&
                       options.automaticLcpSelection,
                   "a photo without sidecar takes the defaults")) return 1;
        Sidecar::Document document;
        document.raw = saved;
        document.raw.normalizationEnabled = false;
        document.settings.automaticWhiteBalance = true;
        if (!check(Sidecar::write(photo, document), "sidecar written")) return 1;
        options = RawSelection::optionsForFile(photo, &automatic, &key);
        // The development mode follows the camera, not the saved recipe: a PNG is never signed.
        if (!check(automatic && !key.isEmpty() && options.dcpProfileOverride == profile &&
                       options.normalizationManifest.isEmpty() && !options.signedDevelopment &&
                       !RawSelection::signedDevelopment(photo),
                   "a saved choice is read back")) return 1;
        // The Canon CR2 and CR3 are developed signed, whatever their case; other formats standard.
        if (!check(RawSelection::signedDevelopment(QStringLiteral("a/IMG_1.CR2")) &&
                       RawSelection::signedDevelopment(QStringLiteral("6V1A0001.cr3")) &&
                       !RawSelection::signedDevelopment(QStringLiteral("scan.dng")) &&
                       !RawSelection::signedDevelopment(QStringLiteral("photo.jpg")) &&
                       !RawSelection::signedDevelopment(QStringLiteral("no-extension")),
                   "the CR2 and CR3 are developed signed")) return 1;
        document.raw.profileSha256 = lensSha;
        if (!check(Sidecar::write(photo, document), "sidecar rewritten")) return 1;
        RawSelection::optionsForFile(photo, &automatic, &key);
        if (!check(key.isEmpty(), "a changed pinned resource has no cache identity")) return 1;

        const QString base = RawSelection::cacheKey(photo, false, profile);
        if (!check(RawSelection::cacheKey(missing, false).isEmpty() && base == RawSelection::cacheKey(photo, false, profile) &&
                       base != RawSelection::cacheKey(photo, true, profile) &&
                       base != RawSelection::cacheKey(photo, false, other) &&
                       base != RawSelection::cacheKey(photo, false, profile, {}, {}, false, false) &&
                       base != RawSelection::cacheKey(photo, false, profile, {}, {}, false, true, true, false, 40),
                   "the cache identity changes with each development choice")) return 1;
    }
    {
        // A recipe of the other development mode is told; the same mode, or none, is not.
        RawSelection::Choice choice;
        RawSelection::warnOtherMode(choice, {}, true);
        RawSelection::warnOtherMode(choice, EditRecipe::SignedDevelopment, true);
        RawSelection::warnOtherMode(choice, EditRecipe::StandardDevelopment, false);
        if (!check(choice.warning.isEmpty(), "the same development mode opens silently")) return 1;
        RawSelection::warnOtherMode(choice, EditRecipe::StandardDevelopment, true);
        if (!check(choice.warning.contains(QStringLiteral("développée en signé")), "a standard recipe now signed is told")) return 1;
        choice.warning.clear();
        RawSelection::warnOtherMode(choice, EditRecipe::SignedDevelopment, false);
        if (!check(choice.warning.contains(QStringLiteral("développée en standard")), "a signed recipe now standard is told")) return 1;
    }
    {
        // The calibration follows its bytes; a first digest is taken silently, a changed one told.
        RawSelection::Choice choice;
        choice.manifest = other;
        RawSelection::followCalibration(choice);
        if (!check(choice.manifestSha256 == RawSelection::digest(other) && choice.warning.isEmpty(),
                   "a first calibration digest is taken silently")) return 1;
        RawSelection::followCalibration(choice);
        if (!check(choice.warning.isEmpty(), "an unchanged calibration stays silent")) return 1;
        choice.manifestSha256 = QStringLiteral("former bytes");
        RawSelection::followCalibration(choice);
        if (!check(choice.manifestSha256 == RawSelection::digest(other) && choice.warning.contains(QStringLiteral("calibration")),
                   "updated calibration bytes are followed and told")) return 1;
        RawSelection::Choice off;
        off.manifest = other;
        off.normalizationEnabled = false;
        RawSelection::followCalibration(off);
        if (!check(off.manifestSha256.isEmpty(), "no calibration followed without normalization")) return 1;
        RawSelection::Choice gone;
        gone.manifest = missing;
        gone.manifestSha256 = QStringLiteral("kept");
        RawSelection::followCalibration(gone);
        if (!check(gone.manifestSha256 == QStringLiteral("kept") && gone.warning.isEmpty(), "a missing calibration changes nothing")) return 1;
    }
    {
        // The profiles chosen automatically become the photo's own.
        ImageMetadata metadata;
        metadata.lcpPath = lens;
        metadata.lcpSha256 = lensSha;
        metadata.dcpProfile = QStringLiteral("camera");
        metadata.availableDcpProfiles = {other, profile};
        RawSelection::Choice choice;
        RawSelection::keepResolvedProfiles(choice, metadata, true);
        if (!check(choice.lensProfile == lens && choice.lensProfileSha256 == lensSha && choice.lensProfileResolved &&
                       choice.cameraProfile == profile && choice.profileSha256 == profileSha,
                   "the automatic lens and camera profiles are kept")) return 1;
        RawSelection::Choice image;
        RawSelection::keepResolvedProfiles(image, metadata, false);
        if (!check(!image.lensProfileResolved && image.lensProfile.isEmpty(), "an image that is not RAW keeps no lens profile")) return 1;
        RawSelection::Choice chosen;
        chosen.cameraProfile = other;
        chosen.lensProfileResolved = true;
        metadata.lcpPath.clear();
        RawSelection::keepResolvedProfiles(chosen, metadata, true);
        if (!check(chosen.cameraProfile == other && chosen.lensProfile.isEmpty(), "a profile the user chose stays")) return 1;
        RawSelection::Choice none;
        RawSelection::keepResolvedProfiles(none, metadata, true);
        if (!check(none.lensProfileResolved && none.lensProfile.isEmpty(), "no lens profile is kept as none")) return 1;
    }
    {
        // The former camera signal serves again only when nothing before the profile changed.
        RawDecoder::DcpSource source;
        source.cameraRgb = ipr::Image::zeros(ipr::Size(4, 4), ipr::Depth::F32, 3);
        source.metadata.lcpPath = lens;
        source.metadata.lcpSha256 = lensSha;
        source.preLensSignal = source.signedDevelopment = true;
        RawSelection::Choice choice;
        choice.normalizationEnabled = false;
        RawDecoder::Options options;
        options.automaticLcpSelection = false;
        options.lcpProfileOverride = lens;
        const auto reuses = [&] { return RawSelection::reusesCameraSignal(source, options, choice, false, true); };
        if (!check(reuses(), "a change after the camera signal reuses it")) return 1;
        if (!check(!RawSelection::reusesCameraSignal(source, options, choice, true, true) &&
                       !RawSelection::reusesCameraSignal(source, options, choice, false, false),
                   "another white balance or development decodes again")) return 1;
        choice.lensCorrectionEnabled = false;
        if (!check(!reuses(), "another lens correction decodes again")) return 1;
        choice.lensCorrectionEnabled = true;
        choice.normalizationEnabled = true;
        if (!check(!reuses(), "a calibration decodes again")) return 1;
        choice.normalizationEnabled = false;
        options.lcpProfileOverride = other;
        if (!check(!reuses(), "another lens profile decodes again")) return 1;
        options.lcpProfileOverride = lens;
        options.automaticLcpSelection = true;
        if (!check(!reuses(), "an automatic lens choice decodes again")) return 1;
        options.automaticLcpSelection = false;
        choice.cameraProfile = profile;
        if (!check(!reuses(), "a chosen camera profile without its path decodes again")) return 1;
        options.dcpProfileOverride = profile;
        if (!check(reuses(), "a chosen camera profile reuses the signal")) return 1;
        options.cfaStageFactory = [](const RawInput::Input &) { return RawDevelopment::CfaStage{}; };
        if (!check(!reuses(), "a neural stage decodes again")) return 1;
        options.cfaStageFactory = {};
        source.cameraRgb = {};
        if (!check(!reuses(), "no former signal, no reuse")) return 1;
    }
    {
        // Texts of the RAW panel.
        RawSelection::Choice choice;
        choice.cameraProfile = missing;
        const QVariantList profiles = RawSelection::cameraProfiles(choice, {profile});
        if (!check(profiles.size() == 3 && profiles.at(0).toMap().value("path").toString().isEmpty() &&
                       profiles.at(1).toMap().value("path").toString() == profile &&
                       profiles.at(2).toMap().value("path").toString() == missing,
                   "automatic, the available profiles, then a saved one missing")) return 1;
        ImageMetadata metadata;
        metadata.dcpProfile = QStringLiteral("Canon EOS 60D");
        choice.warning = QStringLiteral("changé. ");
        choice.normalizationEnabled = false;
        const QString status = RawSelection::developmentStatus(choice, metadata, true, false);
        if (!check(status.startsWith(QStringLiteral("Attention : changé.")) && status.contains(QStringLiteral("Canon EOS 60D")) &&
                       status.endsWith(QStringLiteral("Normalisation désactivée.")) &&
                       RawSelection::developmentStatus(choice, metadata, false, false).startsWith(QStringLiteral("Ouvrez")),
                   "the status names the profile, the warning and the normalization")) return 1;
        choice.lensCorrectionEnabled = false;
        if (!check(RawSelection::opticalStatus(choice, metadata, true).contains(QStringLiteral("Correction objectif désactivée")) &&
                       RawSelection::opticalStatus(choice, metadata, false).contains(QStringLiteral("RAW")),
                   "the optical status follows the switches")) return 1;
    }
    std::cout << "raw selection tests passed\n";
    return 0;
}
