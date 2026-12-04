#ifndef IPR_RAW_RAWDECODER_H
#define IPR_RAW_RAWDECODER_H

#include "CameraProfileEngine.h"
#include "ColorPipeline.h"
#include "ImageMetadata.h"
#include "RawDevelopment.h"
#include "RawInput.h"

#include <QImage>
#include <QSize>
#include <QDateTime>
#include <QString>
#include <QStringList>
#include <array>
#include <functional>
#include <memory>
#include <optional>

namespace RawDecoder {


// One immutable, pre-DCP buffer for the active image only (not an unbounded cache).
// LCP and LibRaw WB have already been applied. Auto WB/normalization needs decode;
// manual temperature/tint edits reuse the camera-space working context.
struct DcpSource
{
    ipr::Image cameraRgb;   // the working context's signal, shared read only
    std::shared_ptr<const CameraProfileEngine::DcpWorkingContext> workingContext;
    ImageMetadata metadata;
    std::optional<double> whiteBalanceKelvin;
    QString defaultProfile;
    bool automaticWhiteBalance = false;
    bool lensCorrectionEnabled = true;
    bool chromaticAberrationEnabled = true;
    bool preLensSignal = false;       // decoded with Options::retainPreLensSignal
    bool signedDevelopment = false;   // decoded with Options::signedDevelopment
};

struct CameraMosaic
{
    ipr::Image pixels; // F32, same levels and orientation as the camera RGB before optics
    std::array<std::array<int, 2>, 2> channels{}; // RGB channel at each oriented Bayer site
    CameraProfileEngine::LcpSampling optical;
};

struct Options
{
    bool automaticWhiteBalance = true;
    QStringList profileDirectories;
    // Model/profile/sensor-mode policy; never selected from camera name alone.
    QString normalizationManifest;
    QString dcpProfileOverride;
    QString lcpProfileOverride;
    bool automaticLcpSelection = true;
    bool lensCorrectionEnabled = true;
    bool chromaticAberrationEnabled = true;
    bool useNormalizationEnvironment = true;
    bool listDcpProfiles = false;
    bool preferCameraNeutral = false;
    // Development policy B (values below the black kept, RawDevelopment::Policy::Signed)
    // for the comparison bench; the application keeps policy A, LibRaw's.
    bool signedDevelopment = false;
    // Keep the camera signal before the lens corrections in the DCP context (the
    // editor's experimental camera-signal denoise): one more camera buffer.
    bool retainPreLensSignal = false;
    std::shared_ptr<DcpSource> retainedDcpSource;
    std::function<bool()> cancellationRequested;
    // The neural CFA denoiser (empty in the default opening): builds the stage for the
    // file's sensor data (camera, ISO, levels), or an empty stage when it does not apply.
    // Used only when IPR develops the RAW itself.
    std::function<RawDevelopment::CfaStage(const RawInput::Input &input)> cfaStageFactory;
    // Optional one-shot output, filled only for a successful camera-space Bayer development.
    CameraMosaic *cameraMosaic = nullptr;
};

ColorPipeline::WorkingImage applyProfile(const DcpSource &source, const QString &profile,
                                        ImageMetadata *metadata, QString *error);

using DecodeFunction = std::function<ColorPipeline::WorkingImage(
    const QString &fileName, const Options &options,
    ImageMetadata *metadata, QString *error)>;

using ThumbnailFunction = std::function<QImage(
    const QString &fileName, const QSize &maximumSize, QString *error)>;

// Extension point for future formats. Register at startup, before folder discovery.
// No wildcard: an extension is advertised only when a decoder actually exists.
struct FormatOptions
{
    ThumbnailFunction thumbnail;
    QString decoderId;
    QString decoderVersion;
    std::function<QSize(const QString &)> dimensions;
    // The camera's as-shot white balance in kelvins, read without decoding the pixels.
    std::function<std::optional<double>(const QString &)> asShotWhiteBalanceKelvin;
    // For a file without an embedded preview: a quick development of its sensor data.
    ThumbnailFunction developedThumbnail;
    // IPR develops the mosaics of this format signed, keeping the signal below black (P6).
    bool signedDevelopment = false;
};

bool registerFormatHandler(const QStringList &extensions,
                           DecodeFunction decode, QString *error = nullptr,
                           const FormatOptions &format = {});
QStringList supportedExtensions();
QString backendVersion();
QSize sourceDimensions(const QString &fileName);
// Same value as the decoded image's referenceWhiteBalanceKelvin, from the metadata only.
std::optional<double> asShotWhiteBalanceKelvin(const QString &fileName);
ColorPipeline::WorkingImage decode(const QString &fileName,
                                   const Options &options = {},
                                   ImageMetadata *metadata = nullptr,
                                   QString *error = nullptr);
QImage decodeEmbeddedThumbnail(const QString &fileName,
                               const QSize &maximumSize,
                               QString *error = nullptr);
// A thumbnail developed from the sensor data, for the files without an embedded
// preview (many DNG): slower than the embedded one, and not the profile's rendering.
QImage developThumbnail(const QString &fileName,
                        const QSize &maximumSize,
                        QString *error = nullptr);

// True for a file whose format IPR develops signed: the Canon CR2 and CR3 RAW (P6).
bool developsSigned(const QString &fileName);

// A RAW read for the camera qualification: the visible mosaic as IPR's development reads it (the
// optical black reading applied, nothing developed) and the capture settings a session pairs on.
struct SensorReading
{
    RawInput::Input input;
    QString format;                                  // file suffix, upper case
    std::optional<std::array<qint64, 2>> shutter;    // seconds, as an EXIF rational
    std::optional<std::array<qint64, 2>> aperture;   // f-number, as an EXIF rational
    std::optional<qint64> sequence;                  // capture time, seconds since the epoch
    int bits = 0;                                    // of the white level
};
// Empty with a reason for a file LibRaw cannot unpack or without a Bayer mosaic.
std::optional<SensorReading> readSensor(const QString &fileName, QString *error = nullptr);
// A positive setting as the EXIF rational a camera writes: 1/n below a second when n is whole,
// tenths otherwise, reduced. Empty for a value that is not positive and finite.
std::optional<std::array<qint64, 2>> exifRational(double value);

}

#endif // IPR_RAW_RAWDECODER_H
