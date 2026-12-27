#ifndef IPR_EDITOR_RAWSELECTION_H
#define IPR_EDITOR_RAWSELECTION_H

#include "EditRecipe.h"
#include "ImageMetadata.h"
#include "RawDecoder.h"

#include <QString>
#include <QStringList>
#include <QVariantList>

// The RAW development chosen for a photo (palier E4 of plan-imageeditor-orchestrateur): its camera
// profile, calibration manifest and lens profile, each pinned by the digest of its bytes, the lens
// corrections and the neural strength. Stateless functions turn the choice into decoder options,
// a recipe, a cache identity and the texts of the RAW panel.
namespace RawSelection {

using RawDevelopment = EditRecipe::RawDevelopment;

struct Choice
{
    QString cameraProfile;         // empty: chosen by the catalogue
    QString profileSha256;
    QString manifest;              // empty: the default calibration
    QString manifestSha256;
    bool normalizationEnabled = true;
    QString lensProfile;
    QString lensProfileSha256;
    bool lensProfileResolved = false;
    bool lensCorrectionEnabled = true;
    bool chromaticAberrationEnabled = true;
    int neuralStrength = 0;
    QString neuralModelId;
    QString warning;               // what differs from the saved recipe, shown in the RAW panel
};

// The SHA-256 of a file's bytes, empty when it cannot be read.
QString digest(const QString &path);
// A missing resource found again under the application's `folder`, by its bytes only.
QString relocate(const QString &path, const QString &sha256, const QString &folder);
// The calibration the IHM applies by default (ADR-0007), empty when none is installed.
QString defaultManifest();
// The manifest the choice applies when normalization is on.
QString manifest(const Choice &choice);
// The engine a recipe records, to warn when a photo was developed by another one.
QString engineVersion();

// The development of a photo (P6): signed for a Canon CR2 or CR3 RAW, standard for any other
// format. It follows the format only: a saved recipe in the other mode is developed again in this one.
bool signedDevelopment(const QString &path);

// A photo saved with a lens profile takes the later version installed beside it, when the saved
// one is intact: true when the recipe changed. Applies at opening, in background work and to a
// restored step, so that the former profile does not come back.
bool takeLaterLensProfile(RawDevelopment &raw);

// A photo developed with IPR's own calibration takes the one of the running IPR, wherever the
// copy that developed it was: the calibration goes with the decoder, and that copy may be gone
// or older. A calibration the user chose stays.
void useCurrentCalibration(RawDevelopment &raw);

// A recipe saved in the other development mode is developed in the format's own (P6), its settings
// kept: the choice says so.
void warnOtherMode(Choice &choice, const QString &savedMode, bool signedDevelopment);
// The calibration is live configuration: the choice follows its current bytes, and says so when it
// had recorded others.
void followCalibration(Choice &choice);
// After a development, the lens profile (even none) and the camera profile chosen automatically
// become the photo's own, so that they stay when the catalogue changes.
void keepResolvedProfiles(Choice &choice, const ImageMetadata &metadata, bool rawFile);
// Whether a new development can start from `source`, the camera signal of the former one: only the
// camera profile or what follows it changed. A neural stage or a calibration always decodes again.
bool reusesCameraSignal(const RawDecoder::DcpSource &source, const RawDecoder::Options &options, const Choice &choice,
                        bool automaticWhiteBalance, bool signedDevelopment);

// The choice a recipe records, as it is (history, refused change).
Choice fromRecipe(const RawDevelopment &raw);
// The choice saved for a photo being opened: resources found again by their bytes, and a
// warning for each one missing or changed, and for another engine.
Choice fromSaved(const RawDevelopment &raw);
// The recipe of the choice; `developmentMode` is empty for a non-RAW image, the neural
// strength is recorded only when the network was applied.
RawDevelopment recipe(const Choice &choice, const QString &developmentMode, bool neuralApplied);

// The decoder options of the open photo, without the neural stage. A pinned resource whose
// bytes changed is never applied silently: it is dropped.
RawDecoder::Options options(const Choice &choice, bool signedDevelopment);
// The options and the cache identity of a photo from its sidecar, for work done in the
// background (prefetch, batch export). `key` is empty when a pinned resource changed, which
// such work must never replace.
RawDecoder::Options optionsForFile(const QString &path, bool *automaticWhiteBalance, QString *key);
// The identity of a development in the decoded image cache.
QString cacheKey(const QString &fileName, bool automaticWhiteBalance,
                 const QString &profile = {}, const QString &manifest = {},
                 const QString &lensProfile = {}, bool lensResolved = false,
                 bool lensCorrection = true, bool chromaticAberration = true,
                 bool cameraSignalExperiment = false,
                 int neuralStrength = 0, const QString &neuralModelId = {});

// The profiles offered for the photo: automatic, the available ones, and a saved one missing.
QVariantList cameraProfiles(const Choice &choice, const QStringList &available);
// The camera profile of the photo by the name the list gives it; empty without one.
QString profileName(const Choice &choice, const ImageMetadata &metadata);
// The RAW panel's status: the profile used, the normalization, the warnings.
QString developmentStatus(const Choice &choice, const ImageMetadata &metadata, bool hasImage,
                          bool automaticWhiteBalance);
// The optical corrections applied, for a RAW image.
QString opticalStatus(const Choice &choice, const ImageMetadata &metadata, bool rawImage);

} // namespace RawSelection

#endif // IPR_EDITOR_RAWSELECTION_H
