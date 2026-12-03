#ifndef IPR_RAW_NOISEPAIRMEASURE_H
#define IPR_RAW_NOISEPAIRMEASURE_H

#include "Image.h"

#include <QString>

#include <array>
#include <optional>
#include <vector>

// The pixel-level measurement of a pair of captures for the camera qualification, contract
// paired-cfa-v1 (protocole-bruit.md): the C++ port of tests/noise_bench/paired_cfa.py, checked
// against tests/fixtures/noise-paired-cfa-parity-v1.json. It feeds NoiseQualification::qualifyPlane.
//
// The measured window is the grid of whole Bayer cells less a tenth of it at each edge; the four
// sites share it. A dark pair gives the temporal variance Var(A − B) / 2 over the window. A flat
// pair is screened as a whole (exposure drift of 1 %; a quadrant spread over 5 % is a warning only,
// each tile losing its own plane), then by tiles of 64 × 64 samples of a site: saturation at 95 % of the useful signal, drift, texture after a plane
// is removed from the pair mean and difference. At least 32 tiles must remain; the medians of their
// signal and temporal variance are the site's measure.
namespace NoisePairMeasure {

enum class Kind { Dark, Flat };

struct TileRejections
{
    int saturation = 0;
    int exposureDrift = 0;
    int nonpositiveSignal = 0;
    int zeroVariance = 0;
    int texture = 0;
};

struct Site
{
    QString reason;                  // empty when measured; the report's reason names otherwise
    QString detail;                  // flat pairs: why the site failed (insufficient_tiles, ...)
    bool unevenLight = false;        // flat pairs: the warning quadrant_nonuniformity, measured or not
    std::optional<double> signal;    // DN above black, the mean of the two captures
    std::optional<double> variance;  // temporal variance, DN²
    int candidateTiles = 0;          // flat pairs only
    int retainedTiles = 0;
    TileRejections rejections;
};

struct Result
{
    QString reason;                              // the first failing site's, or of the pair
    std::optional<std::array<int, 4>> window;    // x, y, width, height in Bayer cells
    std::vector<Site> sites;                     // four in row-major Bayer order, when measured
};

// a and b: U16 mosaics of the visible area, unoriented. black and white: absolute DN at the four
// visible Bayer positions, for each capture. Matching the captures (camera, ISO, role) is the
// caller's work.
Result measure(const ipr::Image &a, const ipr::Image &b, Kind kind, const std::vector<double> &blackA,
               const std::vector<double> &whiteA, const std::vector<double> &blackB, const std::vector<double> &whiteB);

// The mean of each site over the central window, its black removed: the signal by which the session
// tells a dark from a flat when the user has not said. Empty for a mosaic the contract does not
// admit or without four blacks.
std::optional<std::array<double, 4>> siteMeans(const ipr::Image &mosaic, const std::vector<double> &black);

} // namespace NoisePairMeasure

#endif // IPR_RAW_NOISEPAIRMEASURE_H
