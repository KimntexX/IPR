#include "GamutMapping.h"

#include <algorithm>
#include <cmath>

namespace GamutMapping {

namespace {

// Ottosson's Oklab, the step after LMS: cube roots of LMS to Lab, and back.
const ipr::Matrix33f &lmsToLab()
{
    static const ipr::Matrix33f matrix(.2104542553f, .7936177850f, -.0040720468f,
                                       1.9779984951f, -2.4285922050f, .4505937099f,
                                       .0259040371f, .7827717662f, -.8086757660f);
    return matrix;
}
const ipr::Matrix33f &labToLms()
{
    static const ipr::Matrix33f matrix(1.0f, .3963377774f, .2158037573f,
                                       1.0f, -.1055613458f, -.0638541728f,
                                       1.0f, -.0894841775f, -1.2914855480f);
    return matrix;
}

constexpr float Pi = 3.14159265358979f;
// A channel this close to 0 or 1 counts as inside: float rounding of the conversions.
constexpr float Tolerance = 2e-6f;
// Halvings of the boundary search: the boundary within 2^-24 of the colour's distance.
constexpr int Halvings = 24;

bool inside(const ipr::Vec3f &rgb)
{
    return rgb[0] >= -Tolerance && rgb[1] >= -Tolerance && rgb[2] >= -Tolerance &&
           rgb[0] <= 1.0f + Tolerance && rgb[1] <= 1.0f + Tolerance && rgb[2] <= 1.0f + Tolerance;
}

ipr::Vec3f clamped(const ipr::Vec3f &rgb)
{
    return {std::clamp(rgb[0], 0.0f, 1.0f), std::clamp(rgb[1], 0.0f, 1.0f), std::clamp(rgb[2], 0.0f, 1.0f)};
}

} // namespace

Gamut::Gamut(const ipr::Matrix33d &rgbToLms, Parameters parameters)
    : m_toLms(rgbToLms), m_fromLms(rgbToLms.inv()), m_parameters(parameters)
{
    m_parameters.knee = std::clamp(m_parameters.knee, 0.5f, 1.0f);
    m_parameters.alpha = std::max(m_parameters.alpha, 0.0f);
    m_parameters.hueFreedom = std::clamp(m_parameters.hueFreedom, 0.0f, 10.0f);
    m_parameters.huePenalty = std::max(m_parameters.huePenalty, 0.0f);
    for (int i = 0; i < HueSamples; ++i) {
        const float degrees = m_parameters.hueFreedom * float(i + 1) / float(HueSamples);
        const float angle = degrees * Pi / 180.0f;
        m_turns[size_t(2 * i)] = {degrees, std::cos(angle), std::sin(angle)};
        m_turns[size_t(2 * i + 1)] = {-degrees, std::cos(angle), -std::sin(angle)};
    }
    for (int i = 0; i < HueSteps; ++i) {
        const float hue = -Pi + 2.0f * Pi * float(i) / float(HueSteps);
        m_cusps[size_t(i)] = computeCusp(std::cos(hue), std::sin(hue));
    }
    m_cusps[HueSteps] = m_cusps[0];
}

const Gamut &Gamut::srgb()
{
    static const Gamut gamut(ipr::Matrix33d(.4122214708, .5363325363, .0514459929,
                                            .2119034982, .6806995451, .1073969566,
                                            .0883024619, .2817188376, .6299787005));
    return gamut;
}

ipr::Vec3f Gamut::toLab(const ipr::Vec3f &rgb) const
{
    const ipr::Vec3f lms = m_toLms * rgb;
    return lmsToLab() * ipr::Vec3f(std::cbrt(lms[0]), std::cbrt(lms[1]), std::cbrt(lms[2]));
}

ipr::Vec3f Gamut::toRgb(const ipr::Vec3f &lab) const
{
    const ipr::Vec3f root = labToLms() * lab;
    return m_fromLms * ipr::Vec3f(root[0] * root[0] * root[0], root[1] * root[1] * root[1],
                                  root[2] * root[2] * root[2]);
}

Gamut::Cusp Gamut::computeCusp(float a, float b) const
{
    // Along the hue at lightness 1, the RGB of saturation s = C / L only scales with the lightness
    // (Oklab is homogeneous of degree 1/3): the largest s with no negative channel is the hue's
    // most saturated colour, and its brightest channel at 1 gives the cusp's lightness.
    const auto atSaturation = [&](float s) { return toRgb({1.0f, s * a, s * b}); };
    const auto valid = [](const ipr::Vec3f &rgb) { return rgb[0] >= 0.0f && rgb[1] >= 0.0f && rgb[2] >= 0.0f; };
    float low = 0.0f;
    float high = 0.0f;
    for (float s = 0.01f; s <= 4.0f; s += 0.01f) {
        if (!valid(atSaturation(s))) {
            high = s;
            break;
        }
        low = s;
    }
    if (high == 0.0f)
        high = low;
    for (int i = 0; i < 30; ++i) {
        const float middle = 0.5f * (low + high);
        (valid(atSaturation(middle)) ? low : high) = middle;
    }
    const ipr::Vec3f rgb = atSaturation(low);
    const float peak = std::max({rgb[0], rgb[1], rgb[2]});
    const float lightness = peak > 0.0f ? std::cbrt(1.0f / peak) : 1.0f;
    return {std::clamp(lightness, 0.01f, 1.0f), lightness * low};
}

Gamut::Cusp Gamut::cuspAt(float position) const
{
    position -= float(HueSteps) * std::floor(position / float(HueSteps));
    const int index = std::clamp(int(position), 0, HueSteps - 1);
    const float t = std::clamp(position - float(index), 0.0f, 1.0f);
    const Cusp &first = m_cusps[size_t(index)];
    const Cusp &second = m_cusps[size_t(index) + 1];
    return {first.lightness + t * (second.lightness - first.lightness),
            first.chroma + t * (second.chroma - first.chroma)};
}

Gamut::Cusp Gamut::cusp(float a, float b) const
{
    return cuspAt((std::atan2(b, a) + Pi) / (2.0f * Pi) * float(HueSteps));
}

float Gamut::chromaOf(const ipr::Vec3f &rgb) const
{
    const ipr::Vec3f lab = toLab(rgb);
    return std::hypot(lab[1], lab[2]);
}

ipr::Vec3f Gamut::project(float lightness, float chroma, float a, float b, bool inGamut) const
{
    const Cusp top = cusp(a, b);

    // Ottosson's adaptive L0 towards the cusp: the grey the line goes to, between the colour's
    // lightness and the cusp's, the nearer the cusp the more saturated the colour.
    const float difference = lightness - top.lightness;
    const float k = 2.0f * (difference > 0.0f ? 1.0f - top.lightness : top.lightness);
    const float e1 = 0.5f * k + std::abs(difference) + m_parameters.alpha * chroma / std::max(k, 1e-4f);
    const float root = std::sqrt(std::max(e1 * e1 - 2.0f * k * std::abs(difference), 0.0f));
    const float grey = std::clamp(top.lightness + 0.5f * std::copysign(1.0f, difference) * (e1 - root), 0.0f, 1.0f);
    // t = 0 is that grey, t = 1 the colour.
    const auto along = [&](float t) {
        return toRgb({grey + t * (lightness - grey), t * chroma * a, t * chroma * b});
    };

    const float knee = m_parameters.knee;
    float low = 0.0f;
    float high = 1.0f;
    if (inGamut) {
        // Inside, and away from the boundary: unchanged.
        if (knee >= 1.0f || inside(along(1.0f / knee)))
            return clamped(along(1.0f));
        low = 1.0f;
        high = 1.0f / knee;
    }
    for (int i = 0; i < Halvings; ++i) {
        const float middle = 0.5f * (low + high);
        (inside(along(middle)) ? low : high) = middle;
    }
    if (!(low > 1e-6f))
        return clamped(along(0.0f));
    // The colour's distance from the grey, the boundary's being 1, compressed past the knee so
    // that it approaches the boundary without reaching it.
    const float distance = 1.0f / low;
    const float compressed = knee >= 1.0f ? 1.0f : knee + (1.0f - knee) * std::tanh((distance - knee) / (1.0f - knee));
    return clamped(along(compressed * low));
}

bool Gamut::worthTurning(float a, float b) const
{
    const float position = (std::atan2(b, a) + Pi) / (2.0f * Pi) * float(HueSteps);
    const float base = cuspAt(position).chroma;
    for (const Turn &turn : m_turns)
        if (cuspAt(position + turn.degrees / 360.0f * float(HueSteps)).chroma - m_parameters.huePenalty * std::abs(turn.degrees) > base)
            return true;
    return false;
}

ipr::Vec3f Gamut::map(const ipr::Vec3f &rgb) const
{
    const bool within = inside(rgb);
    if (within && m_parameters.knee >= 1.0f)
        return clamped(rgb);
    const ipr::Vec3f lab = toLab(rgb);
    const float lightness = lab[0];
    const float chroma = std::hypot(lab[1], lab[2]);
    if (!(chroma > 1e-7f)) {
        // A grey: its lightness within black and white.
        const float level = std::clamp(lightness, 0.0f, 1.0f);
        const float linear = level * level * level;
        return {linear, linear, linear};
    }
    const float a = lab[1] / chroma;
    const float b = lab[2] / chroma;
    if (within)
        return project(lightness, chroma, a, b, true);

    ipr::Vec3f best = project(lightness, chroma, a, b, false);
    // Where the gamut's chroma changes steeply with the hue, the nearby hue that keeps the most
    // chroma once its turn is paid for; elsewhere the hue is kept, at no extra cost.
    if (m_parameters.hueFreedom > 0.0f && worthTurning(a, b)) {
        float bestScore = chromaOf(best);
        for (const Turn &turn : m_turns) {
            const ipr::Vec3f candidate = project(lightness, chroma, a * turn.cos - b * turn.sin, a * turn.sin + b * turn.cos, false);
            const float score = chromaOf(candidate) - m_parameters.huePenalty * std::abs(turn.degrees);
            if (score > bestScore) {
                bestScore = score;
                best = candidate;
            }
        }
    }
    return best;
}

} // namespace GamutMapping
