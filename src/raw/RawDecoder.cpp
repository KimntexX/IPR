#include "RawDecoder.h"
#include "UserMessage.h"

#include "CameraDng.h"
#include "CameraProfileEngine.h"
#include "LensSource.h"
#include "CanonMakernotes.h"
#include "ExifFocalPlane.h"
#include "Demosaic.h"
#include "LibRawInput.h"
#include "RawBlackLevelEstimator.h"
#include "RawDevelopment.h"
#include "RawNormalization.h"
#include "CameraSignal.h"

#include "Parallel.h"
#include "Pixels.h"

#include <QCoreApplication>
#include <QFileInfo>
#include <QDir>
#include <QBuffer>
#include <QDebug>
#include <QElapsedTimer>
#include <QImageReader>
#include <QMutex>
#include <QMutexLocker>
#include <QSet>
#include <QFile>
#include <QCryptographicHash>
#include <QRegularExpression>

#include <algorithm>
#include <cmath>
#include <functional>
#include <limits>
#include <memory>
#include <numeric>
#include <optional>
#include <vector>

#ifdef IPR_WITH_LIBRAW
#include <libraw/libraw.h>
#endif

namespace RawDecoder {
namespace {

struct FormatHandler
{
    QStringList extensions;
    DecodeFunction decode;
    FormatOptions options;
};

struct Registry
{
    QMutex mutex;
    QList<FormatHandler> handlers;
};

Registry &registry()
{
    static Registry instance;
    return instance;
}

bool addFormatHandler(const QStringList &extensions, DecodeFunction decodeFunction,
                      QString *error, const FormatOptions &options)
{
    if (!decodeFunction || extensions.isEmpty()) {
        if (error)
            *error = QCoreApplication::translate("RawDecoder", "Un décodeur RAW et au moins une extension sont requis.");
        return false;
    }

    QStringList normalized;
    QSet<QString> unique;
    for (const QString &extension : extensions) {
        const QString value = extension.trimmed().toLower();
        static const QRegularExpression suffix(QStringLiteral("^[a-z0-9]+$"));
        if (!suffix.match(value).hasMatch() ||
            unique.contains(value)) {
            if (error)
                *error = QCoreApplication::translate("RawDecoder", "La liste d'extensions RAW est invalide.");
            return false;
        }
        unique.insert(value);
        normalized.append(value);
    }

    Registry &store = registry();
    QMutexLocker locker(&store.mutex);
    for (const FormatHandler &handler : store.handlers) {
        for (const QString &extension : normalized) {
            if (handler.extensions.contains(extension)) {
                if (error)
                    *error = QCoreApplication::translate("RawDecoder", "Un décodeur existe déjà pour .%1.")
                                 .arg(extension);
                return false;
            }
        }
    }

    store.handlers.append({normalized, std::move(decodeFunction), options});
    if (error) error->clear();
    return true;
}

#ifdef IPR_WITH_LIBRAW
class RawDecodeTimer final
{
public:
    explicit RawDecodeTimer(const QString &fileName)
        : m_fileName(QFileInfo(fileName).fileName())
        , m_enabled(qEnvironmentVariableIsSet("IPR_LOG_RAW_TIMING"))
    {
        if (m_enabled)
            m_total.start();
    }

    void mark(const char *stage)
    {
        if (!m_enabled)
            return;
        const qint64 elapsed = m_total.elapsed();
        qInfo().noquote()
            << QStringLiteral("IPR RAW timing | file=%1 | stage=%2 | elapsed_ms=%3 | delta_ms=%4")
                   .arg(m_fileName, QString::fromLatin1(stage))
                   .arg(elapsed)
                   .arg(elapsed - m_lastElapsed);
        m_lastElapsed = elapsed;
    }

    ~RawDecodeTimer()
    {
        if (m_enabled)
            mark("total");
    }

private:
    QString m_fileName;
    bool m_enabled = false;
    QElapsedTimer m_total;
    qint64 m_lastElapsed = 0;
};

// LibRaw with IPR's demosaic in place of its interpolation step (LibRaw keeps
// its callbacks protected). Only Bayer mosaics reach the callback.
class RawProcessor : public LibRaw
{
public:
    void useIprDemosaic(Demosaic::ChromaMedian median, std::function<bool()> cancelled)
    {
        m_median = median;
        m_cancelled = std::move(cancelled);
        m_failed = false;
        imgdata.params.user_qual = 0;   // no LibRaw algorithm-specific step around the callback
        callbacks.interpolate_bayer_cb = &RawProcessor::interpolateBayer;
    }
    bool demosaicFailed() const { return m_failed; }

private:
    static void interpolateBayer(void *context)
    {
        auto *self = static_cast<RawProcessor *>(static_cast<LibRaw *>(context));
        auto &d = self->imgdata;
        Demosaic::Pattern pattern{};
        for (int y = 0; y < 2; ++y)
            for (int x = 0; x < 2; ++x) {
                const int colour = self->FC(y, x);
                pattern[size_t(y)][size_t(x)] = colour == 3 ? 1 : colour;   // second green folded
            }
        try {
            // LibRaw's image: four 16-bit channels per pixel, only the site's colour set.
            const int width = d.sizes.iwidth, height = d.sizes.iheight;
            ipr::Image mosaic = ipr::Image::create({width, height}, ipr::Depth::F32, 1), rgb;
            for (int y = 0; y < height; ++y) {
                float *row = mosaic.mutableRow<float>(y);
                for (int x = 0; x < width; ++x)
                    row[x] = d.image[size_t(y) * size_t(width) + size_t(x)][pattern[size_t(y & 1)][size_t(x & 1)]] / 65535.f;
            }
            self->m_failed = !Demosaic::interpolate(mosaic, pattern, self->m_median, Demosaic::Range::NonNegative, rgb, nullptr, self->m_cancelled);
            if (!self->m_failed)
                for (int y = 0; y < height; ++y) {
                    const auto *row = rgb.row<ipr::Vec3f>(y);
                    for (int x = 0; x < width; ++x)
                        for (int c = 0; c < 3; ++c)
                            d.image[size_t(y) * size_t(width) + size_t(x)][c] =
                                std::uint16_t(std::clamp(std::lround(row[x][c] * 65535.f), 0L, 65535L));
                }
        } catch (...) {
            // never let an exception cross LibRaw: the decode fails below instead
            self->m_failed = true;
        }
    }

    Demosaic::ChromaMedian m_median = Demosaic::ChromaMedian::Off;
    std::function<bool()> m_cancelled;
    bool m_failed = false;
};

// What the user reads when LibRaw fails: a sentence in their language, LibRaw's own text in the log.
QString librawMessage(int code)
{
    qWarning().noquote() << "IPR LibRaw |" << libraw_strerror(code);
    switch (code) {
    case LIBRAW_CANCELLED_BY_CALLBACK:
        return QCoreApplication::translate("RawDecoder", "Ouverture annulée.");
    case LIBRAW_FILE_UNSUPPORTED:
        return QCoreApplication::translate("RawDecoder", "Ce format RAW n'est pas pris en charge.");
    case LIBRAW_IO_ERROR:
        return QCoreApplication::translate("RawDecoder", "Lecture du fichier impossible : il est peut-être endommagé ou inaccessible.");
    case LIBRAW_DATA_ERROR:
        return QCoreApplication::translate("RawDecoder", "Les données du RAW sont endommagées.");
    case LIBRAW_UNSUFFICIENT_MEMORY:
        return QCoreApplication::translate("RawDecoder", "Mémoire insuffisante pour décoder ce RAW.");
    case LIBRAW_NO_THUMBNAIL:
        return QCoreApplication::translate("RawDecoder", "Aucune vignette embarquée n'est disponible.");
    default:
        return QCoreApplication::translate("RawDecoder", "Décodage du RAW impossible. Le détail est dans le journal.");
    }
}

// Opens a RAW by its wide path on Windows: the local 8-bit encoding cannot hold
// every file name (accented folders such as tests/image/colorimétrie).
int openRaw(LibRaw &raw, const QString &fileName)
{
#ifdef _WIN32
    const std::wstring path = QDir::toNativeSeparators(fileName).toStdWString();
    return raw.open_file(path.c_str());
#else
    return raw.open_file(QFile::encodeName(fileName).constData());
#endif
}

// Black level read by IPR on every RAW after unpacking: measured on the
// optical black pixels and compared with LibRaw's value, which is kept when it
// agrees (RawBlackLevelEstimator). Returns true when the measurement replaced it.
bool readBlackLevel(LibRaw &raw, const QString &fileName, std::array<double, 4> *readVariance = nullptr)
{
    auto &data = raw.imgdata;
    RawBlackLevelEstimator::Input input;
    input.mosaic = data.rawdata.raw_image;
    input.rawWidth = data.sizes.raw_width;
    input.rawHeight = data.sizes.raw_height;
    input.rowStrideSamples = int(data.sizes.raw_pitch / sizeof(std::uint16_t));
    const bool canon = QString::fromLocal8Bit(data.idata.make).contains(QStringLiteral("Canon"), Qt::CaseInsensitive);
    if (canon) {
        // Canon bounds are inclusive. Prefer the left masked area: the audited
        // high-ISO image has a slightly elevated upper border. Never infer these
        // rectangles from the smaller photographic crop.
        const auto addCanonArea = [&](const libraw_area_t &area) {
            if (area.l >= 0 && area.t >= 0 && area.r > area.l && area.b > area.t &&
                area.r < input.rawWidth && area.b < input.rawHeight) {
                input.maskedAreas.push_back({area.l, area.t, area.r - area.l + 1, area.b - area.t + 1});
                return true;
            }
            return false;
        };
        if (!addCanonArea(data.makernotes.canon.LeftOpticalBlack))
            addCanonArea(data.makernotes.canon.UpperOpticalBlack);
        input.marginsAreMasked = true;
    } else {
        // Masked areas declared by the format (top, left, bottom, right; exclusive).
        for (const auto &m : data.sizes.mask)
            if (m[2] > m[0] && m[3] > m[1])
                input.maskedAreas.push_back({m[1], m[0], m[3] - m[1], m[2] - m[0]});
    }
    input.leftMargin = data.sizes.left_margin;
    input.topMargin = data.sizes.top_margin;
    input.activeWidth = data.sizes.width;
    input.activeHeight = data.sizes.height;
    input.maximum = data.color.maximum;
    input.hasCfa = data.idata.filters != 0 && data.idata.colors >= 3;
    for (int row = 0; row < 2; ++row)
        for (int column = 0; column < 2; ++column)
            input.cfaChannels[row * 2 + column] = raw.COLOR(row, column);

    if (readVariance) {
        // The read noise needs a declared optical black: Canon's makernote areas, else the masked
        // areas the format declares (CR2 of the EOS 60D). The black itself keeps its own reading.
        RawBlackLevelEstimator::Input noise = input;
        if (noise.maskedAreas.empty())
            for (const auto &m : data.sizes.mask)
                if (m[2] > m[0] && m[3] > m[1])
                    noise.maskedAreas.push_back({m[1], m[0], m[3] - m[1], m[2] - m[0]});
        *readVariance = RawBlackLevelEstimator::readNoise(noise);
    }
    const auto measured = RawBlackLevelEstimator::measure(input);
    std::array<unsigned int, 4> decoder{};
    for (int channel = 0; channel < 4; ++channel)
        decoder[size_t(channel)] = data.color.black + data.color.cblack[channel];
    const bool pattern = data.color.cblack[4] != 0 || data.rawdata.color.cblack[4] != 0;
    const auto decision = RawBlackLevelEstimator::decide(decoder, pattern, measured, int(data.color.maximum));
    const QString name = QFileInfo(fileName).fileName();
    if (decision.source != RawBlackLevelEstimator::Source::Measured) {
        if (measured.wasMeasured())
            qInfo().noquote() << QStringLiteral("IPR black | %1 | LibRaw kept (%2 %3 %4 %5), measured %6 %7 %8 %9")
                .arg(name).arg(decoder[0]).arg(decoder[1]).arg(decoder[2]).arg(decoder[3])
                .arg(measured.levels[0]).arg(measured.levels[1]).arg(measured.levels[2]).arg(measured.levels[3]);
        return false;
    }
    for (int channel = 0; channel < 4; ++channel) {
        data.color.cblack[channel] = measured.levels[size_t(channel)];
        data.rawdata.color.cblack[channel] = measured.levels[size_t(channel)];
    }
    data.color.black = 0;
    data.rawdata.color.black = 0;
    qInfo().noquote() << QStringLiteral("IPR black | %1 | measured on %2 (%3 %4 %5 %6) replaces LibRaw (%7 %8 %9 %10)")
        .arg(name, input.maskedAreas.empty() ? QStringLiteral("the CFA margins") : QStringLiteral("the optical black"))
        .arg(measured.levels[0]).arg(measured.levels[1]).arg(measured.levels[2]).arg(measured.levels[3])
        .arg(decoder[0]).arg(decoder[1]).arg(decoder[2]).arg(decoder[3]);
    return true;
}

// IPR develops the Bayer mosaics of the formats its comparison bench covers
// (Canon CR2 and CR3, as-shot white balance); LibRaw develops the others.
bool developedByIpr(const LibRaw &raw, const Options &options)
{
    const auto &d = raw.imgdata;
    return !options.automaticWhiteBalance && d.rawdata.raw_image && d.idata.filters >= 1000 &&
           d.sizes.pixel_aspect == 1.0 &&
           QString::fromLocal8Bit(d.idata.make).trimmed().compare(QStringLiteral("Canon"), Qt::CaseInsensitive) == 0;
}

// Camera RGB (F32 of three channels, white 1) to linear sRGB in place. Policy A as LibRaw's
// output stage: on the 16-bit counts, single-precision products summed in channel
// order, truncated, clipped to the 16-bit range. Policy B: the plain product.
void cameraToSrgb(ipr::Image &rgb, const ipr::Matrix33d &matrix, bool libRawGrid)
{
    float m[3][3];
    for (int r = 0; r < 3; ++r)
        for (int k = 0; k < 3; ++k) m[r][k] = float(matrix(r, k));
    constexpr float gridStep = float(1.0 / 65535.0);   // as OpenCV's u16 to f32 conversion
    ipr::parallelRows(rgb.height(), [&](int first, int last) {
        for (int y = first; y < last; ++y) {
            auto *row = rgb.mutableRow<ipr::Vec3f>(y);
            for (int x = 0; x < rgb.width(); ++x) {
                ipr::Vec3f in = row[x];
                if (libRawGrid)
                    for (int k = 0; k < 3; ++k) in[k] = float(std::lround(in[k] * 65535.f));
                for (int r = 0; r < 3; ++r) {
                    float sum = 0.f;
                    for (int k = 0; k < 3; ++k) sum += m[r][k] * in[k];
                    row[x][r] = libRawGrid ? float(std::clamp(int(sum), 0, 65535)) * gridStep : sum;
                }
            }
        }
    });
}

std::optional<double> estimateWhiteBalanceKelvin(const LibRaw &raw)
{
    const auto &color = raw.imgdata.color;

    // LibRaw's cam_xyz expresses how the camera's native channels respond
    // to a scene color given in XYZ (camRGB = cam_xyz * XYZ), not the
    // reverse. To recover the XYZ chromaticity of a camera-neutral RGB
    // triplet we must invert this 3x3 matrix (the 4th row/column, used
    // only by non-RGB sensors, is ignored like in the rest of this file).
    double matrix[3][3];
    for (int row = 0; row < 3; ++row)
        for (int column = 0; column < 3; ++column)
            matrix[row][column] = color.cam_xyz[row][column];

    const double determinant =
        matrix[0][0] * (matrix[1][1] * matrix[2][2] - matrix[1][2] * matrix[2][1]) -
        matrix[0][1] * (matrix[1][0] * matrix[2][2] - matrix[1][2] * matrix[2][0]) +
        matrix[0][2] * (matrix[1][0] * matrix[2][1] - matrix[1][1] * matrix[2][0]);
    if (!std::isfinite(determinant) || std::abs(determinant) < 1e-12)
        return std::nullopt;

    double inverse[3][3];
    inverse[0][0] = (matrix[1][1] * matrix[2][2] - matrix[1][2] * matrix[2][1]) / determinant;
    inverse[0][1] = (matrix[0][2] * matrix[2][1] - matrix[0][1] * matrix[2][2]) / determinant;
    inverse[0][2] = (matrix[0][1] * matrix[1][2] - matrix[0][2] * matrix[1][1]) / determinant;
    inverse[1][0] = (matrix[1][2] * matrix[2][0] - matrix[1][0] * matrix[2][2]) / determinant;
    inverse[1][1] = (matrix[0][0] * matrix[2][2] - matrix[0][2] * matrix[2][0]) / determinant;
    inverse[1][2] = (matrix[0][2] * matrix[1][0] - matrix[0][0] * matrix[1][2]) / determinant;
    inverse[2][0] = (matrix[1][0] * matrix[2][1] - matrix[1][1] * matrix[2][0]) / determinant;
    inverse[2][1] = (matrix[0][1] * matrix[2][0] - matrix[0][0] * matrix[2][1]) / determinant;
    inverse[2][2] = (matrix[0][0] * matrix[1][1] - matrix[0][1] * matrix[1][0]) / determinant;

    // cam_mul holds the as-shot white balance multipliers (what the camera
    // actually metered/dialed for this capture), while pre_mul is a fixed
    // per-model daylight (~6500K) calibration constant that never varies
    // from shot to shot. Using pre_mul here made every photo report
    // roughly the same wrong "source" temperature regardless of the real
    // shooting conditions; pre_mul is kept only as a defensive fallback
    // when cam_mul is unavailable.
    double neutralRgb[3] = {0.0, 0.0, 0.0};
    bool haveNeutral = true;
    for (int channel = 0; channel < 3; ++channel) {
        const double gain = color.cam_mul[channel];
        if (!std::isfinite(gain) || gain <= 0.0) {
            haveNeutral = false;
            break;
        }
        neutralRgb[channel] = 1.0 / gain;
    }
    if (!haveNeutral) {
        haveNeutral = true;
        for (int channel = 0; channel < 3; ++channel) {
            const double gain = color.pre_mul[channel];
            if (!std::isfinite(gain) || gain <= 0.0) {
                haveNeutral = false;
                break;
            }
            neutralRgb[channel] = 1.0 / gain;
        }
    }
    if (!haveNeutral)
        return std::nullopt;

    double xyz[3] = {0.0, 0.0, 0.0};
    for (int component = 0; component < 3; ++component)
        for (int channel = 0; channel < 3; ++channel)
            xyz[component] += inverse[component][channel] * neutralRgb[channel];

    const double sum = xyz[0] + xyz[1] + xyz[2];
    if (!std::isfinite(sum) || sum <= 0.0)
        return std::nullopt;

    const double x = xyz[0] / sum;
    const double y = xyz[1] / sum;
    const double denominator = 0.1858 - y;
    if (std::abs(denominator) < 1e-8)
        return std::nullopt;
    const double n = (x - 0.3320) / denominator;
    const double kelvin = 449.0 * n * n * n + 3525.0 * n * n +
                          6823.3 * n + 5520.33;
    if (!std::isfinite(kelvin) || kelvin < 2000.0 || kelvin > 50000.0)
        return std::nullopt;
    return kelvin;
}

// Adobe's Camera Neutral where it is installed, as every photo edited so far has had; IPR's own
// neutral style on a machine without it.
void preferCameraNeutral(CameraProfileEngine::Selection &profiles, const QString &make, const QString &model,
                         const QStringList &directories)
{
    const QStringList available = CameraProfileEngine::availableDcpProfiles(make, model, directories);
    for (const QString &neutral : {QStringLiteral(" Camera Neutral"), QStringLiteral(" IPR Neutral")})
        for (const QString &path : available)
            if (QFileInfo(path).completeBaseName().endsWith(neutral, Qt::CaseInsensitive)) {
                profiles.dcpPath = path;
                return;
            }
}

// A camera signal IPR wrote: already demosaicked, corrected and calibrated.
ColorPipeline::WorkingImage decodeCameraDng(const QString &fileName, const Options &options,
                                            ImageMetadata *metadata, QString *error)
{
    CameraDng::Content content;
    if (!CameraDng::read(fileName, content, error))
        return {};
    CameraProfileEngine::Selection profiles = CameraProfileEngine::findProfiles(
        content.cameraMake, content.cameraModel, content.lensMake, content.lensModel, options.profileDirectories,
        options.cancellationRequested);
    if (options.cancellationRequested && options.cancellationRequested()) {
        if (error) *error = QCoreApplication::translate("RawDecoder", "Ouverture annulée.");
        return {};
    }
    if (options.preferCameraNeutral)
        preferCameraNeutral(profiles, content.cameraMake, content.cameraModel, options.profileDirectories);
    const QString defaultProfile = profiles.dcpPath;
    if (!options.dcpProfileOverride.isEmpty() &&
        CameraProfileEngine::dcpMatchesCamera(options.dcpProfileOverride, content.cameraMake, content.cameraModel))
        profiles.dcpPath = options.dcpProfileOverride;
    if (profiles.dcpPath.isEmpty()) {
        if (error)
            *error = QCoreApplication::translate("RawDecoder", "Aucun profil de couleur pour %1 : ce fichier a besoin de celui de son boîtier.")
                         .arg(content.cameraModel);
        return {};
    }
    CameraSignal::Source signal;
    signal.rgb = std::move(content.cameraRgb);
    signal.cameraMake = content.cameraMake;
    signal.cameraModel = content.cameraModel;
    signal.whiteBalanceKelvin = content.whiteBalanceKelvin;
    signal.whiteBalanceApplied = true;
    signal.cameraNeutral = content.cameraNeutral;
    if (CameraProfileEngine::isIprProfile(profiles.dcpPath)) {
        // The exposure of another profile's calibration: IPR's styles hold their own.
        content.renderOptions.cameraBaselineExposureEv = 0.0;
        content.renderOptions.profileExposureCompensationEv = 0.0;
        content.renderOptions.preserveToneCurveHue = true;
    }
    ColorPipeline::WorkingImage image = CameraSignal::render(std::move(signal), profiles.dcpPath, content.renderOptions, error);
    if (image.isNull())
        return {};
    image.sourceProfile = QCoreApplication::translate("RawDecoder", "DCP %1 → Rec.2020 linéaire").arg(QFileInfo(profiles.dcpPath).completeBaseName());
    image.referenceWhiteBalanceKelvin = content.whiteBalanceKelvin;
    const CameraProfileEngine::DcpRenderOptions &render = content.renderOptions;
    if (metadata) {
        metadata->decoderId = QStringLiteral("ipr-camera-dng");
        metadata->decoderVersion = QStringLiteral("1");
        metadata->cameraRaw = true;
        metadata->cameraMake = content.cameraMake;
        metadata->cameraModel = content.cameraModel;
        metadata->lensMake = content.lensMake;
        metadata->lensModel = content.lensModel;
        metadata->iso = content.iso;
        metadata->exposureSeconds = content.exposureSeconds;
        metadata->focalLengthMm = content.focalLengthMm;
        metadata->captureDate = content.captureDate;
        metadata->dcpProfile = QFileInfo(profiles.dcpPath).completeBaseName();
        metadata->rawNormalizationApplied = render.cameraBaselineExposureEv != 0.0 || render.profileExposureCompensationEv != 0.0;
        metadata->normalizationWhiteLevel = content.calibratedWhite;
        metadata->normalizationBaselineExposureEv = render.cameraBaselineExposureEv;
        metadata->profileExposureCompensationEv = render.profileExposureCompensationEv;
        metadata->normalizationReason = content.provenance;
        if (options.listDcpProfiles)
            metadata->availableDcpProfiles = CameraProfileEngine::availableDcpProfiles(
                content.cameraMake, content.cameraModel, options.profileDirectories);
    }
    if (options.retainedDcpSource && image.dcpContext && options.normalizationManifest.isEmpty() &&
        !options.useNormalizationEnvironment && !(metadata && metadata->rawNormalizationApplied)) {
        options.retainedDcpSource->cameraRgb = image.dcpContext->cameraRgb.share();
        options.retainedDcpSource->workingContext = image.dcpContext;
        options.retainedDcpSource->whiteBalanceKelvin = content.whiteBalanceKelvin;
        options.retainedDcpSource->defaultProfile = defaultProfile;
        options.retainedDcpSource->automaticWhiteBalance = false;
        if (metadata)
            options.retainedDcpSource->metadata = *metadata;
    }
    return image;
}

// The long side of the sensor from what the file tells of its format. Canon's APS-C is smaller
// than the others'.
double sensorWidthOf(const LibRaw &raw, const ExifFocalPlane::Capture &focalPlane)
{
    const double equivalent = raw.imgdata.lens.FocalLengthIn35mmFormat;
    const double focal = raw.imgdata.other.focal_len;
    if (equivalent > 0.0 && focal > 0.0)
        return 36.0 * focal / equivalent;
    // The recorded width from the EXIF focal plane: LibRaw's sensor format can be wrong
    // (APS-C for the EOS R6 Mark III's 36 mm sensor), the format remains a fallback.
    const bool canon = QString::fromLocal8Bit(raw.imgdata.idata.make).startsWith(QStringLiteral("Canon"), Qt::CaseInsensitive);
    if (const double measured = ExifFocalPlane::widthMm(focalPlane); measured > 0.0)
        return ExifFocalPlane::standardWidthMm(measured, canon);
    switch (raw.imgdata.lens.makernotes.CameraFormat) {
    case LIBRAW_FORMAT_FF: return 36.0;
    case LIBRAW_FORMAT_APSH: return 28.7;
    case LIBRAW_FORMAT_APSC:
        return canon ? 22.3 : 23.6;
    case LIBRAW_FORMAT_FT: return 17.3;
    case LIBRAW_FORMAT_1INCH: return 13.2;
    default: return 0.0;
    }
}

ColorPipeline::WorkingImage decodeWithLibRaw(const QString &fileName,
                                             const Options &options,
                                             ImageMetadata *metadata,
                                             QString *error)
{
    RawDecodeTimer timer(fileName);
    CanonMakernotes::FileInfoCapture canonFileInfo;   // outlives `raw`, which calls back into it
    ExifFocalPlane::Capture focalPlane;               // idem
    RawProcessor raw;
    raw.set_progress_handler([](void *context, enum LibRaw_progress, int, int) {
        const auto *options = static_cast<const Options *>(context);
        return options->cancellationRequested && options->cancellationRequested() ? 1 : 0;
    }, const_cast<Options *>(&options));
#if LIBRAW_COMPILE_CHECK_VERSION_NOTLESS(0, 22)
    // The makernotes callback came with LibRaw 0.22; older ones (Ubuntu 24.04's 0.21) give
    // no Canon focus distance, and the lens profile keeps its farthest entry.
    raw.set_makernotes_handler(&CanonMakernotes::readFileInfo, &canonFileInfo);
#endif
    raw.set_exifparser_handler(&ExifFocalPlane::read, &focalPlane);
    int result = openRaw(raw, fileName);
    if (result != LIBRAW_SUCCESS) {
        if (error)
            *error = librawMessage((result));
        return {};
    }
    timer.mark("open_file");

    if (metadata) {
        metadata->decoderId = QStringLiteral("libraw");
        metadata->decoderVersion = QString::fromLatin1(LibRaw::version());
        metadata->cameraRaw = true;
        metadata->cameraMake = QString::fromLocal8Bit(raw.imgdata.idata.make).trimmed();
        metadata->cameraModel = QString::fromLocal8Bit(raw.imgdata.idata.model).trimmed();
        if (metadata->cameraMake.compare(QStringLiteral("Canon"), Qt::CaseInsensitive) == 0 &&
            raw.imgdata.makernotes.canon.Quality == 7)
            metadata->rawMode = QStringLiteral("c-raw");
        metadata->lensMake = QString::fromLocal8Bit(raw.imgdata.lens.LensMake).trimmed();
        metadata->lensModel = QString::fromLocal8Bit(raw.imgdata.lens.Lens).trimmed();
        metadata->iso = static_cast<int>(std::lround(raw.imgdata.other.iso_speed));
        metadata->focalLengthMm = raw.imgdata.other.focal_len;
        metadata->sensorWidthMm = sensorWidthOf(raw, focalPlane);
        metadata->exposureSeconds = raw.imgdata.other.shutter;
        metadata->aperture = raw.imgdata.other.aperture;
        if (raw.imgdata.other.timestamp > 0)
            metadata->captureDate = QDateTime::fromSecsSinceEpoch(
                static_cast<qint64>(raw.imgdata.other.timestamp));
    }

    const ImageMetadata sourceMetadata = metadata ? *metadata : ImageMetadata{
        QFileInfo(fileName).suffix().toLower(),
        QString::fromLocal8Bit(raw.imgdata.idata.make).trimmed(),
        QString::fromLocal8Bit(raw.imgdata.idata.model).trimmed(),
        QString::fromLocal8Bit(raw.imgdata.lens.LensMake).trimmed(),
        QString::fromLocal8Bit(raw.imgdata.lens.Lens).trimmed()
    };
    CameraProfileEngine::Selection profiles =
        CameraProfileEngine::findProfiles(
            sourceMetadata.cameraMake, sourceMetadata.cameraModel,
            sourceMetadata.lensMake, sourceMetadata.lensModel,
            options.profileDirectories, options.cancellationRequested);
    if (options.preferCameraNeutral)
        preferCameraNeutral(profiles, sourceMetadata.cameraMake, sourceMetadata.cameraModel, options.profileDirectories);
    const QString defaultProfile = profiles.dcpPath;
    if (!options.automaticLcpSelection)
        profiles.lcpPath.clear();
    else if (options.profileDirectories.isEmpty())   // the folders a test gives are its only source
        profiles.lcpPath = LensSource::profileFor(profiles.lcpPath, sourceMetadata.cameraMake, sourceMetadata.cameraModel,
                                                  sourceMetadata.lensMake, sourceMetadata.lensModel);
    if (!options.lcpProfileOverride.isEmpty()) {
        if (CameraProfileEngine::lcpMatchesLens(options.lcpProfileOverride,
                sourceMetadata.cameraMake, sourceMetadata.cameraModel,
                sourceMetadata.lensMake, sourceMetadata.lensModel)) {
            profiles.lcpPath = options.lcpProfileOverride;
        } else {
            profiles.lcpPath.clear();
            if (metadata)
                metadata->developmentWarning += QCoreApplication::translate("RawDecoder", " Le profil d’objectif enregistré manque ou n’est pas celui de cet objectif : les corrections optiques ne sont pas appliquées. Utilisez Rechercher le profil de l’objectif, dans Corrections optiques. ");
        }
    }
    const CameraProfileEngine::LcpRenderOptions opticalOptions{
        options.lensCorrectionEnabled, options.chromaticAberrationEnabled};
    CameraProfileEngine::LcpApplied opticalApplied;
    if (!options.dcpProfileOverride.isEmpty()) {
        if (CameraProfileEngine::dcpMatchesCamera(options.dcpProfileOverride,
                sourceMetadata.cameraMake, sourceMetadata.cameraModel)) {
            profiles.dcpPath = options.dcpProfileOverride;
        } else {
            // A session selection may belong to the previous camera. Never
            // apply it to a different camera, but keep automatic import usable.
            qWarning() << "Profil DCP incompatible : sélection automatique conservée.";
            if (metadata)
                metadata->developmentWarning = QCoreApplication::translate("RawDecoder", "Profil demandé introuvable ou incompatible ; profil automatique utilisé.");
        }
    }
    if (metadata && options.listDcpProfiles)
        metadata->availableDcpProfiles = CameraProfileEngine::availableDcpProfiles(
            sourceMetadata.cameraMake, sourceMetadata.cameraModel, options.profileDirectories);
    timer.mark("find_profiles");
    if (options.cancellationRequested && options.cancellationRequested()) {
        if (error) *error = QCoreApplication::translate("RawDecoder", "Ouverture annulée.");
        return {};
    }
    CameraProfileEngine::CaptureSettings capture;
    capture.focalLengthMm = raw.imgdata.other.focal_len;
    capture.sensorWidthMm = sensorWidthOf(raw, focalPlane);
    capture.aperture = raw.imgdata.other.aperture;
    if (raw.imgdata.idata.maker_index == LIBRAW_CAMERAMAKER_Canon)
        capture.focusDistanceM = CanonMakernotes::profileFocusDistanceM(
            CanonMakernotes::focusRangeFromFileInfo(canonFileInfo.values));
    if (metadata) {
        metadata->dcpProfile = profiles.dcpPath.isEmpty()
                                   ? QString()
                                   : QFileInfo(profiles.dcpPath).completeBaseName();
        metadata->lcpProfile = profiles.lcpPath.isEmpty()
                                   ? QString()
                                   : QFileInfo(profiles.lcpPath).completeBaseName();
        metadata->lcpPath = profiles.lcpPath;
        QFile lcpFile(profiles.lcpPath);
        if (lcpFile.open(QIODevice::ReadOnly))
            metadata->lcpSha256 = QString::fromLatin1(QCryptographicHash::hash(lcpFile.readAll(), QCryptographicHash::Sha256).toHex());
    }

    raw.imgdata.params.use_camera_wb = options.automaticWhiteBalance ? 0 : 1;
    raw.imgdata.params.use_auto_wb = options.automaticWhiteBalance ? 1 : 0;
    raw.imgdata.params.use_camera_matrix = profiles.dcpPath.isEmpty() ? 1 : 0;
    raw.imgdata.params.no_auto_bright = 1;
    raw.imgdata.params.output_bps = 16;
    raw.imgdata.params.output_color = profiles.dcpPath.isEmpty() ? 1 : 0;
    raw.imgdata.params.gamm[0] = 1.0;
    raw.imgdata.params.gamm[1] = 1.0;

    std::optional<double> sourceWhiteBalanceKelvin;
    CameraProfileEngine::DcpRenderOptions dcpOptions;
    ipr::Image decoded;   // F32, three channels, white 1, oriented: camera RGB with a DCP, linear sRGB without
    std::array<double, 4> appliedMultipliers{};   // white balance applied, per LibRaw colour
    if (metadata) {
        metadata->rawNormalizationApplied = false;
        metadata->normalizationWhiteLevel = 0;
        metadata->normalizationBaselineExposureEv = 0.0;
        metadata->profileExposureCompensationEv = 0.0;
        metadata->profileRenderingProvenance.clear();
        metadata->normalizationProvenance.clear();
    }
    if ((result = raw.unpack()) == LIBRAW_SUCCESS) {
        timer.mark("unpack");
        std::array<double, 4> opticalBlackNoise{};
        const bool estimatedOpticalBlackLevel = readBlackLevel(raw, fileName, &opticalBlackNoise);
        sourceWhiteBalanceKelvin = estimateWhiteBalanceKelvin(raw);
        if (metadata)
            metadata->opticalBlackLevelEstimated = estimatedOpticalBlackLevel;
        const QString manifest = options.normalizationManifest.isEmpty() && options.useNormalizationEnvironment
            ? qEnvironmentVariable("IPR_RAW_NORMALIZATION_MANIFEST")
            : options.normalizationManifest;
        RawNormalization::Context context;
        context.fileName = fileName;
        context.profilePath = profiles.dcpPath;
        context.cameraMake = QString::fromLocal8Bit(raw.imgdata.idata.make).trimmed();
        context.cameraModel = QString::fromLocal8Bit(raw.imgdata.idata.model).trimmed();
        context.decoderId = QStringLiteral("libraw");
        context.decoderVersion = QString::fromLatin1(LibRaw::version());
        context.iso = int(std::lround(raw.imgdata.other.iso_speed));
        context.cameraWhiteBalance = !options.automaticWhiteBalance;
        context.nativeBaselineUnknown =
            raw.imgdata.color.dng_levels.baseline_exposure == -999;
        for (int channel = 0; channel < 4; ++channel)
            context.black[channel] = raw.imgdata.color.cblack[channel];
        context.globalBlack = raw.imgdata.color.black;
        context.nativeWhiteLevel = raw.imgdata.color.maximum;
        if (context.cameraMake.compare(QStringLiteral("Canon"), Qt::CaseInsensitive) == 0 &&
            raw.imgdata.makernotes.canon.SpecularWhiteLevel > 0)
            context.specularWhiteLevel = unsigned(raw.imgdata.makernotes.canon.SpecularWhiteLevel);
        // Common and per-channel black are audited independently; spatial patterns
        // remain unsupported. Never replace the measured black by a DNG average.
        if (raw.imgdata.color.cblack[4])
            context.nativeBaselineUnknown = false;
        QString normalizationReason;
        const auto calibration = RawNormalization::resolve(manifest, context, &normalizationReason);
        if (metadata)
            metadata->normalizationReason = normalizationReason.isEmpty()
                ? UserMessage::logged(QCoreApplication::translate("RawDecoder", "Le développement de ce RAW est indisponible avec les réglages choisis. Les détails sont dans le journal."), "Aucune règle compatible avec ce boîtier, profil et mode capteur.")
                : normalizationReason;
        if (calibration) {
            raw.imgdata.color.maximum = raw.imgdata.rawdata.color.maximum = calibration->whiteLevel;
            raw.imgdata.params.adjust_maximum_thr = 0.0f;
            dcpOptions.cameraBaselineExposureEv = calibration->baselineExposureEv;
            dcpOptions.profileExposureCompensationEv = calibration->profileExposureCompensationEv;
            if (metadata) {
                metadata->rawNormalizationApplied = true;
                metadata->normalizationWhiteLevel = calibration->whiteLevel;
                metadata->normalizationBaselineExposureEv = calibration->baselineExposureEv;
                metadata->profileExposureCompensationEv = calibration->profileExposureCompensationEv;
                metadata->profileRenderingProvenance = calibration->profileRenderingProvenance;
                metadata->normalizationProvenance = calibration->provenance;
            }
            qInfo().noquote() << "IPR RAW normalization |" << QFileInfo(fileName).fileName()
                             << "| white=" << calibration->whiteLevel
                             << "| baseline_ev=" << calibration->baselineExposureEv
                             << "| profile_compensation_ev=" << calibration->profileExposureCompensationEv
                             << "| source=" << calibration->provenance;
        } else if (!normalizationReason.isEmpty()) {
            qWarning().noquote() << normalizationReason;
        }
        dcpOptions.preserveToneCurveHue = calibration || CameraProfileEngine::isIprProfile(profiles.dcpPath);
        timer.mark("black_wb_calibration");
        if (developedByIpr(raw, options)) {
            RawInput::Input input = LibRawInput::read(raw);
            input.readVariance = opticalBlackNoise;
            if (RawInput::valid(input)) {
                RawDevelopment::Options development;
                development.adjustWhiteThreshold = calibration ? 0.0 : double(raw.imgdata.params.adjust_maximum_thr);
                development.median = Demosaic::OpeningMedian;
                development.cancelled = options.cancellationRequested;
                if (options.cfaStageFactory) development.cfaStage = options.cfaStageFactory(input);
                if (options.signedDevelopment) development.policy = RawDevelopment::Policy::Signed;
                RawDevelopment::Result developed;
                try {
                    developed = RawDevelopment::develop(input, development);
                    if (!developed.cameraRgb.empty()) {
                        decoded = RawDevelopment::orient(std::move(developed.cameraRgb), input.orientation);
                        if (profiles.dcpPath.isEmpty())
                            cameraToSrgb(decoded, input.cameraToSrgb, !options.signedDevelopment);
                    }
                } catch (const std::exception &exception) {
                    decoded = {};
                    qWarning().noquote() << "IPR development |" << QString::fromLocal8Bit(exception.what());
                    developed.error = QCoreApplication::translate("RawDecoder", "Le développement du RAW a échoué. Le détail est dans le journal.");
                }
                if (decoded.empty()) {
                    if (error)
                        *error = options.cancellationRequested && options.cancellationRequested()
                                     ? librawMessage((LIBRAW_CANCELLED_BY_CALLBACK))
                                     : developed.error;
                    return {};
                }
                for (int c = 0; c < 4; ++c) appliedMultipliers[size_t(c)] = developed.gains[size_t(c)];
                timer.mark("ipr_development");
            }
        }
        if (decoded.empty()) {
            raw.useIprDemosaic(Demosaic::OpeningMedian, options.cancellationRequested);
            result = raw.dcraw_process();
        }
    }
    timer.mark("unpack_and_process");
    if (decoded.empty()) {
        std::unique_ptr<libraw_processed_image_t, void (*)(libraw_processed_image_t *)> processed(
            nullptr, &LibRaw::dcraw_clear_mem);
        if (result == LIBRAW_SUCCESS && raw.demosaicFailed())
            result = LIBRAW_CANCELLED_BY_CALLBACK;
        if (result != LIBRAW_SUCCESS) {
            if (error)
                *error = librawMessage((result));
            return {};
        }
        processed.reset(raw.dcraw_make_mem_image(&result));
        timer.mark("make_memory_image");
        if (!processed || result != LIBRAW_SUCCESS ||
            processed->type != LIBRAW_IMAGE_BITMAP || processed->bits != 16 ||
            processed->colors != 3) {
            if (error) {
                *error = result == LIBRAW_SUCCESS
                             ? QCoreApplication::translate("RawDecoder", "Le RAW n’a pas pu être converti en image exploitable. Les détails sont dans le journal.")
                             : librawMessage((result));
            }
            return {};
        }
        const ipr::Image counts = ipr::Image::wrapReadOnly(
            processed->data, {int(processed->width), int(processed->height)}, ipr::Depth::U16, 3,
            std::ptrdiff_t(processed->width) * 3 * std::ptrdiff_t(sizeof(std::uint16_t)));
        decoded = ipr::Image::create(counts.size(), ipr::Depth::F32, 3);
        ipr::convertInto(counts, decoded, 1.0 / 65535.0);
        // scale_colors updates pre_mul to the multipliers actually used, auto WB included.
        for (int c = 0; c < 4; ++c) appliedMultipliers[size_t(c)] = raw.imgdata.color.pre_mul[c];
    }

    ColorPipeline::WorkingImage image;
    if (profiles.dcpPath.isEmpty()) {
        if (profiles.lcpPath.isEmpty()) {
            image = ColorPipeline::fromLinearSrgb(decoded, error);
        } else {
            // Lateral CA refers to the decoder's red/blue planes. Apply it
            // before changing primaries, then enter the master exactly once.
            ipr::Image rgb = std::move(decoded);
            if (CameraProfileEngine::applyLcp(profiles.lcpPath, rgb, capture,
                                               error, opticalOptions, &opticalApplied)) {
                if (rgb.frozen()) rgb = rgb.clone();
                WorkingColor::transform(rgb, WorkingColor::fromSrgb());
                image.linearRgba = ipr::opaque(rgb);
            }
        }
    } else {
        ipr::Image cameraRgb = std::move(decoded);
        ipr::Image preLens;
        if (options.retainPreLensSignal && !profiles.lcpPath.isEmpty()) preLens = cameraRgb.clone();
        if (!profiles.lcpPath.isEmpty() &&
            !CameraProfileEngine::applyLcp(profiles.lcpPath, cameraRgb, capture,
                                            error, opticalOptions, &opticalApplied))
            cameraRgb = {};
        if (metadata) {
            metadata->lensGeometryApplied = opticalApplied.geometry;
            metadata->lensZoom = opticalApplied.zoom;
            metadata->lensVignettingApplied = opticalApplied.vignetting;
            metadata->chromaticAberrationApplied = opticalApplied.chromaticAberration;
        }
        if (!cameraRgb.empty()) {
            CameraSignal::Source signal;
            signal.rgb = std::move(cameraRgb);
            signal.cameraMake = sourceMetadata.cameraMake;
            signal.cameraModel = sourceMetadata.cameraModel;
            signal.whiteBalanceKelvin = sourceWhiteBalanceKelvin;
            signal.whiteBalanceApplied = true;
            // Ratios of the applied multipliers remove their common scaling factor.
            for (int c = 0; c < 3; ++c)
                if (appliedMultipliers[size_t(c)] > 0 && std::isfinite(appliedMultipliers[size_t(c)]))
                    signal.cameraNeutral[c] = appliedMultipliers[1] / appliedMultipliers[size_t(c)];
            image = CameraSignal::render(std::move(signal), profiles.dcpPath, dcpOptions, error);
            if (!image.isNull() && !preLens.empty() &&
                (opticalApplied.geometry || opticalApplied.vignetting || opticalApplied.chromaticAberration)) {
                auto context = std::make_shared<CameraProfileEngine::DcpWorkingContext>(
                    CameraProfileEngine::sharedCopy(*image.dcpContext));
                context->preLensCameraRgb = std::move(preLens);
                context->lcpPath = profiles.lcpPath;
                context->capture = capture;
                context->lensOptions = opticalOptions;
                image.dcpContext = std::move(context);
            }
        }
        // Calibration changes the LibRaw white level upstream: never reuse this
        // buffer for a profile-independent fast path when a manifest is active.
        constexpr size_t retainedBufferLimit = 384u * 1024u * 1024u;
        if (!image.isNull() && image.dcpContext->cameraRgb.blockBytes() <= retainedBufferLimit && options.retainedDcpSource &&
            options.normalizationManifest.isEmpty() && !options.useNormalizationEnvironment) {
            options.retainedDcpSource->cameraRgb = image.dcpContext->cameraRgb.share();
            options.retainedDcpSource->workingContext = image.dcpContext;
            options.retainedDcpSource->whiteBalanceKelvin = sourceWhiteBalanceKelvin;
            options.retainedDcpSource->defaultProfile = defaultProfile;
            options.retainedDcpSource->automaticWhiteBalance = options.automaticWhiteBalance;
            options.retainedDcpSource->lensCorrectionEnabled = options.lensCorrectionEnabled;
            options.retainedDcpSource->chromaticAberrationEnabled = options.chromaticAberrationEnabled;
            options.retainedDcpSource->preLensSignal = options.retainPreLensSignal;
            options.retainedDcpSource->signedDevelopment = options.signedDevelopment;
            if (metadata)
                options.retainedDcpSource->metadata = *metadata;
        }
    }
    if (metadata) {
        metadata->lensGeometryApplied = opticalApplied.geometry;
        metadata->lensZoom = opticalApplied.zoom;
        metadata->lensVignettingApplied = opticalApplied.vignetting;
        metadata->chromaticAberrationApplied = opticalApplied.chromaticAberration;
    }
    if (!image.isNull()) {
        image.sourceProfile = profiles.dcpPath.isEmpty()
                                  ? QCoreApplication::translate("RawDecoder", "Matrice couleur LibRaw → Rec.2020 linéaire")
                                  : QCoreApplication::translate("RawDecoder", "DCP %1 → Rec.2020 linéaire")
                                        .arg(QFileInfo(profiles.dcpPath).completeBaseName());
        image.referenceWhiteBalanceKelvin = sourceWhiteBalanceKelvin;
    }
    timer.mark("color_and_lens_profiles");
    return image;
}

ColorPipeline::WorkingImage decodeCr2(const QString &fileName,
                                      const Options &options,
                                      ImageMetadata *metadata, QString *error)
{
    return decodeWithLibRaw(fileName, options, metadata, error);
}

ColorPipeline::WorkingImage decodeCr3(const QString &fileName,
                                      const Options &options,
                                      ImageMetadata *metadata, QString *error)
{
    return decodeWithLibRaw(fileName, options, metadata, error);
}

QImage decodeEmbeddedThumbnailWithLibRaw(const QString &fileName,
                                         const QSize &maximumSize,
                                         QString *error)
{
    // Heap: a LibRaw instance is too large for 1 MiB worker-thread stacks.
    const auto owned = std::make_unique<LibRaw>();
    LibRaw &raw = *owned;
    int result = openRaw(raw, fileName);
    if (result != LIBRAW_SUCCESS) {
        if (error)
            *error = librawMessage((result));
        return {};
    }

    // Decode the smallest embedded preview that is large enough, not the
    // full-size JPEG: 12.6 ms instead of 204 ms on the 19-CR3 corpus
    // (apercus-integres-v001). Never below 1024 px: Canon's 160x120 THMB
    // can be letterboxed. Half the requested size suffices for an interim view.
    const int requested = maximumSize.isValid() ? std::max(maximumSize.width(), maximumSize.height()) : 0;
    const int required = requested ? std::max(1024, requested / 2) : std::numeric_limits<int>::max();
    const auto &thumbs = raw.imgdata.thumbs_list;
    int chosen = -1, chosenArea = 0;
    for (int i = 0; i < thumbs.thumbcount && i < LIBRAW_THUMBNAIL_MAXCOUNT; ++i) {
        const auto &item = thumbs.thumblist[i];
        const int area = int(item.twidth) * int(item.theight);
        if (std::max<int>(item.twidth, item.theight) >= required && (chosen < 0 || area < chosenArea)) {
            chosen = i;
            chosenArea = area;
        }
    }
    result = chosen >= 0 ? raw.unpack_thumb_ex(chosen) : raw.unpack_thumb();
    if (result != LIBRAW_SUCCESS) {
        if (error)
            *error = librawMessage((result));
        return {};
    }

    std::unique_ptr<libraw_processed_image_t, void (*)(libraw_processed_image_t *)> processed(
        raw.dcraw_make_mem_thumb(&result), &LibRaw::dcraw_clear_mem);
    if (!processed || result != LIBRAW_SUCCESS) {
        if (error) {
            *error = result == LIBRAW_SUCCESS
                         ? QCoreApplication::translate("RawDecoder", "Aucune vignette embarquée n'est disponible.")
                         : librawMessage((result));
        }
        return {};
    }

    QImage thumbnail;
    if (processed->type == LIBRAW_IMAGE_JPEG) {
        const QByteArray jpegData(
            reinterpret_cast<const char *>(processed->data),
            static_cast<int>(processed->data_size));
        QBuffer buffer;
        buffer.setData(jpegData);
        buffer.open(QIODevice::ReadOnly);
        QImageReader reader(&buffer);
        reader.setAutoTransform(true);
        // A CR2 holds only its full-size JPEG: libjpeg decodes it at reduced scale for a smaller
        // request instead of decoding every pixel and scaling them down (#91).
        const QSize stored = reader.size();
        if (maximumSize.isValid() && stored.isValid() &&
            (stored.width() > maximumSize.width() || stored.height() > maximumSize.height())) {
            const bool turned = reader.transformation().testFlag(QImageIOHandler::TransformationRotate90);
            reader.setScaledSize(stored.scaled(turned ? maximumSize.transposed() : maximumSize, Qt::KeepAspectRatio));
        }
        thumbnail = reader.read();
    } else if (processed->type == LIBRAW_IMAGE_BITMAP && processed->bits == 8) {
        QImage::Format format = QImage::Format_Invalid;
        if (processed->colors == 3)
            format = QImage::Format_RGB888;
        else if (processed->colors == 4)
            format = QImage::Format_RGBA8888;
        if (format != QImage::Format_Invalid) {
            const int bytesPerLine = static_cast<int>(processed->width) *
                                     static_cast<int>(processed->colors);
            thumbnail = QImage(processed->data, static_cast<int>(processed->width),
                               static_cast<int>(processed->height), bytesPerLine,
                               format).copy();
        }
    }
    processed.reset();

    if (thumbnail.isNull()) {
        if (error)
            *error = QCoreApplication::translate("RawDecoder", "LibRaw a fourni une vignette non prise en charge.");
        return {};
    }
    if (maximumSize.isValid())
        thumbnail = thumbnail.scaled(maximumSize, Qt::KeepAspectRatio,
                                     Qt::SmoothTransformation);
    return thumbnail;
}

// Half-size development in sRGB: enough for a thumbnail, without the demosaicing.
QImage developThumbnailWithLibRaw(const QString &fileName, const QSize &maximumSize, QString *error)
{
    const auto owned = std::make_unique<LibRaw>();   // heap: too large for worker stacks
    LibRaw &raw = *owned;
    raw.imgdata.params.half_size = 1;
    raw.imgdata.params.use_camera_wb = 1;
    raw.imgdata.params.output_color = 1;
    raw.imgdata.params.output_bps = 8;
    raw.imgdata.params.no_auto_bright = 1;   // a night stays a night in the ribbon
    int result = openRaw(raw, fileName);
    if (result == LIBRAW_SUCCESS) result = raw.unpack();
    if (result == LIBRAW_SUCCESS) result = raw.dcraw_process();
    if (result != LIBRAW_SUCCESS) {
        if (error) *error = librawMessage((result));
        return {};
    }
    std::unique_ptr<libraw_processed_image_t, void (*)(libraw_processed_image_t *)> processed(
        raw.dcraw_make_mem_image(&result), &LibRaw::dcraw_clear_mem);
    if (!processed || result != LIBRAW_SUCCESS || processed->type != LIBRAW_IMAGE_BITMAP ||
        processed->bits != 8 || processed->colors != 3) {
        if (error) *error = QCoreApplication::translate("RawDecoder", "LibRaw n'a pas fourni d'image exploitable pour la vignette.");
        return {};
    }
    // copy(): the image must outlive LibRaw's buffer, and scaled() may share its source.
    const QImage image = QImage(processed->data, int(processed->width), int(processed->height),
                                int(processed->width) * 3, QImage::Format_RGB888).copy();
    return maximumSize.isValid() ? image.scaled(maximumSize, Qt::KeepAspectRatio, Qt::SmoothTransformation) : image;
}
#endif

void registerBuiltInHandlers()
{
#ifdef IPR_WITH_LIBRAW
    QString error;
    const FormatOptions format{decodeEmbeddedThumbnailWithLibRaw,
        QStringLiteral("libraw"), QString::fromLatin1(LibRaw::version()), [](const QString &path) {
            const auto raw = std::make_unique<LibRaw>();   // heap: too large for worker stacks
            if (openRaw(*raw, path) != LIBRAW_SUCCESS) return QSize{};
            return QSize(raw->imgdata.sizes.raw_width, raw->imgdata.sizes.raw_height);
        }, [](const QString &path) -> std::optional<double> {
            const auto raw = std::make_unique<LibRaw>();
            if (openRaw(*raw, path) != LIBRAW_SUCCESS) return std::nullopt;
            return estimateWhiteBalanceKelvin(*raw);
        }, developThumbnailWithLibRaw};
    // IPR develops the Canon mosaics itself, signed (P6); the DNG of other cameras stays standard.
    FormatOptions canon = format;
    canon.signedDevelopment = true;
    if (!addFormatHandler({QStringLiteral("cr2")}, decodeCr2, &error, canon) ||
        !addFormatHandler({QStringLiteral("cr3")}, decodeCr3, &error, canon) ||
        !addFormatHandler({QStringLiteral("dng")},
                          [](const QString &file, const Options &options, ImageMetadata *metadata, QString *message) {
                              return CameraDng::isCameraDng(file) ? decodeCameraDng(file, options, metadata, message)
                                                                  : decodeWithLibRaw(file, options, metadata, message);
                          }, &error, format))
        qFatal("Failed to register built-in LibRaw handlers: %s",
               qPrintable(error));
#endif
}

void ensureBuiltInHandlers()
{
    static const bool initialized = [] {
        registerBuiltInHandlers();
        return true;
    }();
    Q_UNUSED(initialized)
}

}

ColorPipeline::WorkingImage applyProfile(const DcpSource &source, const QString &profile,
                                        ImageMetadata *metadata, QString *error)
{
    // Calibrated camera buffers are bound to the selected profile/white level.
    // Profile changes must resolve calibration/render parameters again by decoding.
    if (source.metadata.rawNormalizationApplied) {
        if (error) *error = UserMessage::logged(QCoreApplication::translate("RawDecoder", "Le développement de ce RAW est indisponible avec les réglages choisis. Les détails sont dans le journal."), "Un changement de profil calibré nécessite un nouveau décodage.");
        return {};
    }
    const QString path = profile.isEmpty() ? source.defaultProfile : profile;
    if (source.cameraRgb.empty() || !CameraProfileEngine::dcpMatchesCamera(
            path, source.metadata.cameraMake, source.metadata.cameraModel)) {
        if (error) *error = QCoreApplication::translate("RawDecoder", "Choisissez un profil couleur compatible avec ce boîtier.");
        return {};
    }
    CameraSignal::Source signal;
    signal.rgb = source.cameraRgb.share(); // Already immutable, shared with the active source.
    signal.cameraMake = source.metadata.cameraMake;
    signal.cameraModel = source.metadata.cameraModel;
    signal.whiteBalanceKelvin = source.whiteBalanceKelvin;
    signal.whiteBalanceApplied = true;
    if (source.workingContext) signal.cameraNeutral = source.workingContext->cameraNeutral;
    auto image = CameraSignal::render(std::move(signal), path,
        source.workingContext ? source.workingContext->options : CameraProfileEngine::DcpRenderOptions{}, error);
    if (image.isNull()) return {};
    // A source without applied-WB context cannot promise pre-DCP WB editing.
    if (!source.workingContext) image.dcpContext.reset();
    else if (!source.workingContext->preLensCameraRgb.empty()) {
        auto context = std::make_shared<CameraProfileEngine::DcpWorkingContext>(
            CameraProfileEngine::sharedCopy(*image.dcpContext));
        context->preLensCameraRgb = source.workingContext->preLensCameraRgb.share();
        context->lcpPath = source.workingContext->lcpPath;
        context->capture = source.workingContext->capture;
        context->lensOptions = source.workingContext->lensOptions;
        image.dcpContext = std::move(context);
    }
    if (metadata) {
        *metadata = source.metadata;
        metadata->dcpProfile = QFileInfo(path).completeBaseName();
        metadata->developmentWarning.clear();
    }
    return image;
}

bool registerFormatHandler(const QStringList &extensions,
                           DecodeFunction decodeFunction, QString *error,
                           const FormatOptions &format)
{
    ensureBuiltInHandlers();
    return addFormatHandler(extensions, std::move(decodeFunction), error, format);
}

QStringList supportedExtensions()
{
    ensureBuiltInHandlers();
    Registry &store = registry();
    QMutexLocker locker(&store.mutex);
    QStringList extensions;
    for (const FormatHandler &handler : store.handlers)
        extensions.append(handler.extensions);
    extensions.removeDuplicates();
    extensions.sort();
    return extensions;
}

QString backendVersion()
{
#ifdef IPR_WITH_LIBRAW
    return QString::fromLatin1(LibRaw::version());
#else
    return QStringLiteral("no-libraw");
#endif
}

QSize sourceDimensions(const QString &fileName)
{
    ensureBuiltInHandlers();
    std::function<QSize(const QString &)> dimensions;
    {
        auto &store = registry();
        QMutexLocker lock(&store.mutex);
        for (const auto &handler : store.handlers) {
            if (handler.extensions.contains(QFileInfo(fileName).suffix().toLower())) {
                dimensions = handler.options.dimensions; break;
            }
        }
    }
    return dimensions ? dimensions(fileName) : QSize{};
}

std::optional<double> asShotWhiteBalanceKelvin(const QString &fileName)
{
    ensureBuiltInHandlers();
    std::function<std::optional<double>(const QString &)> read;
    {
        auto &store = registry();
        QMutexLocker lock(&store.mutex);
        for (const auto &handler : store.handlers) {
            if (handler.extensions.contains(QFileInfo(fileName).suffix().toLower())) {
                read = handler.options.asShotWhiteBalanceKelvin; break;
            }
        }
    }
    return read ? read(fileName) : std::nullopt;
}

ColorPipeline::WorkingImage decode(const QString &fileName,
                                   const Options &options,
                                   ImageMetadata *metadata, QString *error)
{
    ensureBuiltInHandlers();
    const QString extension = QFileInfo(fileName).suffix().toLower();
    if (metadata)
        *metadata = ImageMetadata{extension};

    DecodeFunction decoder;
    FormatOptions format;
    {
        Registry &store = registry();
        QMutexLocker locker(&store.mutex);
        for (const FormatHandler &handler : store.handlers) {
            if (handler.extensions.contains(extension)) {
                decoder = handler.decode;
                format = handler.options;
                break;
            }
        }
    }

    if (!decoder) {
        if (error)
            *error = QCoreApplication::translate("RawDecoder", "Cette installation d’IPR ne peut pas ouvrir les fichiers .%1.")
                         .arg(extension);
        return {};
    }
    // A handler that reads several kinds of file may name the one it used.
    if (metadata) {
        metadata->decoderId = format.decoderId;
        metadata->decoderVersion = format.decoderVersion;
    }
    auto result = decoder(fileName, options, metadata, error);
    if (metadata) {
        metadata->cameraRaw = true;
    }
    if (!result.isNull() && (result.colorSpace != ColorPipeline::workingColorSpace() ||
        result.linearRgba.depth() != ipr::Depth::F32 || result.linearRgba.channels() != 4 ||
        !ipr::allFinite(result.linearRgba))) {
        if (error) *error = QCoreApplication::translate("RawDecoder", "IPR n’a pas pu développer ce RAW. Les détails du décodage sont dans le journal.");
        return {};
    }
    if (!result.isNull() && metadata && options.retainedDcpSource &&
        !options.retainedDcpSource->cameraRgb.empty())
        options.retainedDcpSource->metadata = *metadata;
    return result;
}

namespace {
// Runs one of a format's thumbnail functions, outside the registry lock.
QImage runThumbnail(ThumbnailFunction FormatOptions::*function, const QString &fileName,
                    const QSize &maximumSize, QString *error)
{
    ensureBuiltInHandlers();
    if (error) error->clear();
    const QString extension = QFileInfo(fileName).suffix().toLower();
    ThumbnailFunction thumbnail;
    {
        Registry &store = registry();
        QMutexLocker locker(&store.mutex);
        for (const FormatHandler &handler : store.handlers) {
            if (handler.extensions.contains(extension)) {
                thumbnail = handler.options.*function;
                break;
            }
        }
    }
    if (!thumbnail) {
        if (error) *error = QCoreApplication::translate("RawDecoder", "Aucun lecteur de vignette enregistré pour .%1.").arg(extension);
        return {};
    }
    // Execute outside the registry lock: a callback may query supported formats.
    auto result = thumbnail(fileName, maximumSize, error);
    if (!result.isNull() && maximumSize.isValid() &&
        (result.width() > maximumSize.width() || result.height() > maximumSize.height()))
        result = result.scaled(maximumSize, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    return result;
}
}

QImage decodeEmbeddedThumbnail(const QString &fileName,
                               const QSize &maximumSize, QString *error)
{
    return runThumbnail(&FormatOptions::thumbnail, fileName, maximumSize, error);
}

QImage developThumbnail(const QString &fileName, const QSize &maximumSize, QString *error)
{
    return runThumbnail(&FormatOptions::developedThumbnail, fileName, maximumSize, error);
}

std::optional<std::array<qint64, 2>> exifRational(double value)
{
    if (!(std::isfinite(value) && value > 0.0 && value < 4.0e9))
        return std::nullopt;
    if (value < 1.0) {
        const double inverse = 1.0 / value;
        const double whole = std::round(inverse);
        if (whole <= 4.0e9 && std::abs(inverse - whole) <= 0.01 * whole)
            return std::array<qint64, 2>{1, qint64(whole)};
    }
    const qint64 tenths = std::llround(value * 10.0);
    if (tenths <= 0)
        return std::nullopt;
    const qint64 common = std::gcd(tenths, qint64(10));
    return std::array<qint64, 2>{tenths / common, 10 / common};
}

bool developsSigned(const QString &fileName)
{
    ensureBuiltInHandlers();
    auto &store = registry();
    QMutexLocker lock(&store.mutex);
    for (const auto &handler : store.handlers)
        if (handler.extensions.contains(QFileInfo(fileName).suffix().toLower()))
            return handler.options.signedDevelopment;
    return false;
}

std::optional<SensorReading> readSensor(const QString &fileName, QString *error)
{
    const auto owned = std::make_unique<LibRaw>();   // heap: too large for worker stacks
    LibRaw &raw = *owned;
    int result = openRaw(raw, fileName);
    if (result == LIBRAW_SUCCESS) result = raw.unpack();
    if (result != LIBRAW_SUCCESS) {
        if (error) *error = librawMessage((result));
        return std::nullopt;
    }
    std::array<double, 4> opticalBlackNoise{};
    readBlackLevel(raw, fileName, &opticalBlackNoise);
    SensorReading reading;
    reading.input = LibRawInput::read(raw);
    if (reading.input.mosaic.empty()) {
        if (error) *error = QCoreApplication::translate("RawDecoder", "Ce RAW n'a pas de mosaïque Bayer.");
        return std::nullopt;
    }
    reading.input.readVariance = opticalBlackNoise;
    reading.format = QFileInfo(fileName).suffix().toUpper();
    const auto &other = raw.imgdata.other;
    reading.shutter = exifRational(double(other.shutter));
    reading.aperture = exifRational(double(other.aperture));
    if (other.timestamp > 0)
        reading.sequence = qint64(other.timestamp);
    for (int bits = 10; bits <= 16; ++bits)
        if (reading.input.white < double(1 << bits)) {
            reading.bits = bits;
            break;
        }
    return reading;
}

}
