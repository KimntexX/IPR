#ifndef IPR_RAW_NOISEQUALIFICATION_H
#define IPR_RAW_NOISEQUALIFICATION_H

#include <QString>

#include <optional>
#include <utility>
#include <vector>

// Qualification of one CFA site of a camera mode at one ISO, contract `paired-cfa-v1` of the noise
// protocol (protocole-bruit.md, 30 November 2026): the temporal variance before demosaicing and
// white balance follows Var(s) = a × max(s, 0) + b, with s and a in DN and b in DN². The read
// variance b comes from dark pairs, the slope a from flat levels; reserved data must agree. This is
// the C++ port of tests/noise_bench/qualification.py, checked against its parity cases.
namespace NoiseQualification {

// One exposure level of a flat field, after the pixel-level screening of its pair.
struct Flat
{
    double signal = 0.0;      // DN above black
    double variance = 0.0;    // temporal variance, DN²
    int tiles = 0;            // accepted 64 × 64 tiles
};

struct Input
{
    double white = 0.0;                 // DN
    double black = 0.0;                 // DN
    std::vector<double> darkFit;        // Var(A − B) / 2 of each fitted dark pair, DN²
    std::vector<double> darkReserved;
    std::vector<Flat> flatFit;
    std::vector<Flat> flatReserved;
};

// Why a site is refused; the names are those of the reports and of the reference.
enum class Refusal {
    DarkCount,                // fewer than 3 fitted dark pairs, or none reserved
    LevelCount,               // fewer than 6 distinct flat levels, or none reserved
    MetadataMissing,          // black and white not 0 ≤ black < white ≤ 65535
    DarkInconsistent,         // a dark variance not positive, or 25 % from the read variance
    TextureOrSaturation,      // a flat saturated, textured, empty or with fewer than 32 tiles
    InsufficientSignalSpan,   // levels spanning less than 20 % of the headroom, or a reserved one outside
    InvalidFit,               // slope not in (0, 1024], or relative RMS above 20 %
    ReservedError,            // reserved flats or darks more than 25 % from the law
};
QString name(Refusal refusal);

struct Law
{
    double black = 0.0;
    double shotSlope = 0.0;         // a, DN
    double readVariance = 0.0;      // b, DN²
    double signalMin = 0.0, signalMax = 0.0;
    double fitRmsRelative = 0.0;
    double reservedAbsRelativeMedian = 0.0;
    double reservedDarkAbsRelative = 0.0;
};

struct Result
{
    std::optional<Law> law;
    Refusal refusal = Refusal::DarkCount;   // meaningful when law is empty
};
Result qualifyPlane(const Input &input);

// The law of a pixel divided by `divisor` (the RAW's white minus black, say): a / D and b / D².
// Empty for a divisor that is not positive and finite.
std::optional<std::pair<double, double>> normalizedLaw(double shotSlope, double readVariance, double divisor);

} // namespace NoiseQualification

#endif // IPR_RAW_NOISEQUALIFICATION_H
