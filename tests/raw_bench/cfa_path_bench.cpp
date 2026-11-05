// The classical comparator of the neural study: a caller's buffer through production's RCD
// and production's intensity denoising, and nothing else: no profile, no tones, no display.
// The colour denoising is left out on purpose: production runs it after the tones.
#include "CameraDenoise.h"
#include "Demosaic.h"

#include <QCoreApplication>
#include <QCommandLineOption>
#include <QCommandLineParser>
#include <QCryptographicHash>
#include <QDateTime>
#include <QElapsedTimer>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <opencv2/core.hpp>

#include <algorithm>
#include <iostream>
#include <stdexcept>
#include <vector>

namespace {

constexpr const char *units = "linear_camera_white_1_white_balanced_signed";

void require(bool condition, const std::string &message)
{
    if (!condition) throw std::runtime_error(message);
}

Demosaic::Pattern parsePattern(const QString &text)
{
    require(text.size() == 4, "The pattern has four sites, such as RGGB");
    Demosaic::Pattern pattern{};
    for (int i = 0; i < 4; ++i) {
        const int colour = QStringLiteral("RGB").indexOf(text.at(i));
        require(colour >= 0, "The pattern reads R, G or B");
        pattern[i / 2][i % 2] = colour;
    }
    const int reds = text.count(QLatin1Char('R')), greens = text.count(QLatin1Char('G'));
    require(reds == 1 && greens == 2, "A Bayer pattern has one red, two greens and one blue");
    return pattern;
}

int positiveInteger(const QCommandLineParser &parser, const QString &name)
{
    bool valid = false;
    const int value = parser.value(name).toInt(&valid);
    require(valid && value > 0, "--" + name.toStdString() + " must be a positive integer");
    return value;
}

// Little-endian float32, interleaved, row by row.
cv::Mat readBuffer(const QString &path, int width, int height, int channels)
{
    require(QSysInfo::ByteOrder == QSysInfo::LittleEndian, "This bench needs a little-endian host");
    QFile file(path);
    require(file.open(QIODevice::ReadOnly), "Cannot read " + path.toStdString());
    cv::Mat image(height, width, CV_32FC(channels));
    const qint64 expected = qint64(image.total()) * qint64(image.elemSize());
    require(file.size() == expected, "The input does not hold width * height * channels float32 values");
    require(image.isContinuous() && file.read(reinterpret_cast<char *>(image.data), expected) == expected,
            "Incomplete read of the input");
    require(cv::checkRange(image, true), "The input holds a non-finite value");
    return image;
}

QByteArray bytesOf(const cv::Mat &image)
{
    require(image.isContinuous(), "Expected a continuous image");
    return QByteArray(reinterpret_cast<const char *>(image.data), qsizetype(image.total() * image.elemSize()));
}

QString sha256(const QByteArray &bytes)
{
    return QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex());
}

QJsonArray channelStatistics(const cv::Mat &image)
{
    std::vector<cv::Mat> channels;
    cv::split(image, channels);
    QJsonArray result;
    for (const cv::Mat &channel : channels) {
        cv::Mat flat = channel.reshape(1, 1).clone();
        float *first = flat.ptr<float>(), *last = first + flat.total(), *middle = first + flat.total() / 2;
        std::nth_element(first, middle, last);
        const auto [low, high] = std::minmax_element(first, last);
        result.append(QJsonObject{{"minimum", double(*low)}, {"median", double(*middle)}, {"maximum", double(*high)}});
    }
    return result;
}

// Runs a step several times: the first result stays, and the others must equal it bit for bit.
struct Timed
{
    cv::Mat result;
    QJsonObject report;
};

template <typename Step>
Timed timed(int repeat, const Step &step)
{
    Timed out;
    std::vector<qint64> elapsed;
    bool identical = true;
    QElapsedTimer timer;
    for (int i = 0; i < repeat; ++i) {
        timer.start();
        cv::Mat image = step();
        elapsed.push_back(timer.nsecsElapsed() / 1000);
        if (i == 0) out.result = image;
        else identical = identical && bytesOf(image) == bytesOf(out.result);
    }
    std::sort(elapsed.begin(), elapsed.end());
    out.report = QJsonObject{{"repeats", repeat}, {"repeats_identical", identical},
                             {"elapsed_us_minimum", double(elapsed.front())},
                             {"elapsed_us_median", double(elapsed[elapsed.size() / 2])},
                             {"elapsed_us_maximum", double(elapsed.back())}};
    return out;
}

QJsonObject writeOutput(const QString &path, const cv::Mat &image)
{
    const QByteArray bytes = bytesOf(image);
    QSaveFile file(path);
    require(file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size() && file.commit(),
            "Cannot write " + path.toStdString());
    return QJsonObject{{"path", path}, {"sha256", sha256(bytes)}, {"statistics", channelStatistics(image)}};
}

QJsonArray modelsOf(const std::vector<CameraDenoise::NoiseModelSummary> &models)
{
    QJsonArray result;
    for (const auto &model : models)
        result.append(QJsonObject{{"level", model.level}, {"candidates", model.candidates},
                                  {"flat_candidates", model.flatCandidates}, {"supported", model.supported},
                                  {"global_fallback_available", model.globalFallbackAvailable}});
    return result;
}

int run(const QCommandLineParser &parser)
{
    const QString kind = parser.value("kind"), prefix = parser.value("output");
    require(kind == "cfa" || kind == "rgb", "--kind is cfa or rgb");
    require(!parser.value("input").isEmpty() && !prefix.isEmpty(), "--input and --output are required");
    const int width = positiveInteger(parser, "width"), height = positiveInteger(parser, "height");
    const int repeat = positiveInteger(parser, "repeat");
    bool scaleValid = false;
    const double pixelScale = parser.value("pixel-scale").toDouble(&scaleValid);
    require(scaleValid && pixelScale > 0.0 && pixelScale <= 1.0, "--pixel-scale lies in (0, 1]");

    std::vector<int> strengths;
    for (const QString &text : parser.value("denoise").split(QLatin1Char(','), Qt::SkipEmptyParts)) {
        bool valid = false;
        const int strength = text.toInt(&valid);
        require(valid && strength >= 0 && strength <= 100, "--denoise holds strengths from 0 to 100");
        strengths.push_back(strength);
    }

    // Refused before any work: this bench never replaces a measurement.
    const QString manifestPath = prefix + QStringLiteral(".json");
    QStringList outputs{manifestPath};
    if (kind == "cfa") outputs << prefix + QStringLiteral(".rcd.f32");
    for (int strength : strengths) outputs << prefix + QStringLiteral(".denoise-%1.f32").arg(strength);
    for (const QString &path : outputs) require(!QFile::exists(path), path.toStdString() + " already exists");

    QJsonObject manifest{{"created_utc", QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs)},
                         {"engine_revision", IPR_BENCH_REVISION},
                         {"source_sha256", QJsonObject{{"Demosaic.cpp", IPR_DEMOSAIC_SHA256},
                                                       {"CameraDenoise.cpp", IPR_CAMERA_DENOISE_SHA256}}},
                         {"units", units}, {"layout", "little_endian_float32_interleaved_by_row"},
                         {"width", width}, {"height", height}, {"kind", kind},
                         {"demosaic_threads", Demosaic::workerThreads()},
                         {"denoise_threads", CameraDenoise::workerThreads()},
                         {"pixel_scale", pixelScale},
                         {"excluded", "colour denoising, lens corrections, profile, tones, display"}};

    const cv::Mat input = readBuffer(parser.value("input"), width, height, kind == "cfa" ? 1 : 3);
    manifest["input"] = QJsonObject{{"path", parser.value("input")}, {"sha256", sha256(bytesOf(input))},
                                    {"statistics", channelStatistics(input)}};

    cv::Mat camera = input;
    if (kind == "cfa") {
        const QString medianName = parser.value("median"), rangeName = parser.value("range");
        require(medianName == "flat" || medianName == "off", "--median is flat or off");
        require(rangeName == "signed" || rangeName == "nonnegative", "--range is signed or nonnegative");
        const Demosaic::Pattern pattern = parsePattern(parser.value("pattern"));
        const auto median = medianName == "flat" ? Demosaic::ChromaMedian::FlatOnly : Demosaic::ChromaMedian::Off;
        const auto range = rangeName == "signed" ? Demosaic::Range::Signed : Demosaic::Range::NonNegative;
        Timed rcd = timed(repeat, [&] {
            cv::Mat rgb;
            require(Demosaic::interpolate(input, pattern, median, range, rgb, nullptr, {}), "The demosaic failed");
            return rgb;
        });
        camera = rcd.result;
        QJsonObject report = writeOutput(prefix + QStringLiteral(".rcd.f32"), camera);
        report["timing"] = rcd.report;
        report["pattern"] = parser.value("pattern");
        report["median"] = medianName;
        report["range"] = rangeName;
        manifest["rcd"] = report;
    }

    QJsonArray denoised;
    for (int strength : strengths) {
        std::vector<CameraDenoise::NoiseModelSummary> models;
        Timed result = timed(repeat, [&] {
            models.clear();
            CameraDenoise::Context context;
            context.pixelScale = pixelScale;
            context.noiseModelObserver = [&](const CameraDenoise::NoiseModelSummary &model) { models.push_back(model); };
            cv::Mat image = camera;
            require(CameraDenoise::apply(image, strength, context), "The denoising failed");
            return image;
        });
        QJsonObject report = writeOutput(prefix + QStringLiteral(".denoise-%1.f32").arg(strength), result.result);
        report["strength"] = strength;
        report["timing"] = result.report;
        report["changed_input"] = bytesOf(result.result) != bytesOf(camera);
        report["noise_models"] = modelsOf(models);
        denoised.append(report);
    }
    manifest["denoise"] = denoised;

    QSaveFile file(manifestPath);
    const QByteArray json = QJsonDocument(manifest).toJson();
    require(file.open(QIODevice::WriteOnly) && file.write(json) == json.size() && file.commit(),
            "Cannot write " + manifestPath.toStdString());
    return 0;
}

} // namespace

int main(int argc, char *argv[])
{
    QCoreApplication application(argc, argv);
    QCommandLineParser parser;
    parser.addHelpOption();
    for (const char *name : {"input", "output", "width", "height"})
        parser.addOption(QCommandLineOption(name, name, "value"));
    parser.addOption(QCommandLineOption("kind", "cfa (mosaic, white 1, white-balanced) or rgb (camera RGB)", "kind", "cfa"));
    parser.addOption(QCommandLineOption("pattern", "Bayer sites by row, such as RGGB", "sites", "RGGB"));
    parser.addOption(QCommandLineOption("median", "flat (production) or off", "median", "flat"));
    parser.addOption(QCommandLineOption("range", "signed (production) or nonnegative", "range", "signed"));
    parser.addOption(QCommandLineOption("denoise", "Comma-separated intensity strengths, 0 to 100", "list"));
    parser.addOption(QCommandLineOption("pixel-scale", "Input over full-resolution extent", "scale", "1"));
    parser.addOption(QCommandLineOption("repeat", "Runs of each step", "count", "3"));
    parser.process(application);
    try {
        return run(parser);
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
