#include "BayerDrizzle.h"

#include <QCoreApplication>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include <cmath>
#include <cstdint>
#include <iostream>
#include <memory>

namespace {

bool check(bool condition, const QString &message)
{
    if (condition)
        return true;
    std::cerr << "FAILED: " << message.toStdString() << '\n';
    return false;
}

ipr::Image doubles(const QJsonArray &rows)
{
    const int height = int(rows.size()), width = int(rows.at(0).toArray().size());
    ipr::Image image = ipr::Image::create({width, height}, ipr::Depth::F64, 1);
    for (int y = 0; y < height; ++y)
        for (int x = 0; x < width; ++x)
            image.mutableRow<double>(y)[x] = rows.at(y).toArray().at(x).toDouble();
    return image;
}

ipr::Image mask(const QJsonArray &rows)
{
    const int height = int(rows.size()), width = int(rows.at(0).toArray().size());
    ipr::Image image = ipr::Image::create({width, height}, ipr::Depth::U8, 1);
    for (int y = 0; y < height; ++y)
        for (int x = 0; x < width; ++x)
            image.mutableRow<std::uint8_t>(y)[x] = rows.at(y).toArray().at(x).toBool() ? 1 : 0;
    return image;
}

std::array<std::array<double, 3>, 3> homography(const QJsonArray &rows)
{
    std::array<std::array<double, 3>, 3> h{};
    for (int r = 0; r < 3; ++r)
        for (int c = 0; c < 3; ++c)
            h[size_t(r)][size_t(c)] = rows.at(r).toArray().at(c).toDouble();
    return h;
}

BayerDrizzle::Pattern pattern(const QString &name)
{
    if (name == QStringLiteral("BGGR")) return BayerDrizzle::Pattern::BGGR;
    if (name == QStringLiteral("GRBG")) return BayerDrizzle::Pattern::GRBG;
    if (name == QStringLiteral("GBRG")) return BayerDrizzle::Pattern::GBRG;
    return BayerDrizzle::Pattern::RGGB;
}

} // namespace

// The parity cases of tests/fixtures/bayer-drizzle-parity-v1.json, given as the argument.
int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    if (!check(argc > 1, QStringLiteral("parity fixture path"))) return 1;
    QFile file(QString::fromLocal8Bit(argv[1]));
    if (!check(file.open(QIODevice::ReadOnly), QStringLiteral("parity fixture readable"))) return 1;
    const QJsonObject fixture = QJsonDocument::fromJson(file.readAll()).object();
    const QJsonArray identity = fixture.value("identity").toArray();
    const QJsonArray cases = fixture.value("cases").toArray();
    if (!check(!cases.isEmpty(), QStringLiteral("parity cases present"))) return 1;
    constexpr double tolerance = 1e-12;

    for (const QJsonValue &value : cases) {
        const QJsonObject item = value.toObject();
        const QString name = item.value("name").toString();
        const QJsonArray frameData = item.value("frames").toArray();
        std::vector<ipr::Image> mosaics, masks;
        mosaics.reserve(size_t(frameData.size()));
        masks.reserve(size_t(frameData.size()));
        std::vector<BayerDrizzle::Frame> frames;
        for (int index = 0; index < frameData.size(); ++index) {
            mosaics.push_back(doubles(frameData.at(index).toArray()));
            const QJsonValue maskData = item.value("valid_masks").toArray().at(index);
            masks.push_back(maskData.isArray() ? mask(maskData.toArray()) : ipr::Image());
        }
        for (int index = 0; index < frameData.size(); ++index) {
            BayerDrizzle::Frame frame;
            frame.mosaic = &mosaics[size_t(index)];
            frame.transform = homography(item.contains("transforms") ? item.value("transforms").toArray().at(index).toArray()
                                                                     : identity);
            if (item.contains("frame_weights"))
                frame.weight = item.value("frame_weights").toArray().at(index).toDouble();
            frame.valid = masks[size_t(index)].empty() ? nullptr : &masks[size_t(index)];
            frames.push_back(frame);
        }
        const QJsonArray reference = item.value("reference_hw").toArray();
        const int scale = item.value("scale").toInt();
        QString reason;
        const auto result = BayerDrizzle::accumulate(frames, pattern(item.value("pattern").toString(QStringLiteral("RGGB"))),
                                                     {reference.at(1).toInt(), reference.at(0).toInt()}, scale,
                                                     item.value("pixfrac").toDouble(), &reason);
        if (!check(result.has_value(), name + QStringLiteral(": accumulated ") + reason)) return 1;
        const int width = scale * reference.at(1).toInt(), height = scale * reference.at(0).toInt();
        if (!check(result->rgb.width() == width && result->rgb.height() == height, name + QStringLiteral(": size"))) return 1;
        // Every listed cell has its signal and weight; every other one received nothing.
        std::vector<double> expectedSignal(size_t(width * height * 3), 0.0), expectedWeight(size_t(width * height * 3), 0.0);
        for (const QJsonValue &entry : item.value("expected").toArray()) {
            const QJsonArray e = entry.toArray();
            const size_t index = size_t((e.at(0).toInt() * width + e.at(1).toInt()) * 3 + e.at(2).toInt());
            expectedSignal[index] = e.at(3).toDouble();
            expectedWeight[index] = e.at(4).toDouble();
        }
        for (int y = 0; y < height; ++y)
            for (int x = 0; x < width; ++x)
                for (int c = 0; c < 3; ++c) {
                    const size_t index = size_t((y * width + x) * 3 + c);
                    const double signal = result->rgb.row<double>(y)[x * 3 + c];
                    const double weight = result->weights.row<double>(y)[x * 3 + c];
                    if (!check(std::abs(signal - expectedSignal[index]) <= tolerance &&
                                   std::abs(weight - expectedWeight[index]) <= tolerance,
                               name + QStringLiteral(": cell %1,%2 channel %3 gives %4 / %5")
                                          .arg(y).arg(x).arg(c).arg(signal).arg(weight)))
                        return 1;
                }
    }

    // Refusals: a scale other than 1 or 2, a pixfrac outside (0, 1], a non-finite transform.
    ipr::Image one = ipr::Image::create({1, 1}, ipr::Depth::F64, 1);
    one.mutableRow<double>(0)[0] = 1.0;
    BayerDrizzle::Frame frame;
    frame.mosaic = &one;
    QString reason;
    const bool refusesScale = !BayerDrizzle::accumulate({frame}, BayerDrizzle::Pattern::RGGB, {1, 1}, 3, 1.0, &reason);
    const bool refusesDrop = !BayerDrizzle::accumulate({frame}, BayerDrizzle::Pattern::RGGB, {1, 1}, 1, 1.5, &reason);
    frame.transform[0][2] = NAN;
    const bool refusesTransform = !BayerDrizzle::accumulate({frame}, BayerDrizzle::Pattern::RGGB, {1, 1}, 1, 1.0, &reason);
    if (!check(refusesScale && refusesDrop && refusesTransform, QStringLiteral("invalid inputs are refused"))) return 1;
    std::cout << "bayer drizzle tests passed (" << cases.size() << " parity cases)\n";
    return 0;
}
