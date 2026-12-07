// What a RAW decoder gives IPR, one line of JSON per file, to compare two versions of LibRaw on the same
// photos (tests/compare_decoders.py).
//   decoderParityProbe LIST.txt [--develop [CALIBRATION.json]]
// Always the sensor: the mosaic's digest, the levels, the white balances, the matrix, the orientation. With
// --develop, the developed camera signal before the profile, the previews and the metadata too; with a
// calibration, the one it applies is named.
#include "RawDecoder.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QFile>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTextStream>

#include <cstdio>
#include <memory>

namespace {

QString digest(const ipr::Image &image)
{
    if (image.empty()) return {};
    QCryptographicHash hash(QCryptographicHash::Sha256);
    for (int y = 0; y < image.height(); ++y)
        hash.addData(QByteArrayView(reinterpret_cast<const char *>(image.row<std::uint8_t>(y)), qsizetype(image.width()) * qsizetype(image.pixelBytes())));
    return QString::fromLatin1(hash.result().toHex());
}

QString digest(const QImage &image)
{
    if (image.isNull()) return {};
    const QImage whole = image.convertToFormat(QImage::Format_RGB888);
    QCryptographicHash hash(QCryptographicHash::Sha256);
    for (int y = 0; y < whole.height(); ++y)
        hash.addData(QByteArrayView(reinterpret_cast<const char *>(whole.constScanLine(y)), qsizetype(whole.width()) * 3));
    return QString::fromLatin1(hash.result().toHex());
}

template<typename Numbers>
QJsonArray array(const Numbers &numbers)
{
    QJsonArray result;
    for (const auto &number : numbers) result.append(double(number));
    return result;
}

QJsonObject sensor(const QString &path)
{
    QString error;
    const auto reading = RawDecoder::readSensor(path, &error);
    if (!reading) return {{"error", error}};
    const RawInput::Input &in = reading->input;
    QJsonArray matrix;
    for (int r = 0; r < 3; ++r)
        for (int c = 0; c < 3; ++c) matrix.append(in.cameraToSrgb(r, c));
    return {{"mosaic", digest(in.mosaic)}, {"width", in.mosaic.width()}, {"height", in.mosaic.height()}, {"origin", QJsonArray{in.origin.x, in.origin.y}},
            {"pattern", QJsonArray{in.pattern[0][0], in.pattern[0][1], in.pattern[1][0], in.pattern[1][1]}}, {"black", array(in.black)}, {"white", in.white},
            {"spatial_black", in.spatialBlack}, {"read_variance", array(in.readVariance)}, {"as_shot", array(in.asShotMultipliers)},
            {"daylight", array(in.daylightMultipliers)}, {"matrix", matrix}, {"orientation", in.orientation}, {"make", in.make}, {"model", in.model},
            {"iso", in.iso}, {"raw_mode", in.rawMode}, {"bits", reading->bits}, {"sequence", reading->sequence ? double(*reading->sequence) : 0.0}};
}

QJsonObject development(const QString &path, const QString &calibration)
{
    RawDecoder::Options options;
    options.automaticWhiteBalance = false;
    options.useNormalizationEnvironment = false;
    options.normalizationManifest = calibration;
    options.preferCameraNeutral = true;
    options.signedDevelopment = true;
    options.retainedDcpSource = std::make_shared<RawDecoder::DcpSource>();
    ImageMetadata m;
    QString error;
    const auto image = RawDecoder::decode(path, options, &m, &error);
    QJsonObject result{{"camera_signal", digest(options.retainedDcpSource->cameraRgb)}, {"rendered", digest(image.linearRgba)}, {"lens_make", m.lensMake},
                       {"lens_model", m.lensModel}, {"dcp", m.dcpProfile}, {"lcp", m.lcpProfile}, {"date", m.captureDate.toString(Qt::ISODate)}, {"iso", m.iso},
                       {"focal", m.focalLengthMm}, {"sensor_width", m.sensorWidthMm}, {"exposure", m.exposureSeconds}, {"aperture", m.aperture},
                       {"black_estimated", m.opticalBlackLevelEstimated}, {"warning", m.developmentWarning},
                       {"calibrated_white", int(m.normalizationWhiteLevel)}, {"calibrated_ev", m.normalizationBaselineExposureEv}};
    if (!error.isEmpty()) result.insert(QStringLiteral("error"), error);
    return result;
}

} // namespace

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    const bool develop = app.arguments().value(2) == QStringLiteral("--develop");
    const QString calibration = app.arguments().value(3);
    QFile list(app.arguments().value(1));
    if (!list.open(QIODevice::ReadOnly | QIODevice::Text)) return 2;
    QTextStream lines(&list);
    while (!lines.atEnd()) {
        const QString path = lines.readLine().trimmed();
        if (path.isEmpty()) continue;
        QJsonObject result{{"file", path}, {"decoder", RawDecoder::backendVersion()}, {"sensor", sensor(path)}};
        if (develop) {
            result.insert(QStringLiteral("develop"), development(path, calibration));
            result.insert(QStringLiteral("preview"), digest(RawDecoder::decodeEmbeddedThumbnail(path, {2400, 2400})));
            const QSize size = RawDecoder::sourceDimensions(path);
            result.insert(QStringLiteral("dimensions"), QJsonArray{size.width(), size.height()});
            result.insert(QStringLiteral("kelvin"), RawDecoder::asShotWhiteBalanceKelvin(path).value_or(0.0));
        }
        std::printf("%s\n", QJsonDocument(result).toJson(QJsonDocument::Compact).constData());
        std::fflush(stdout);
    }
    return 0;
}
