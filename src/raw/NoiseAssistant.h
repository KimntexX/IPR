#ifndef IPR_RAW_NOISEASSISTANT_H
#define IPR_RAW_NOISEASSISTANT_H

#include "NoiseReport.h"
#include "NoiseSession.h"
#include "RawDecoder.h"

#include <QString>

#include <functional>
#include <optional>
#include <vector>

// The camera qualification of the assistant, from a folder of RAW files to the local report
// (protocole-bruit.md, contract paired-cfa-v1): each RAW is read once to plan the session
// (NoiseSession), then each planned pair is read again and measured (NoisePairMeasure), and the
// four sites of every ISO are fitted (NoiseQualification). The reading is injected, so that the
// chain runs on synthetic mosaics in the tests.
namespace NoiseAssistant {

// The black and white levels of a reading at the four visible Bayer positions, row-major.
std::vector<double> blackByPosition(const RawInput::Input &input);
std::vector<double> whiteByPosition(const RawInput::Input &input);
// The visible 2x2 pattern as the report names it (RGGB, ...); empty for another arrangement.
QString bayerOf(const RawInput::Input &input);

// The session fields of a reading; the session fills the name and the digest.
NoiseSession::Capture capture(const RawDecoder::SensorReading &reading);
// The camera and RAW sections of the report, from a reading of the session.
NoiseReport::Camera camera(const RawDecoder::SensorReading &reading);
NoiseReport::Raw raw(const RawDecoder::SensorReading &reading);

using Read = std::function<std::optional<RawDecoder::SensorReading>(const QString &path, QString *reason)>;

struct Hooks
{
    Read read;
    std::function<void(int done, int total)> progress;   // pairs read and measured
    std::function<bool()> cancelled;
};

struct Session
{
    QString folder;
    NoiseSession::Plan plan;
    NoiseReport::Camera camera;
    NoiseReport::Raw raw;
};

// A pair to report: refused, its captures to take again and why, or measured under an uneven light.
struct PairIssue
{
    int iso = 0;
    QString first, second;
    QString reason;   // the report's reason code, empty for a measured pair
    QString detail;   // flat pairs: mean_drift, insufficient_tiles, ...
    bool unevenLight = false;   // a warning, at one site or more: no effect on the verdict
};

// The pairs a plan asks to measure, all ISOs included.
int pairCount(const NoiseSession::Plan &plan);

// Measures the planned pairs of the ISOs the plan admits and fits their four sites. An ISO is
// qualified when its four sites are; otherwise it is rejected with the reasons of its pairs and
// sites. A fitted flat level unusable at a site is left out there (less coverage); a reserved one
// keeps its role and refuses the site. A cancelled run qualifies nothing. The failed pairs and
// the warnings go to `issues` when given.
NoiseReport::Report qualify(const Session &session, const Hooks &hooks, const QString &measuredAtUtc,
                            std::vector<PairIssue> *issues = nullptr);

} // namespace NoiseAssistant

#endif // IPR_RAW_NOISEASSISTANT_H
