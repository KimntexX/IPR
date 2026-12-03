#ifndef IPR_TESTS_NOISE_SYNTHETIC_SESSION_H
#define IPR_TESTS_NOISE_SYNTHETIC_SESSION_H

#include "NoiseAssistant.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QTemporaryDir>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <random>

// A synthetic qualification session for the tests: RAW files whose mosaics follow a known law
// Var(s) = a s + b, written as placeholder files and read through an injected reader.
namespace NoiseSyntheticSession {

constexpr double ShotSlope = 0.5;      // DN
constexpr double ReadVariance = 4.0;   // DN²
constexpr double Black = 512.0;
constexpr double White = 16383.0;
constexpr int Width = 1280, Height = 640;   // 640 × 320 cells: 40 tiles of 64 × 64 per site

struct Shot
{
    int iso = 100;
    qint64 sequence = 0;
    double signal = 0.0;     // DN above black
    qint64 shutter = 200;    // 1/shutter s
    double gradient = 0.0;   // share of the signal gained from the left edge to the right one
};

inline RawDecoder::SensorReading reading(const Shot &shot, quint32 seed)
{
    RawDecoder::SensorReading r;
    RawInput::Input &input = r.input;
    input.mosaic = ipr::Image::create(ipr::Size(Width, Height), ipr::Depth::U16, 1);
    std::mt19937 random(seed);
    std::normal_distribution<double> normal;
    for (int y = 0; y < Height; ++y) {
        auto *row = input.mosaic.mutableRow<std::uint16_t>(y);
        for (int x = 0; x < Width; ++x) {
            const double signal = shot.signal * (1.0 + shot.gradient * (double(x) / (Width - 1) - 0.5));
            const double noise = std::sqrt(ShotSlope * signal + ReadVariance) * normal(random);
            row[x] = std::uint16_t(std::clamp(std::lround(Black + signal + noise), 0L, 65535L));
        }
    }
    input.pattern = {{{RawInput::Red, RawInput::Green}, {RawInput::Green2, RawInput::Blue}}};
    input.black.fill(Black);
    input.white = White;
    input.make = QStringLiteral("Canon");
    input.model = QStringLiteral("EOS Test");
    input.iso = shot.iso;
    r.format = QStringLiteral("CR2");
    r.shutter = std::array<qint64, 2>{1, shot.shutter};
    r.aperture = std::array<qint64, 2>{8, 1};
    r.sequence = shot.sequence;
    r.bits = 14;
    return r;
}

// One ISO as the protocol asks: 8 darks at 1/200 s, then 8 flat levels of two shots. `top`
// replaces the signal of the brightest level.
inline void addIso(QHash<QString, Shot> &shots, int iso, qint64 &sequence, double top = 9000.0, bool flats = true)
{
    for (int i = 0; i < 8; ++i)
        shots.insert(QStringLiteral("D%1_%2.CR2").arg(iso).arg(i), Shot{iso, sequence++, 0.0, 200});
    if (!flats)
        return;
    const double levels[] = {300.0, 800.0, 1500.0, 2500.0, 3800.0, 5200.0, 7000.0, top};
    for (int level = 0; level < 8; ++level)
        for (int shot = 0; shot < 2; ++shot)
            shots.insert(QStringLiteral("F%1_%2_%3.CR2").arg(iso).arg(level).arg(shot),
                         Shot{iso, sequence++, levels[level], qint64(2000 >> level)});
}

struct Folder
{
    QTemporaryDir directory;
    QHash<QString, Shot> shots;

    bool write()
    {
        for (auto it = shots.cbegin(); it != shots.cend(); ++it) {
            QFile file(QDir(directory.path()).filePath(it.key()));
            if (!file.open(QIODevice::WriteOnly) || file.write(it.key().toUtf8()) <= 0)
                return false;
        }
        return directory.isValid();
    }

    std::optional<RawDecoder::SensorReading> read(const QString &path) const
    {
        const QString name = QFileInfo(path).fileName();
        if (!shots.contains(name))
            return std::nullopt;
        return reading(shots.value(name), quint32(qHash(name)));
    }

    NoiseAssistant::Session session() const
    {
        NoiseAssistant::Session session;
        session.folder = directory.path();
        bool first = true;
        session.plan = NoiseSession::planFolder(directory.path(), [&](const QString &path) -> std::optional<NoiseSession::Capture> {
            const auto r = read(path);
            if (!r)
                return std::nullopt;
            if (first) {
                session.camera = NoiseAssistant::camera(*r);
                session.raw = NoiseAssistant::raw(*r);
                first = false;
            }
            return NoiseAssistant::capture(*r);
        });
        return session;
    }
};

} // namespace NoiseSyntheticSession

#endif // IPR_TESTS_NOISE_SYNTHETIC_SESSION_H
