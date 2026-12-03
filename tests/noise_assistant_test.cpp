#include "NoiseAssistant.h"
#include "NoiseReport.h"
#include "noise_synthetic_session.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QTemporaryDir>

#include <cmath>
#include <cstdint>
#include <iostream>
#include <random>

// The assistant's chain on synthetic sessions (noise_synthetic_session.h): planned, measured and
// fitted through the injected reader.
namespace {

using namespace NoiseSyntheticSession;

bool check(bool condition, const QString &message)
{
    if (condition)
        return true;
    std::cerr << "FAILED: " << message.toStdString() << '\n';
    return false;
}

bool near(double value, double expected, double tolerance)
{
    return std::abs(value / expected - 1.0) <= tolerance;
}

bool lawsRecovered(const NoiseReport::QualifiedIso &iso, const QString &name)
{
    for (const auto &law : iso.positions)
        if (!check(near(law.shotSlope, ShotSlope, 0.08) && near(law.readVariance, ReadVariance, 0.15) &&
                       std::abs(law.black - Black) < 1e-9,
                   QStringLiteral("%1: law %2 %3 %4").arg(name).arg(law.shotSlope).arg(law.readVariance).arg(law.black)))
            return false;
    return true;
}

// The report round-trips through the schema's reader.
bool readsBack(const NoiseReport::Report &report, const QString &name)
{
    QString reason;
    const auto parsed = NoiseReport::parse(NoiseReport::write(report), &reason);
    return check(parsed.has_value(), name + QStringLiteral(": report reads back: ") + reason);
}

} // namespace

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);

    // EXIF rationals as a camera writes them.
    using R = std::array<qint64, 2>;
    if (!check(RawDecoder::exifRational(0.005) == R{1, 200} && RawDecoder::exifRational(1.0 / 3.0) == R{1, 3} &&
                   RawDecoder::exifRational(0.3) == R{3, 10} && RawDecoder::exifRational(5.6) == R{28, 5} &&
                   RawDecoder::exifRational(2.0) == R{2, 1} && !RawDecoder::exifRational(0.0) &&
                   !RawDecoder::exifRational(std::nan("")) && !RawDecoder::exifRational(-1.0),
               QStringLiteral("EXIF rationals")))
        return 1;

    // The blacks follow the visible pattern; the pattern is named as the report does.
    {
        RawInput::Input input;
        input.pattern = {{{RawInput::Blue, RawInput::Green2}, {RawInput::Green, RawInput::Red}}};
        input.black = {500.0, 510.0, 520.0, 530.0};
        if (!check(NoiseAssistant::blackByPosition(input) == std::vector<double>{520.0, 530.0, 510.0, 500.0} &&
                       NoiseAssistant::bayerOf(input) == QStringLiteral("BGGR"),
                   QStringLiteral("black by position and pattern name")))
            return 1;
        input.pattern = {{{RawInput::Red, RawInput::Red}, {RawInput::Green, RawInput::Blue}}};
        if (!check(NoiseAssistant::bayerOf(input).isEmpty(), QStringLiteral("a pattern without two greens is not Bayer")))
            return 1;
    }

    // A capture's session fields: role suggested by its mean signal, levels by position.
    {
        const auto dark = NoiseAssistant::capture(reading(Shot{100, 3, 0.0, 200}, 1));
        const auto flat = NoiseAssistant::capture(reading(Shot{100, 4, 1500.0, 250}, 2));
        if (!check(dark.iso == 100 && dark.sequence == 3 && dark.bayer == QStringLiteral("RGGB") && dark.mode == QStringLiteral("raw") &&
                       dark.dimensions == std::array<int, 2>{Height, Width} && dark.signal && std::abs((*dark.signal)[0]) < 1.0 &&
                       flat.signal && std::abs((*flat.signal)[3] - 1500.0) < 2.0 && flat.black == std::array<double, 4>{Black, Black, Black, Black},
                   QStringLiteral("capture fields")))
            return 1;
    }

    // One ISO, the brightest fitted level saturated: it is left out, six levels remain.
    {
        Folder folder;
        qint64 sequence = 0;
        addIso(folder.shots, 100, sequence, 15500.0);
        if (!check(folder.write(), QStringLiteral("folder written"))) return 1;
        const auto session = folder.session();
        int calls = 0, last = 0;
        NoiseAssistant::Hooks hooks;
        hooks.read = [&](const QString &path, QString *) { return folder.read(path); };
        hooks.progress = [&](int done, int total) { ++calls; last = done; Q_UNUSED(total); };
        std::vector<NoiseAssistant::PairIssue> issues;
        const auto report = NoiseAssistant::qualify(session, hooks, QStringLiteral("2026-12-02T20:00:00Z"), &issues);
        if (!check(issues.size() == 1 && issues[0].iso == 100 && issues[0].first == QStringLiteral("F100_7_0.CR2") &&
                       issues[0].second == QStringLiteral("F100_7_1.CR2") &&
                       issues[0].reason == QStringLiteral("texture_or_saturation") &&
                       issues[0].detail == QStringLiteral("insufficient_tiles"),
                   QStringLiteral("the saturated pair is named to take again")))
            return 1;
        if (!check(report.status == QStringLiteral("qualified") && report.qualified.size() == 1 && report.rejected.empty(),
                   QStringLiteral("one ISO qualified, status %1").arg(report.status)) ||
            !check(NoiseAssistant::pairCount(session.plan) == 12 && calls == 12 && last == 12, QStringLiteral("progress by pair")) ||
            !check(report.qualified[0].flatLevelsFit == 6 && report.qualified[0].flatLevelsReserved == 1 &&
                       report.qualified[0].darkPairsFit == 3 && report.qualified[0].darkPairsReserved == 1 &&
                       report.qualified[0].white == 16383,
                   QStringLiteral("coverage %1 levels").arg(report.qualified[0].flatLevelsFit)) ||
            !lawsRecovered(report.qualified[0], QStringLiteral("saturated level")) ||
            !check(report.camera.model == QStringLiteral("EOS Test") && report.raw.bayer == QStringLiteral("RGGB") &&
                       report.raw.visibleWidth == Width && report.raw.bits == 14 && report.input.size() == 24,
                   QStringLiteral("report identity")) ||
            !readsBack(report, QStringLiteral("qualified")) ||
            !check(!NoiseReport::contribution(report).isEmpty(), QStringLiteral("contribution of a qualified report")))
            return 1;
    }

    // Flats lit from one side: every level is measured and reported, the laws are found all the same.
    // A drifting pair stays refused, with the warning beside its reason.
    {
        Folder folder;
        qint64 sequence = 0;
        addIso(folder.shots, 100, sequence);
        for (auto &shot : folder.shots)
            if (shot.signal > 0.0) shot.gradient = 0.2;
        folder.shots[QStringLiteral("F100_7_1.CR2")].signal *= 1.03;
        if (!check(folder.write(), QStringLiteral("folder written"))) return 1;
        NoiseAssistant::Hooks hooks;
        hooks.read = [&](const QString &path, QString *) { return folder.read(path); };
        std::vector<NoiseAssistant::PairIssue> issues;
        const auto report = NoiseAssistant::qualify(folder.session(), hooks, QStringLiteral("2026-12-03T20:00:00Z"), &issues);
        int kept = 0, refused = 0;
        for (const auto &issue : issues) {
            if (issue.unevenLight && issue.reason.isEmpty() && issue.detail.isEmpty()) ++kept;
            if (issue.unevenLight && issue.reason == QStringLiteral("exposure_drift") && issue.detail == QStringLiteral("mean_drift") &&
                issue.first == QStringLiteral("F100_7_0.CR2"))
                ++refused;
        }
        if (!check(issues.size() == 8 && kept == 7 && refused == 1,
                   QStringLiteral("uneven light: %1 pairs kept, %2 refused of %3").arg(kept).arg(refused).arg(issues.size())) ||
            !check(report.status == QStringLiteral("qualified") && report.qualified.size() == 1,
                   QStringLiteral("uneven light: status %1").arg(report.status)) ||
            !lawsRecovered(report.qualified[0], QStringLiteral("uneven light")) || !readsBack(report, QStringLiteral("uneven light")))
            return 1;
    }

    // Two ISOs, the second with darks only: partial; then a file that cannot be read any more.
    {
        Folder folder;
        qint64 sequence = 0;
        addIso(folder.shots, 100, sequence);
        addIso(folder.shots, 1600, sequence, 9000.0, false);
        if (!check(folder.write(), QStringLiteral("folder written"))) return 1;
        const auto session = folder.session();
        NoiseAssistant::Hooks hooks;
        hooks.read = [&](const QString &path, QString *) { return folder.read(path); };
        const auto report = NoiseAssistant::qualify(session, hooks, QStringLiteral("2026-12-02T20:00:00Z"));
        if (!check(report.status == QStringLiteral("partial") && report.qualified.size() == 1 && report.rejected.size() == 1 &&
                       report.rejected[0].iso == 1600 && report.rejected[0].reasons.contains(QStringLiteral("level_count")),
                   QStringLiteral("partial session, status %1").arg(report.status)) ||
            !lawsRecovered(report.qualified[0], QStringLiteral("partial")) || !readsBack(report, QStringLiteral("partial")))
            return 1;

        hooks.read = [&](const QString &path, QString *reason) -> std::optional<RawDecoder::SensorReading> {
            if (QFileInfo(path).fileName() == QStringLiteral("D100_2.CR2")) {
                *reason = QStringLiteral("gone");
                return std::nullopt;
            }
            return folder.read(path);
        };
        std::vector<NoiseAssistant::PairIssue> lostIssues;
        const auto lost = NoiseAssistant::qualify(session, hooks, QStringLiteral("2026-12-02T20:00:00Z"), &lostIssues);
        if (!check(lostIssues.size() == 1 && lostIssues[0].first == QStringLiteral("D100_2.CR2") &&
                       lostIssues[0].reason == QStringLiteral("metadata_missing") && lostIssues[0].detail == QStringLiteral("gone"),
                   QStringLiteral("the unreadable pair is named")))
            return 1;
        if (!check(lost.status == QStringLiteral("rejected") && lost.rejected.size() == 2 &&
                       lost.rejected[0].reasons.contains(QStringLiteral("metadata_missing")) &&
                       lost.rejected[0].reasons.contains(QStringLiteral("dark_inconsistent")),
                   QStringLiteral("a lost file refuses its ISO: %1").arg(lost.status)) ||
            !readsBack(lost, QStringLiteral("lost file")))
            return 1;

        // Cancelled after three pairs: nothing qualified, every measured ISO marked cancelled.
        int read = 0;
        hooks.read = [&](const QString &path, QString *) { ++read; return folder.read(path); };
        hooks.cancelled = [&] { return read >= 6; };
        const auto cancelled = NoiseAssistant::qualify(session, hooks, QStringLiteral("2026-12-02T20:00:00Z"));
        if (!check(cancelled.status == QStringLiteral("cancelled") && cancelled.qualified.empty() && read == 6 &&
                       cancelled.rejected.size() == 2 && cancelled.rejected[0].reasons == QStringList{QStringLiteral("cancelled")} &&
                       cancelled.rejected[1].reasons.contains(QStringLiteral("level_count")),
                   QStringLiteral("cancelled run, %1 files read").arg(read)) ||
            !readsBack(cancelled, QStringLiteral("cancelled")))
            return 1;
    }

    // Optional: real RAW files given as arguments are read as the assistant reads them; a folder
    // is qualified as a session and its report printed.
    for (int i = 1; i < argc; ++i) {
        const QString path = QString::fromLocal8Bit(argv[i]);
        if (QFileInfo(path).isDir()) {
            NoiseAssistant::Session session;
            session.folder = path;
            bool first = true;
            session.plan = NoiseSession::planFolder(path, [&](const QString &file) -> std::optional<NoiseSession::Capture> {
                const auto r = RawDecoder::readSensor(file);
                if (!r) return std::nullopt;
                if (first) {
                    session.camera = NoiseAssistant::camera(*r);
                    session.raw = NoiseAssistant::raw(*r);
                    first = false;
                }
                return NoiseAssistant::capture(*r);
            });
            NoiseAssistant::Hooks hooks;
            hooks.read = [](const QString &file, QString *reason) { return RawDecoder::readSensor(file, reason); };
            std::vector<NoiseAssistant::PairIssue> issues;
            const auto report = NoiseAssistant::qualify(session, hooks, QDateTime::currentDateTimeUtc().toString(Qt::ISODate), &issues);
            std::cout << NoiseReport::write(report).toStdString() << '\n';
            for (const auto &issue : issues)
                std::cout << (issue.reason.isEmpty() ? "warning ISO " : "retake ISO ") << issue.iso << ": " << issue.first.toStdString() << " + " << issue.second.toStdString()
                          << " | " << issue.reason.toStdString() << ' ' << issue.detail.toStdString()
                          << (issue.unevenLight ? " quadrant_nonuniformity" : "") << '\n';
            continue;
        }
        QString reason;
        const auto r = RawDecoder::readSensor(path, &reason);
        if (!check(r.has_value(), path + QStringLiteral(": ") + reason)) return 1;
        const auto c = NoiseAssistant::capture(*r);
        if (!check(c.iso && c.shutter && c.aperture && c.sequence && c.black && c.white && c.signal &&
                       !c.bayer.isEmpty() && r->bits >= 12,
                   path + QStringLiteral(": session fields")))
            return 1;
        std::cout << QFileInfo(path).fileName().toStdString() << " | " << c.make.toStdString() << ' '
                  << c.model.toStdString() << " | " << c.format.toStdString() << ' ' << c.mode.toStdString() << ' '
                  << c.bayer.toStdString() << " | ISO " << *c.iso << " | " << (*c.shutter)[0] << '/' << (*c.shutter)[1]
                  << " s f " << (*c.aperture)[0] << '/' << (*c.aperture)[1] << " | t " << *c.sequence << " | "
                  << r->input.mosaic.width() << 'x' << r->input.mosaic.height() << " | black " << (*c.black)[0] << ' '
                  << (*c.black)[1] << ' ' << (*c.black)[2] << ' ' << (*c.black)[3] << " white " << (*c.white)[0]
                  << " bits " << r->bits << " | signal " << (*c.signal)[0] << ' ' << (*c.signal)[1] << ' '
                  << (*c.signal)[2] << ' ' << (*c.signal)[3] << '\n';
    }

    std::cout << "noise assistant tests passed\n";
    return 0;
}
