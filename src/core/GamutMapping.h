#ifndef IPR_CORE_GAMUTMAPPING_H
#define IPR_CORE_GAMUTMAPPING_H

#include "Types.h"

#include <array>

// The mapping of the rendered colours into an output gamut (#93): sRGB for the exports and the
// default screen, a monitor's gamut for the display (#94). In Oklab, along a line that keeps the
// hue, from the colour towards a grey between its lightness and the lightness of the gamut's most
// saturated colour of that hue (its cusp, Ottosson's adaptive L0): a blue pushed past the
// boundary gets deeper instead of paler.
namespace GamutMapping {

// How far the line leans towards the cusp's lightness: small keeps the lightness, large aims at
// the cusp. And the share of the boundary distance past which colours are compressed softly; 1,
// the default, leaves every colour of the gamut exactly as it is (a photo opened and exported
// without edits keeps its colours), the others brought onto the boundary. And, for a colour
// outside, how many degrees its hue may turn when that keeps more chroma, each degree costing
// huePenalty of chroma: beside the blue primary the boundary's chroma falls steeply with the hue,
// and a blue that the vibrance turned slightly towards cyan would otherwise come back greyer.
struct Parameters
{
    float alpha = 3.0f;
    float knee = 1.0f;
    float hueFreedom = 3.0f;
    float huePenalty = 0.01f;
};

// A gamut of linear RGB with white (1, 1, 1), and the cusp of each hue, computed once.
class Gamut
{
public:
    // rgbToLms: the gamut's linear RGB to Ottosson's LMS (before the cube root).
    explicit Gamut(const ipr::Matrix33d &rgbToLms, Parameters parameters = {});
    // Linear sRGB.
    static const Gamut &srgb();

    // A colour of the gamut's linear RGB, finite, any range: in [0, 1] on each channel. A colour
    // inside the gamut and away from its boundary comes back unchanged; one outside keeps its
    // hue, within the hue freedom.
    ipr::Vec3f map(const ipr::Vec3f &rgb) const;

    // The lightness and chroma of the hue's most saturated colour, the hue given by a unit (a, b).
    struct Cusp
    {
        float lightness = 0.0f;
        float chroma = 0.0f;
    };
    Cusp cusp(float a, float b) const;

private:
    static constexpr int HueSteps = 1024;
    // Hues tried on each side of the colour's, within the hue freedom.
    static constexpr int HueSamples = 6;

    struct Turn
    {
        float degrees = 0.0f;
        float cos = 1.0f;
        float sin = 0.0f;
    };

    ipr::Vec3f toLab(const ipr::Vec3f &rgb) const;
    ipr::Vec3f toRgb(const ipr::Vec3f &lab) const;
    Cusp computeCusp(float a, float b) const;
    // The cusp at a position of the table, in steps from the hue -pi, any real.
    Cusp cuspAt(float position) const;
    float chromaOf(const ipr::Vec3f &rgb) const;
    // The colour of lightness and chroma at the unit hue (a, b), mapped along the line towards
    // its grey; inGamut: the colour is in the gamut (only mapped then within the soft zone).
    ipr::Vec3f project(float lightness, float chroma, float a, float b, bool inGamut) const;
    // Whether turning the hue could keep enough chroma to pay its penalty, judged on the cusps.
    bool worthTurning(float a, float b) const;

    ipr::Matrix33f m_toLms;
    ipr::Matrix33f m_fromLms;
    Parameters m_parameters;
    std::array<Cusp, HueSteps + 1> m_cusps{};
    std::array<Turn, 2 * HueSamples> m_turns{};
};

} // namespace GamutMapping

#endif // IPR_CORE_GAMUTMAPPING_H
