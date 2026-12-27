#include "NoiseAssistant.h"

#include "NoisePairMeasure.h"
#include "NoiseQualification.h"

#include <QDir>

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>

namespace NoiseAssistant {

std::vector<double> blackByPosition(const RawInput::Input &input)
{
    std::vector<double> black;
    for (const auto &row : input.pattern)
        for (const int colour : row)
            black.push_back(colour >= 0 && colour < 4 ? input.black[size_t(colour)]
                                                      : std::numeric_limits<double>::quiet_NaN());
    return black;
}

std::vector<double> whiteByPosition(const RawInput::Input &input)
{
    return std::vector<double>(4, input.white);
}

QString bayerOf(const RawInput::Input &input)
{
    QString name;
    for (const auto &row : input.pattern)
        for (const int colour : row) {
            switch (colour) {
            case RawInput::Red: name += QLatin1Char('R'); break;
            case RawInput::Green:
            case RawInput::Green2: name += QLatin1Char('G'); break;
            case RawInput::Blue: name += QLatin1Char('B'); break;
            default: return {};
            }
        }
    static const QStringList Bayers{QStringLiteral("RGGB"), QStringLiteral("BGGR"), QStringLiteral("GRBG"),
                                    QStringLiteral("GBRG")};
    return Bayers.contains(name) ? name : QString();
}

NoiseSession::Capture capture(const RawDecoder::SensorReading &reading)
{
    const RawInput::Input &input = reading.input;
    NoiseSession::Capture c;
    if (std::isfinite(input.iso) && input.iso >= 1.0 && input.iso <= 1.0e7 && input.iso == std::round(input.iso))
        c.iso = int(input.iso);
    c.sequence = reading.sequence;
    c.make = input.make;
    c.model = input.model;
    c.format = reading.format;
    c.mode = input.rawMode;
    c.bayer = bayerOf(input);
    if (!input.mosaic.empty())
        c.dimensions = std::array<int, 2>{input.mosaic.height(), input.mosaic.width()};
    const std::vector<double> black = blackByPosition(input), white = whiteByPosition(input);
    c.black = std::array<double, 4>{black[0], black[1], black[2], black[3]};
    c.white = std::array<double, 4>{white[0], white[1], white[2], white[3]};
    c.shutter = reading.shutter;
    c.aperture = reading.aperture;
    c.signal = NoisePairMeasure::siteMeans(input.mosaic, black);
    return c;
}

NoiseReport::Camera camera(const RawDecoder::SensorReading &reading)
{
    return {reading.input.make, reading.input.model, QString()};
}

NoiseReport::Raw raw(const RawDecoder::SensorReading &reading)
{
    NoiseReport::Raw raw;
    raw.format = reading.format;
    raw.mode = reading.input.rawMode;
    raw.bayer = bayerOf(reading.input);
    raw.bits = reading.bits;
    raw.visibleWidth = reading.input.mosaic.width();
    raw.visibleHeight = reading.input.mosaic.height();
    return raw;
}

int pairCount(const NoiseSession::Plan &plan)
{
    int count = 0;
    for (const auto &iso : plan.isos) {
        if (!iso.reasons.isEmpty())
            continue;
        count += int(iso.darkFit.size() + iso.darkReserved.size());
        for (const auto *levels : {&iso.flatFit, &iso.flatReserved})
            for (const auto &level : *levels)
                count += int(level.pairs.size());
    }
    return count;
}

namespace {

double median(std::vector<double> values)
{
    std::sort(values.begin(), values.end());
    const size_t middle = values.size() / 2;
    return values.size() % 2 ? values[middle] : (values[middle - 1] + values[middle]) / 2.0;
}

void addReason(QStringList &reasons, const QString &reason)
{
    if (!reason.isEmpty() && !reasons.contains(reason))
        reasons.append(reason);
}

// The measurement of one ISO: its pairs read in plan order, the levels of each capture kept to
// give the law its black and white.
class IsoRun
{
public:
    IsoRun(const Session &session, const Hooks &hooks, int iso, int &done, int total, std::vector<PairIssue> *issues)
        : m_session(session), m_hooks(hooks), m_iso(iso), m_done(done), m_total(total), m_issues(issues)
    {
    }

    bool cancelled() const { return m_cancelled; }
    QStringList reasons;

    std::optional<NoisePairMeasure::Result> measure(const NoiseSession::Pair &pair, NoisePairMeasure::Kind kind)
    {
        if (m_cancelled || (m_hooks.cancelled && m_hooks.cancelled())) {
            m_cancelled = true;
            return std::nullopt;
        }
        const QDir folder(m_session.folder);
        QString reason;
        const auto a = m_hooks.read ? m_hooks.read(folder.filePath(pair.first), &reason) : std::nullopt;
        const auto b = a ? m_hooks.read(folder.filePath(pair.second), &reason) : std::nullopt;
        ++m_done;
        if (m_hooks.progress)
            m_hooks.progress(m_done, m_total);
        if (!a || !b) {   // readable when planned, not any more
            addReason(reasons, QStringLiteral("metadata_missing"));
            report(pair, QStringLiteral("metadata_missing"), reason);
            return std::nullopt;
        }
        const auto blackA = blackByPosition(a->input), blackB = blackByPosition(b->input);
        const auto whiteA = whiteByPosition(a->input), whiteB = whiteByPosition(b->input);
        for (size_t site = 0; site < 4; ++site)
            m_blackSum[site] += blackA[site] + blackB[site];
        m_blackCount += 2;
        if (!m_white)
            m_white = whiteA;   // the session checked that the whites of an ISO coincide
        auto result = NoisePairMeasure::measure(a->input.mosaic, b->input.mosaic, kind, blackA, whiteA, blackB, whiteB);
        addReason(reasons, result.reason);
        const auto failed = std::find_if(result.sites.begin(), result.sites.end(),
                                         [](const auto &site) { return !site.reason.isEmpty(); });
        const bool unevenLight = std::any_of(result.sites.begin(), result.sites.end(),
                                             [](const auto &site) { return site.unevenLight; });
        if (!result.reason.isEmpty() || unevenLight)
            report(pair, result.reason, failed == result.sites.end() ? QString() : failed->detail, unevenLight);
        return result;
    }

    double black(size_t site) const { return m_blackCount ? m_blackSum[site] / m_blackCount : 0.0; }
    double white(size_t site) const { return m_white ? (*m_white)[site] : 0.0; }

private:
    void report(const NoiseSession::Pair &pair, const QString &reason, const QString &detail, bool unevenLight = false)
    {
        if (m_issues)
            m_issues->push_back({m_iso, pair.first, pair.second, reason, detail, unevenLight});
    }

    const Session &m_session;
    const Hooks &m_hooks;
    int m_iso = 0;
    int &m_done;
    int m_total = 0;
    std::vector<PairIssue> *m_issues = nullptr;
    bool m_cancelled = false;
    std::array<double, 4> m_blackSum{};
    int m_blackCount = 0;
    std::optional<std::vector<double>> m_white;
};

using SiteFlats = std::array<std::optional<NoiseQualification::Flat>, 4>;

// A flat level at each site: the medians of its pairs, empty where a pair failed.
SiteFlats levelFlats(IsoRun &run, const NoiseSession::Level &level)
{
    std::array<std::vector<double>, 4> levelSignals, levelVariances;
    std::array<int, 4> tiles;
    tiles.fill(std::numeric_limits<int>::max());
    std::array<bool, 4> failed{};
    for (const auto &pair : level.pairs) {
        const auto result = run.measure(pair, NoisePairMeasure::Kind::Flat);
        for (size_t site = 0; site < 4; ++site) {
            const NoisePairMeasure::Site *measured =
                result && result->sites.size() == 4 ? &result->sites[site] : nullptr;
            if (!measured || !measured->reason.isEmpty() || !measured->signal || !measured->variance) {
                failed[site] = true;
                continue;
            }
            levelSignals[site].push_back(*measured->signal);
            levelVariances[site].push_back(*measured->variance);
            tiles[site] = std::min(tiles[site], measured->retainedTiles);
        }
    }
    SiteFlats flats;
    for (size_t site = 0; site < 4; ++site)
        if (!failed[site] && !levelSignals[site].empty())
            flats[site] = NoiseQualification::Flat{median(levelSignals[site]), median(levelVariances[site]), tiles[site]};
    return flats;
}

struct IsoOutcome
{
    std::optional<NoiseReport::QualifiedIso> qualified;
    QStringList reasons;
};

IsoOutcome qualifyIso(IsoRun &run, const NoiseSession::IsoPlan &iso)
{
    std::array<NoiseQualification::Input, 4> inputs;
    const auto darks = [&](const std::vector<NoiseSession::Pair> &pairs, std::vector<double> NoiseQualification::Input::*list) {
        for (const auto &pair : pairs) {
            const auto result = run.measure(pair, NoisePairMeasure::Kind::Dark);
            for (size_t site = 0; site < 4; ++site) {
                const bool measured = result && result->sites.size() == 4 && result->sites[site].variance;
                (inputs[site].*list).push_back(measured ? *result->sites[site].variance : 0.0);   // 0 refuses the site
            }
        }
    };
    darks(iso.darkFit, &NoiseQualification::Input::darkFit);
    darks(iso.darkReserved, &NoiseQualification::Input::darkReserved);
    for (const auto &level : iso.flatFit) {
        const SiteFlats flats = levelFlats(run, level);
        for (size_t site = 0; site < 4; ++site)
            if (flats[site])   // an unusable fitted level reduces the coverage
                inputs[site].flatFit.push_back(*flats[site]);
    }
    for (const auto &level : iso.flatReserved) {
        const SiteFlats flats = levelFlats(run, level);
        for (size_t site = 0; site < 4; ++site)   // a reserved level keeps its role, usable or not
            inputs[site].flatReserved.push_back(flats[site].value_or(NoiseQualification::Flat{}));
    }
    IsoOutcome outcome;
    if (run.cancelled())
        return outcome;
    NoiseReport::QualifiedIso qualified;
    qualified.iso = iso.iso;
    double white = std::numeric_limits<double>::max();
    int flatLevels = std::numeric_limits<int>::max();
    QStringList refusals;
    for (size_t site = 0; site < 4; ++site) {
        inputs[site].black = run.black(site);
        inputs[site].white = run.white(site);
        white = std::min(white, inputs[site].white);
        flatLevels = std::min(flatLevels, int(inputs[site].flatFit.size()));
        const auto fitted = NoiseQualification::qualifyPlane(inputs[site]);
        if (fitted.law)
            qualified.positions[site] = *fitted.law;
        else
            addReason(refusals, NoiseQualification::name(fitted.refusal));
    }
    if (refusals.isEmpty()) {
        qualified.white = int(std::lround(white));
        qualified.darkPairsFit = int(iso.darkFit.size());
        qualified.darkPairsReserved = int(iso.darkReserved.size());
        qualified.flatLevelsFit = flatLevels;
        qualified.flatLevelsReserved = int(iso.flatReserved.size());
        outcome.qualified = qualified;
        return outcome;
    }
    outcome.reasons = run.reasons;
    for (const QString &refusal : refusals)
        addReason(outcome.reasons, refusal);
    return outcome;
}

} // namespace

NoiseReport::Report qualify(const Session &session, const Hooks &hooks, const QString &measuredAtUtc,
                            std::vector<PairIssue> *issues)
{
    NoiseReport::Report report;
    report.measuredAtUtc = measuredAtUtc;
    report.camera = session.camera;
    report.raw = session.raw;
    for (const auto &row : session.plan.files)
        report.input.push_back({row.name, row.sha256, row.iso, row.role, row.reason});
    int done = 0;
    const int total = pairCount(session.plan);
    bool cancelled = false;
    for (const auto &iso : session.plan.isos) {
        if (!iso.reasons.isEmpty()) {
            report.rejected.push_back({iso.iso, iso.reasons});
            continue;
        }
        if (cancelled) {
            report.rejected.push_back({iso.iso, {QStringLiteral("cancelled")}});
            continue;
        }
        IsoRun run(session, hooks, iso.iso, done, total, issues);
        const IsoOutcome outcome = qualifyIso(run, iso);
        if (run.cancelled()) {
            cancelled = true;
            report.rejected.push_back({iso.iso, {QStringLiteral("cancelled")}});
        } else if (outcome.qualified) {
            report.qualified.push_back(*outcome.qualified);
        } else {
            report.rejected.push_back({iso.iso, outcome.reasons});
        }
    }
    if (cancelled) {
        for (const auto &qualified : report.qualified)
            report.rejected.push_back({qualified.iso, {QStringLiteral("cancelled")}});
        report.qualified.clear();
        std::sort(report.rejected.begin(), report.rejected.end(),
                  [](const auto &a, const auto &b) { return a.iso < b.iso; });
        report.status = QStringLiteral("cancelled");
    } else {
        report.status = NoiseReport::statusOf(report);
    }
    return report;
}

} // namespace NoiseAssistant
