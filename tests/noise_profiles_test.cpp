#include "NoiseProfiles.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>

#include <algorithm>
#include <iostream>

namespace {

bool check(bool condition, const char *message)
{
    if (condition)
        return true;
    std::cerr << "FAILED: " << message << '\n';
    return false;
}

NoiseQualification::Law law(double slope, double read)
{
    NoiseQualification::Law result;
    result.black = 2048;
    result.shotSlope = slope;
    result.readVariance = read;
    result.signalMin = 150;
    result.signalMax = 7800;
    result.fitRmsRelative = 0.02;
    result.reservedAbsRelativeMedian = 0.03;
    result.reservedDarkAbsRelative = 0.01;
    return result;
}

// A session of the 60D in the given mode, qualifying the given ISOs at slope × ISO / 100.
NoiseReport::Report session(const QString &mode, const std::vector<int> &isos)
{
    NoiseReport::Report report;
    report.measuredAtUtc = QStringLiteral("2026-12-02T20:00:00Z");
    report.camera = {QStringLiteral("Canon"), QStringLiteral("Canon EOS 60D"), {}};
    report.raw = {QStringLiteral("CR2"), mode, QStringLiteral("RGGB"), 14, 5184, 3456};
    for (int index = 0; index < 24; ++index)
        report.input.push_back({QStringLiteral("IMG_%1.CR2").arg(index), QString(64, QLatin1Char('a')), isos.front(),
                                index < 8 ? QStringLiteral("dark_fit") : QStringLiteral("flat_fit"), {}});
    for (const int iso : isos) {
        NoiseReport::QualifiedIso qualified;
        qualified.iso = iso;
        qualified.white = 13584;
        qualified.darkPairsFit = 3;
        qualified.darkPairsReserved = 1;
        qualified.flatLevelsFit = 6;
        qualified.flatLevelsReserved = 1;
        const double slope = 0.5 * iso / 100.0;
        qualified.positions = {law(slope, 99), law(slope, 99), law(slope, 99), law(slope, 99)};
        report.qualified.push_back(qualified);
    }
    report.status = NoiseReport::statusOf(report);
    return report;
}

} // namespace

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    QTemporaryDir directory;
    if (!check(directory.isValid(), "temporary directory")) return 1;
    const QString folder = QDir(directory.path()).filePath(QStringLiteral("noise-profiles"));
    QString reason;
    const auto shipped = NoiseLaw::loadCatalog(QStringLiteral(":/config/noise-laws.json"), &reason);
    if (!check(shipped.has_value(), "the shipped catalogue loads")) return 1;

    // Saving: a file of its own, never replacing one; nothing without a qualified ISO.
    const QString first = NoiseProfiles::save(folder, session(QStringLiteral("raw"), {1600, 12800}), &reason);
    const QString second = NoiseProfiles::save(folder, session(QStringLiteral("raw"), {1600, 12800}), &reason);
    NoiseReport::Report empty = session(QStringLiteral("raw"), {1600});
    empty.qualified.clear();
    if (!check(!first.isEmpty() && !second.isEmpty() && first != second &&
                   NoiseProfiles::save(folder, empty, &reason).isEmpty(),
               "each saved profile has its own file; a refused session is not kept")) return 1;
    if (!check(NoiseProfiles::remove(NoiseProfiles::list(folder).at(1), &reason) &&
                   NoiseProfiles::list(folder).size() == 1,
               "a profile can be removed")) return 1;

    // The local laws join the shipped ones: a local ISO replaces a shipped one, a new ISO extends.
    const auto merged = NoiseProfiles::withLocal(*shipped, NoiseProfiles::list(folder));
    const auto at1600 = NoiseLaw::resolve(merged, QStringLiteral("Canon"), QStringLiteral("EOS 60D"), 1600, &reason);
    const auto at12800 = NoiseLaw::resolve(merged, QStringLiteral("Canon"), QStringLiteral("EOS 60D"), 12800, &reason);
    const auto at400 = NoiseLaw::resolve(merged, QStringLiteral("Canon"), QStringLiteral("EOS 60D"), 400, &reason);
    const auto shipped400 = NoiseLaw::resolve(*shipped, QStringLiteral("Canon"), QStringLiteral("EOS 60D"), 400, &reason);
    if (!check(at1600 && at1600->positions[0].shotSlope == 8.0 && at1600->positions[0].readVariance == 99.0 &&
                   at12800 && at12800->positions[0].shotSlope == 64.0 && at400 && shipped400 &&
                   at400->positions[0].shotSlope == shipped400->positions[0].shotSlope &&
                   at1600->provenance.contains(QStringLiteral("local profile")),
               "a local ISO replaces the shipped one and a new ISO extends the range")) return 1;
    if (!check(!NoiseLaw::resolve(*shipped, QStringLiteral("Canon"), QStringLiteral("EOS 60D"), 12800, &reason),
               "the shipped catalogue is untouched")) return 1;

    // A law serves its RAW mode only.
    if (!check(!NoiseLaw::resolve(merged, QStringLiteral("Canon"), QStringLiteral("EOS 60D"), 1600, &reason,
                                  QStringLiteral("c-raw")),
               "a RAW law never serves a C-RAW photo")) return 1;
    const QString craw = NoiseProfiles::save(folder, session(QStringLiteral("c-raw"), {800}), &reason);
    const auto withCraw = NoiseProfiles::withLocal(*shipped, NoiseProfiles::list(folder));
    if (!check(!craw.isEmpty() &&
                   NoiseLaw::resolve(withCraw, QStringLiteral("Canon"), QStringLiteral("EOS 60D"), 800, &reason,
                                     QStringLiteral("c-raw")) &&
                   NoiseLaw::resolve(withCraw, QStringLiteral("Canon"), QStringLiteral("EOS 60D"), 800, &reason)
                           ->positions[0].shotSlope != 4.0,
               "a C-RAW profile serves C-RAW photos only")) return 1;

    // Disabled, a profile stays in its folder and no longer counts.
    auto entries = NoiseProfiles::list(folder);
    const auto raw = std::find_if(entries.begin(), entries.end(), [](const NoiseProfiles::Entry &e) {
        return e.report.raw.mode == QStringLiteral("raw");
    });
    if (!check(raw != entries.end() && NoiseProfiles::setEnabled(folder, *raw, false, &reason), "a profile can be disabled"))
        return 1;
    entries = NoiseProfiles::list(folder);
    const auto disabled = NoiseProfiles::withLocal(*shipped, entries);
    if (!check(entries.size() == 2 && std::count_if(entries.begin(), entries.end(),
                                                    [](const NoiseProfiles::Entry &e) { return !e.enabled; }) == 1 &&
                   !NoiseLaw::resolve(disabled, QStringLiteral("Canon"), QStringLiteral("EOS 60D"), 12800, &reason),
               "a disabled profile is listed but its laws are not used")) return 1;

    // Export and import: a copy out, a checked copy in; a damaged file is refused and named.
    const QString exported = QDir(directory.path()).filePath(QStringLiteral("shared.json"));
    if (!check(NoiseProfiles::exportTo(entries.front(), exported, &reason) &&
                   !NoiseProfiles::exportTo(entries.front(), exported, &reason),
               "a profile exports once, never over a file")) return 1;
    const QString imported = NoiseProfiles::import(QDir(directory.path()).filePath(QStringLiteral("other")), exported, &reason);
    QFile damaged(QDir(folder).filePath(QStringLiteral("damaged.json")));
    if (!check(damaged.open(QIODevice::WriteOnly) && damaged.write("{\"kind\": \"other\"}") > 0, "damaged file written")) return 1;
    damaged.close();
    QStringList problems;
    NoiseProfiles::list(folder, &problems);
    if (!check(!imported.isEmpty() && problems.size() == 1 && problems.front().startsWith(QStringLiteral("damaged.json")) &&
                   NoiseProfiles::import(folder, damaged.fileName(), &reason).isEmpty(),
               "a damaged profile is left aside, named, and never imported")) return 1;

    // What the consumers load: the shipped catalogue and the enabled profiles of a folder.
    const auto consumers = NoiseProfiles::catalog(&reason, QStringLiteral(":/config/noise-laws.json"), folder);
    if (!check(consumers && NoiseLaw::resolve(*consumers, QStringLiteral("Canon"), QStringLiteral("EOS 60D"), 800, &reason,
                                              QStringLiteral("c-raw")),
               "the consumers' catalogue holds the enabled profiles")) return 1;
    std::cout << "noise profiles tests passed\n";
    return 0;
}
