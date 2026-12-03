#include "NoisePairMeasure.h"

#include <QCoreApplication>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include <cmath>
#include <cstdint>
#include <iostream>

namespace {

bool check(bool condition, const QString &message)
{
    if (condition)
        return true;
    std::cerr << "FAILED: " << message.toStdString() << '\n';
    return false;
}

std::vector<double> numbers(const QJsonValue &value)
{
    std::vector<double> result;
    for (const QJsonValue &item : value.toArray())
        result.push_back(item.toDouble());
    return result;
}

// The synthesis of the fixture (its "synthesis" member, as tests/test_paired_cfa.py applies it):
// per site, black + c + sx·x + sy·y + ax·Px + ay·Py + axy·Px·Py on the CFA cells, then rectangles;
// storage tails at the maximum of the encoding.
ipr::Image mosaic(const QJsonArray &shape, const QJsonObject &spec, const QJsonArray &frameDefaults,
                  const std::vector<double> &black, const std::vector<int> &wave)
{
    const int height = shape.at(0).toInt(), width = shape.at(1).toInt();
    const bool signedEncoding = spec.value("dtype").toString() == QStringLiteral("int16");
    ipr::Image image = ipr::Image::create({width, height}, signedEncoding ? ipr::Depth::S16 : ipr::Depth::U16, 1);
    if (signedEncoding)
        return image;   // refused before any value is read
    for (int y = 0; y < height; ++y) {
        auto *row = image.mutableRow<std::uint16_t>(y);
        for (int x = 0; x < width; ++x) row[x] = 65535;
    }
    const QJsonArray frame = spec.contains("coefficients") ? spec.value("coefficients").toArray() : frameDefaults;
    const QJsonObject overrides = spec.value("sites").toObject();
    const QJsonArray rectangles = spec.value("rectangles").toArray();
    const int period = int(wave.size());
    static constexpr int offsets[4][2] = {{0, 0}, {0, 1}, {1, 0}, {1, 1}};
    for (int site = 0; site < 4; ++site) {
        const QJsonArray c = overrides.contains(QString::number(site)) ? overrides.value(QString::number(site)).toArray() : frame;
        const int rows = height / 2, columns = width / 2;
        std::vector<long long> values(size_t(rows) * size_t(columns));
        for (int y = 0; y < rows; ++y)
            for (int x = 0; x < columns; ++x) {
                const long long px = wave[size_t(x % period)], py = wave[size_t(y % period)];
                values[size_t(y) * size_t(columns) + size_t(x)] =
                    std::llround(black[size_t(site)]) + c.at(0).toInteger() + c.at(1).toInteger() * x +
                    c.at(2).toInteger() * y + c.at(3).toInteger() * px + c.at(4).toInteger() * py +
                    c.at(5).toInteger() * px * py;
            }
        for (const QJsonValue &value : rectangles) {
            const QJsonObject rectangle = value.toObject();
            if (rectangle.value("site").toInt() != site) continue;
            const QJsonArray xywh = rectangle.value("xywh").toArray();
            const int left = xywh.at(0).toInt(), top = xywh.at(1).toInt();
            for (int y = top; y < top + xywh.at(3).toInt(); ++y)
                for (int x = left; x < left + xywh.at(2).toInt(); ++x) {
                    long long &v = values[size_t(y) * size_t(columns) + size_t(x)];
                    if (rectangle.contains("set_dn")) v = rectangle.value("set_dn").toInteger();
                    else if (rectangle.contains("add_px_dn")) v += rectangle.value("add_px_dn").toInteger() * wave[size_t(x % period)];
                    else v += rectangle.value("add_dn").toInteger();
                }
        }
        for (int y = 0; y < rows; ++y) {
            auto *row = image.mutableRow<std::uint16_t>(2 * y + offsets[site][0]);
            for (int x = 0; x < columns; ++x)
                row[2 * x + offsets[site][1]] = std::uint16_t(values[size_t(y) * size_t(columns) + size_t(x)]);
        }
    }
    return image;
}

bool near(const std::optional<double> &actual, const QJsonValue &expected, double tolerance)
{
    if (expected.isNull()) return !actual.has_value();
    return actual && std::abs(*actual - expected.toDouble()) <= tolerance;
}

QString textOrNull(const QJsonValue &value)
{
    return value.isNull() ? QString() : value.toString();
}

} // namespace

// The parity cases of tests/fixtures/noise-paired-cfa-parity-v1.json, given as the argument.
int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    if (!check(argc > 1, QStringLiteral("parity fixture path"))) return 1;
    QFile file(QString::fromLocal8Bit(argv[1]));
    if (!check(file.open(QIODevice::ReadOnly), QStringLiteral("parity fixture readable"))) return 1;
    const QJsonObject fixture = QJsonDocument::fromJson(file.readAll()).object();
    const double tolerance = fixture.value("float_tolerance").toDouble(1e-10);
    const QJsonObject defaults = fixture.value("defaults").toObject();
    std::vector<int> wave;
    for (const QJsonValue &v : fixture.value("synthesis").toObject().value("wave_period").toArray()) wave.push_back(v.toInt());
    const QJsonArray cases = fixture.value("cases").toArray();
    if (!check(!cases.isEmpty() && !wave.empty(), QStringLiteral("parity cases present"))) return 1;

    for (const QJsonValue &value : cases) {
        const QJsonObject item = value.toObject();
        const QString name = item.value("name").toString();
        const QJsonObject in = item.value("input").toObject();
        const QJsonObject expected = item.value("expected").toObject();
        const QJsonObject defaultLevels = defaults.value("levels").toObject();
        const QJsonArray shapes = in.contains("shapes_hw") ? in.value("shapes_hw").toArray()
                                                           : QJsonArray{defaults.value("shape_hw"), defaults.value("shape_hw")};
        const ipr::Image a = mosaic(shapes.at(0).toArray(), in.value("a").toObject(), defaults.value("a").toArray(),
                                    numbers(defaultLevels.value("black_a")), wave);
        const ipr::Image b = mosaic(shapes.at(1).toArray(), in.value("b").toObject(), defaults.value("b").toArray(),
                                    numbers(defaultLevels.value("black_b")), wave);
        QJsonObject levels = defaultLevels;
        for (const QString &key : in.value("levels").toObject().keys()) levels[key] = in.value("levels").toObject().value(key);
        const auto kind = in.value("kind").toString() == QStringLiteral("dark") ? NoisePairMeasure::Kind::Dark
                                                                                 : NoisePairMeasure::Kind::Flat;
        const auto result = NoisePairMeasure::measure(a, b, kind, numbers(levels.value("black_a")), numbers(levels.value("white_a")),
                                                      numbers(levels.value("black_b")), numbers(levels.value("white_b")));
        if (!check(result.reason == textOrNull(expected.value("reason")), name + QStringLiteral(": reason ") + result.reason))
            return 1;
        const QJsonValue window = expected.value("roi_cells_xywh");
        const bool windowMatches = window.isNull() ? !result.window
            : result.window && (*result.window)[0] == window[0].toInt() && (*result.window)[1] == window[1].toInt() &&
                  (*result.window)[2] == window[2].toInt() && (*result.window)[3] == window[3].toInt();
        if (!check(windowMatches, name + QStringLiteral(": window"))) return 1;
        const QJsonArray sites = expected.value("sites").toArray();
        if (!check(int(result.sites.size()) == sites.size(), name + QStringLiteral(": site count"))) return 1;
        for (int s = 0; s < sites.size(); ++s) {
            const QJsonObject e = sites.at(s).toObject();
            const auto &site = result.sites[size_t(s)];
            const QString where = name + QStringLiteral(" site %1: ").arg(s);
            if (!check(site.reason == textOrNull(e.value("reason")), where + QStringLiteral("reason ") + site.reason) ||
                !check(near(site.signal, e.value("signal_dn"), tolerance), where + QStringLiteral("signal")) ||
                !check(near(site.variance, e.value("variance_dn2"), tolerance), where + QStringLiteral("variance")))
                return 1;
            const QJsonArray warnings = site.unevenLight ? QJsonArray{QStringLiteral("quadrant_nonuniformity")} : QJsonArray();
            if (!check(e.value("warnings").toArray() == warnings, where + QStringLiteral("warnings"))) return 1;
            if (e.contains("candidate_tiles")) {
                const QJsonObject r = e.value("tile_rejections").toObject();
                if (!check(site.detail == textOrNull(e.value("detail")) &&
                               site.candidateTiles == e.value("candidate_tiles").toInt() &&
                               site.retainedTiles == e.value("retained_tiles").toInt() &&
                               site.rejections.saturation == r.value("saturation").toInt() &&
                               site.rejections.exposureDrift == r.value("exposure_drift").toInt() &&
                               site.rejections.nonpositiveSignal == r.value("nonpositive_signal").toInt() &&
                               site.rejections.zeroVariance == r.value("zero_variance").toInt() &&
                               site.rejections.texture == r.value("texture").toInt(),
                           where + QStringLiteral("tiles and detail ") + site.detail))
                    return 1;
            }
        }
    }
    std::cout << "noise pair measure tests passed (" << cases.size() << " parity cases)\n";
    return 0;
}
