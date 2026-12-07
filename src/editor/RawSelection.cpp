#include "RawSelection.h"

#include "CameraProfileEngine.h"
#include "CameraProfileLibrary.h"
#include "LensSource.h"
#include "ColorPipeline.h"
#include "RawNormalization.h"
#include "Sidecar.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QVariantMap>

#include <optional>

namespace RawSelection {
namespace {

// A pinned resource is changed when its bytes differ from the recorded digest, or are gone.
bool changed(const QString &path, const QString &sha256)
{
    return !path.isEmpty() && (digest(path).isEmpty() || (!sha256.isEmpty() && digest(path) != sha256));
}

} // namespace

QString digest(const QString &path)
{
    QFile file(path);
    if (path.isEmpty() || !file.open(QIODevice::ReadOnly)) return {};
    QCryptographicHash hash(QCryptographicHash::Sha256);
    if (!hash.addData(&file)) return {};
    return QString::fromLatin1(hash.result().toHex());
}

// Relocation is allowed only for identical bytes, never by filename alone.
QString relocate(const QString &path, const QString &sha256, const QString &folder)
{
    if (path.isEmpty() || QFileInfo(path).isFile() || sha256.isEmpty()) return path;
    const QString root = QDir(QCoreApplication::applicationDirPath()).filePath(folder);
    QDirIterator files(root, {QFileInfo(path).fileName()}, QDir::Files, QDirIterator::Subdirectories);
    while (files.hasNext()) {
        const auto candidate = files.next();
        if (digest(candidate) == sha256) return candidate;
    }
    return path;
}

QString defaultManifest()
{
    const QStringList candidates{qEnvironmentVariable("IPR_RAW_NORMALIZATION_MANIFEST"),
        QDir(QCoreApplication::applicationDirPath()).filePath("config/raw-normalization.json"),
        QStringLiteral(":/config/raw-normalization.json")};
    for (const auto &path : candidates)
        if (!path.isEmpty() && QFileInfo(path).isFile()) return QFileInfo(path).absoluteFilePath();
    return {};
}

bool signedDevelopment(const QString &path)
{
    return RawDecoder::developsSigned(path);
}

QString manifest(const Choice &choice)
{
    return choice.manifest.isEmpty() ? defaultManifest() : choice.manifest;
}

QString engineVersion()
{
    return ColorPipeline::engineIdentity() + QStringLiteral("|libraw=") + RawDecoder::backendVersion();
}

Choice fromRecipe(const RawDevelopment &raw)
{
    Choice choice;
    choice.cameraProfile = raw.profile;
    choice.profileSha256 = raw.profileSha256;
    choice.manifest = raw.manifest;
    choice.manifestSha256 = raw.manifestSha256;
    choice.normalizationEnabled = raw.normalizationEnabled;
    choice.lensProfile = raw.lensProfile;
    choice.lensProfileSha256 = raw.lensProfileSha256;
    choice.lensProfileResolved = raw.lensProfileResolved;
    choice.lensCorrectionEnabled = raw.lensCorrectionEnabled;
    choice.chromaticAberrationEnabled = raw.chromaticAberrationEnabled;
    choice.neuralStrength = raw.neuralStrength;
    choice.neuralModelId = raw.neuralModelId;
    return choice;
}

bool takeLaterLensProfile(RawDevelopment &raw)
{
    const QString saved = relocate(raw.lensProfile, raw.lensProfileSha256, QStringLiteral("profiles"));
    if (saved.isEmpty() || changed(saved, raw.lensProfileSha256))
        return false;   // reported as such, never replaced silently
    const QString later = CameraProfileEngine::laterLcpVersion(saved);
    const QString sha256 = digest(later);
    if (sha256.isEmpty())
        return false;
    raw.lensProfile = later;
    raw.lensProfileSha256 = sha256;
    return true;
}

void useCurrentCalibration(RawDevelopment &raw)
{
    const QString current = defaultManifest();
    if (!current.isEmpty() && raw.manifest.endsWith(QLatin1String("/config/raw-normalization.json")))
        raw.manifest = current;
}

void warnOtherMode(Choice &choice, const QString &savedMode, bool signedDevelopment)
{
    if (savedMode.isEmpty() || (savedMode == EditRecipe::SignedDevelopment) == signedDevelopment)
        return;
    choice.warning += signedDevelopment
        ? QCoreApplication::translate("RawSelection", "Photo retouchée en développement standard : elle est désormais développée en signé, comme tout RAW CR2 ou CR3. Les réglages sont conservés. ")
        : QCoreApplication::translate("RawSelection", "Photo retouchée en développement signé : elle est désormais développée en standard, comme tout fichier de ce format. Les réglages sont conservés. ");
}

void followCalibration(Choice &choice)
{
    if (!choice.normalizationEnabled)
        return;
    const QString current = digest(manifest(choice));
    if (current.isEmpty() || current == choice.manifestSha256)
        return;
    if (!choice.manifestSha256.isEmpty())
        choice.warning += QCoreApplication::translate("RawSelection", "Configuration de calibration mise à jour automatiquement. ");
    choice.manifestSha256 = current;
}

void keepResolvedProfiles(Choice &choice, const ImageMetadata &metadata, bool rawFile)
{
    if (!choice.lensProfileResolved && rawFile) {
        choice.lensProfile = metadata.lcpPath;
        choice.lensProfileSha256 = metadata.lcpSha256;
        choice.lensProfileResolved = true;   // an intentionally absent profile too
    }
    if (!choice.cameraProfile.isEmpty())
        return;
    for (const auto &path : metadata.availableDcpProfiles)
        if (QFileInfo(path).completeBaseName() == metadata.dcpProfile) {
            choice.cameraProfile = path;
            choice.profileSha256 = digest(path);
            return;
        }
}

bool reusesCameraSignal(const RawDecoder::DcpSource &source, const RawDecoder::Options &options, const Choice &choice,
                        bool automaticWhiteBalance, bool signedDevelopment)
{
    return !options.cfaStageFactory && !choice.normalizationEnabled && !source.cameraRgb.empty() &&
        source.automaticWhiteBalance == automaticWhiteBalance &&
        source.lensCorrectionEnabled == choice.lensCorrectionEnabled &&
        source.chromaticAberrationEnabled == choice.chromaticAberrationEnabled &&
        source.preLensSignal == signedDevelopment && source.signedDevelopment == signedDevelopment &&
        !options.automaticLcpSelection && source.metadata.lcpPath == options.lcpProfileOverride &&
        source.metadata.lcpSha256 == digest(options.lcpProfileOverride) &&
        (choice.cameraProfile.isEmpty() || !options.dcpProfileOverride.isEmpty());
}

Choice fromSaved(const RawDevelopment &saved)
{
    RawDevelopment raw = saved;
    useCurrentCalibration(raw);
    const bool later = takeLaterLensProfile(raw);
    Choice choice = fromRecipe(raw);
    if (later)
        choice.warning += QCoreApplication::translate("RawSelection", "Le profil d’objectif a été remplacé par sa version plus récente : le cadrage peut changer légèrement. ");
    choice.cameraProfile = relocate(raw.profile, raw.profileSha256, QStringLiteral("profiles"));
    choice.manifest = relocate(raw.manifest, raw.manifestSha256, QStringLiteral("config"));
    choice.lensProfile = relocate(raw.lensProfile, raw.lensProfileSha256, QStringLiteral("profiles"));
    if (changed(choice.lensProfile, choice.lensProfileSha256))
        choice.warning += QCoreApplication::translate("RawSelection", "Le profil d’objectif enregistré manque ou a changé. Choisissez à nouveau un profil pour appliquer les corrections optiques. ");
    if (changed(choice.cameraProfile, choice.profileSha256))
        choice.warning += QCoreApplication::translate("RawSelection", "Une ressource enregistrée est absente ou modifiée. Repli automatique ; rendu non garanti. ");
    if (!raw.engineVersion.isEmpty() && raw.engineVersion != engineVersion())
        choice.warning += QCoreApplication::translate("RawSelection", "La version du moteur de rendu a changé. ");
    return choice;
}

RawDevelopment recipe(const Choice &choice, const QString &developmentMode, bool neuralApplied)
{
    const QString applied = choice.manifest.isEmpty() && choice.normalizationEnabled ? defaultManifest() : choice.manifest;
    return {choice.cameraProfile, choice.profileSha256, applied,
            choice.manifestSha256.isEmpty() ? digest(applied) : choice.manifestSha256,
            choice.normalizationEnabled, engineVersion(),
            choice.lensProfile, choice.lensProfileSha256, choice.lensProfileResolved,
            choice.lensCorrectionEnabled, choice.chromaticAberrationEnabled,
            developmentMode, neuralApplied ? choice.neuralStrength : 0,
            neuralApplied ? choice.neuralModelId : QString()};
}

RawDecoder::Options options(const Choice &choice, bool signedDevelopment)
{
    RawDecoder::Options options;
    options.dcpProfileOverride = choice.cameraProfile;
    options.lcpProfileOverride = choice.lensProfile;
    options.automaticLcpSelection = !choice.lensProfileResolved;
    options.lensCorrectionEnabled = choice.lensCorrectionEnabled;
    options.chromaticAberrationEnabled = choice.chromaticAberrationEnabled;
    if (!choice.lensProfileSha256.isEmpty() && digest(options.lcpProfileOverride) != choice.lensProfileSha256) {
        options.lcpProfileOverride.clear();
        options.automaticLcpSelection = false;
    }
    options.normalizationManifest = choice.normalizationEnabled ? manifest(choice) : QString();
    // Never silently apply bytes different from the saved recipe.
    if (!choice.profileSha256.isEmpty() && digest(options.dcpProfileOverride) != choice.profileSha256)
        options.dcpProfileOverride.clear();
    if (!choice.manifestSha256.isEmpty() && digest(options.normalizationManifest) != choice.manifestSha256)
        options.normalizationManifest.clear();
    options.useNormalizationEnvironment = false;
    options.listDcpProfiles = true;
    options.preferCameraNeutral = true;
    // Experimental camera-signal denoise: the signed development (values below the
    // black kept) and the signal before the lens corrections.
    options.signedDevelopment = signedDevelopment;
    options.retainPreLensSignal = signedDevelopment;
    return options;
}

RawDecoder::Options optionsForFile(const QString &path, bool *automaticWhiteBalance, QString *key)
{
    const std::optional<Sidecar::Document> document = Sidecar::read(path);
    const bool saved = document.has_value();
    RawDevelopment raw = saved ? document->raw : RawDevelopment{};
    takeLaterLensProfile(raw);
    useCurrentCalibration(raw);
    RawDecoder::Options options;
    options.automaticWhiteBalance = saved && document->settings.automaticWhiteBalance;
    *automaticWhiteBalance = options.automaticWhiteBalance;
    options.preferCameraNeutral = true;
    options.listDcpProfiles = true;
    options.useNormalizationEnvironment = false;
    options.dcpProfileOverride = relocate(raw.profile, raw.profileSha256, QStringLiteral("profiles"));
    options.lcpProfileOverride = relocate(raw.lensProfile, raw.lensProfileSha256, QStringLiteral("profiles"));
    options.automaticLcpSelection = !raw.lensProfileResolved;
    options.lensCorrectionEnabled = raw.lensCorrectionEnabled;
    options.chromaticAberrationEnabled = raw.chromaticAberrationEnabled;
    options.signedDevelopment = signedDevelopment(path);
    options.retainPreLensSignal = options.signedDevelopment;
    if (!saved || raw.normalizationEnabled) {
        options.normalizationManifest = relocate(raw.manifest, raw.manifestSha256, QStringLiteral("config"));
        if (options.normalizationManifest.isEmpty()) options.normalizationManifest = defaultManifest();
    }
    // Invalid pinned resources are handled with warnings by foreground import;
    // speculative work must never cache a silent replacement.
    if ((!raw.profileSha256.isEmpty() && digest(options.dcpProfileOverride) != raw.profileSha256) ||
        (!raw.lensProfileSha256.isEmpty() && digest(options.lcpProfileOverride) != raw.lensProfileSha256)) {
        key->clear();
        return options;
    }
    *key = cacheKey(path, options.automaticWhiteBalance, options.dcpProfileOverride,
        options.normalizationManifest, options.lcpProfileOverride, raw.lensProfileResolved,
        options.lensCorrectionEnabled, options.chromaticAberrationEnabled,
        options.retainPreLensSignal && options.signedDevelopment);
    return options;
}

QString cacheKey(const QString &fileName, bool automaticWhiteBalance, const QString &profile, const QString &manifest,
                 const QString &lensProfile, bool lensResolved, bool lensCorrection, bool chromaticAberration,
                 bool cameraSignalExperiment, int neuralStrength, const QString &neuralModelId)
{
    const QFileInfo fileInfo(fileName);
    if (!fileInfo.exists() || !fileInfo.isFile())
        return {};

    const QString canonicalPath = fileInfo.canonicalFilePath();
    const QString path = canonicalPath.isEmpty() ? fileInfo.absoluteFilePath() : canonicalPath;
    const QFileInfo profileInfo(profile);
    return QStringLiteral("%1\x1f%2\x1f%3\x1f%4\x1f%5\x1f%6\x1f%7\x1f%8")
        .arg(path)
        .arg(fileInfo.size())
        .arg(fileInfo.lastModified().toMSecsSinceEpoch())
        .arg(automaticWhiteBalance ? 1 : 0)
        .arg(RawNormalization::cacheToken(manifest))
        .arg(profile + digest(profile)).arg(profileInfo.size()).arg(profileInfo.lastModified().toMSecsSinceEpoch())
        + QStringLiteral("|engine=") + ColorPipeline::engineIdentity()
        + QStringLiteral("|lcp=%1|resolved=%2|lens=%3|ca=%4")
            .arg(lensProfile + digest(lensProfile)).arg(lensResolved)
            .arg(lensCorrection).arg(chromaticAberration)
        + (lensResolved ? QString() : QStringLiteral("|source=") + LensSource::cacheToken())
        + (cameraSignalExperiment ? QStringLiteral("|signed-prelens") : QString())
        + QStringLiteral("|neural=%1:%2").arg(neuralStrength).arg(neuralModelId);
}

QVariantList cameraProfiles(const Choice &choice, const QStringList &available)
{
    const auto originOf = [](CameraProfileLibrary::Origin origin) {
        switch (origin) {
        case CameraProfileLibrary::Origin::Own: return QStringLiteral("own");
        case CameraProfileLibrary::Origin::Ipr: return QStringLiteral("ipr");
        case CameraProfileLibrary::Origin::Adobe: return QStringLiteral("adobe");
        case CameraProfileLibrary::Origin::Other: break;
        }
        return QStringLiteral("other");
    };
    QVariantList result{QVariantMap{{"name", QCoreApplication::translate("RawSelection", "Automatique (catalogue)")}, {"path", QString()}}};
    for (const CameraProfileLibrary::Profile &profile : CameraProfileLibrary::described(available))
        result.append(QVariantMap{{"name", profile.name}, {"path", profile.path}, {"origin", originOf(profile.origin)}, {"style", profile.style}});
    if (!choice.cameraProfile.isEmpty() && !available.contains(choice.cameraProfile))
        result.append(QVariantMap{{"name", QCoreApplication::translate("RawSelection", "IPR ne retrouve pas le profil « %1 ». Choisissez un profil dans Développement RAW.")
                                               .arg(QFileInfo(choice.cameraProfile).completeBaseName())},
                                  {"path", choice.cameraProfile}});
    return result;
}

QString profileName(const Choice &choice, const ImageMetadata &metadata)
{
    const bool chosen = !choice.cameraProfile.isEmpty() && QFileInfo(choice.cameraProfile).completeBaseName() == metadata.dcpProfile;
    return chosen ? CameraProfileLibrary::described({choice.cameraProfile}).front().name : metadata.dcpProfile;
}

QString developmentStatus(const Choice &choice, const ImageMetadata &metadata, bool hasImage,
                          bool automaticWhiteBalance)
{
    if (!hasImage)
        return QCoreApplication::translate("RawSelection", "Ouvrez un RAW pour choisir son profil.");
    const QString profile = metadata.dcpProfile.isEmpty()
        ? QCoreApplication::translate("RawSelection", "aucun DCP (image non RAW ou matrice LibRaw)") : profileName(choice, metadata);
    const QString warning = choice.warning + metadata.developmentWarning;
    const QString prefix = (warning.isEmpty() ? QString() : QCoreApplication::translate("RawSelection", "Attention : %1\n").arg(warning))
        + QCoreApplication::translate("RawSelection", "Profil utilisé : %1\n").arg(profile);
    if (!choice.normalizationEnabled)
        return prefix + QCoreApplication::translate("RawSelection", "Normalisation désactivée.");
    if (manifest(choice).isEmpty())
        return prefix + QCoreApplication::translate("RawSelection", "Choisissez un fichier de calibration compatible pour cette photo.");
    if (metadata.rawNormalizationApplied) {
        QString status = prefix + QCoreApplication::translate("RawSelection", "Normalisation appliquée — blanc %1, base %2 EV.\n%3")
            .arg(metadata.normalizationWhiteLevel)
            .arg(metadata.normalizationBaselineExposureEv, 0, 'f', 2)
            .arg(metadata.normalizationProvenance);
        if (metadata.profileExposureCompensationEv != 0.0)
            status += QCoreApplication::translate("RawSelection", "\nCompensation de rendu du profil : %1 EV ; base effective %2 EV.\n%3")
                .arg(metadata.profileExposureCompensationEv, 0, 'f', 2)
                .arg(metadata.normalizationBaselineExposureEv + metadata.profileExposureCompensationEv, 0, 'f', 2)
                .arg(metadata.profileRenderingProvenance);
        return status;
    }
    if (automaticWhiteBalance)
        return prefix + QCoreApplication::translate("RawSelection", "Choisissez la balance des blancs du boîtier pour appliquer la calibration RAW.");
    return prefix + QCoreApplication::translate("RawSelection", "Normalisation non appliquée. %1").arg(metadata.normalizationReason);
}

QString opticalStatus(const Choice &choice, const ImageMetadata &metadata, bool rawImage)
{
    if (!rawImage) return QCoreApplication::translate("RawSelection", "Ouvrez un RAW compatible pour régler les corrections optiques.");
    QString status = metadata.lcpProfile.isEmpty()
        ? QCoreApplication::translate("RawSelection", "Aucun profil d’objectif utilisé.") : QCoreApplication::translate("RawSelection", "Profil d’objectif utilisé : %1").arg(metadata.lcpProfile);
    status += QStringLiteral("\n") + (!choice.lensCorrectionEnabled ? QCoreApplication::translate("RawSelection", "Correction objectif désactivée.")
        : QCoreApplication::translate("RawSelection", "Distorsion : %1 ; vignettage : %2.")
            .arg(metadata.lensGeometryApplied ? QCoreApplication::translate("RawSelection", "appliquée") : QCoreApplication::translate("RawSelection", "non appliquée"))
            .arg(metadata.lensVignettingApplied ? QCoreApplication::translate("RawSelection", "appliqué") : QCoreApplication::translate("RawSelection", "non appliqué")));
    status += QStringLiteral("\n") + (!choice.chromaticAberrationEnabled ? QCoreApplication::translate("RawSelection", "Aberration chromatique désactivée.")
        : metadata.chromaticAberrationApplied ? QCoreApplication::translate("RawSelection", "La correction des franges latérales est appliquée.")
        : QCoreApplication::translate("RawSelection", "Le profil d’objectif ne fournit pas de correction des franges latérales."));
    return status;
}

} // namespace RawSelection
