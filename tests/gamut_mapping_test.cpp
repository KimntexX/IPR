#include "GamutMapping.h"
#include "WorkingColorSpace.h"
#include "patience.h"

#include <QElapsedTimer>

#include <cmath>
#include <iostream>
#include <random>

// The gamut mapping of #93: in Oklab, the hue kept, a pushed blue deeper rather than paler, the
// colours inside the gamut untouched, and a result that moves on as a slider pushes further.
namespace {

int failures = 0;

bool check(bool condition, const char *message)
{
    if (!condition) {
        std::cerr << "FAILED: " << message << '\n';
        ++failures;
    }
    return condition;
}

ipr::Vec3f decoded(int r, int g, int b)
{
    return {WorkingColor::srgbDecode(r / 255.0f), WorkingColor::srgbDecode(g / 255.0f), WorkingColor::srgbDecode(b / 255.0f)};
}

ipr::Vec3d lab(const ipr::Vec3f &rgb)
{
    return WorkingColor::toOklab({rgb[0], rgb[1], rgb[2]});
}

double chromaOf(const ipr::Vec3d &p) { return std::hypot(p[1], p[2]); }
double hueOf(const ipr::Vec3d &p) { return std::atan2(p[2], p[1]) * 180.0 / 3.14159265358979; }
double hueDistance(double a, double b) { return std::abs(std::remainder(a - b, 360.0)); }

// A colour of the sRGB gamut, its Oklab chroma scaled.
ipr::Vec3f pushed(const ipr::Vec3f &rgb, double gain)
{
    const ipr::Vec3d p = lab(rgb);
    const ipr::Vec3d out = WorkingColor::fromOklab({p[0], p[1] * gain, p[2] * gain});
    return {float(out[0]), float(out[1]), float(out[2])};
}

bool within(const ipr::Vec3f &rgb)
{
    for (int c = 0; c < 3; ++c)
        if (!(rgb[c] >= 0.0f && rgb[c] <= 1.0f))
            return false;
    return true;
}

void testCusps()
{
    const auto &gamut = GamutMapping::Gamut::srgb();
    const struct { ipr::Vec3f primary; const char *name; } primaries[] = {
        {{1, 0, 0}, "red"}, {{0, 1, 0}, "green"}, {{0, 0, 1}, "blue"},
        {{1, 1, 0}, "yellow"}, {{0, 1, 1}, "cyan"}, {{1, 0, 1}, "magenta"}};
    for (const auto &p : primaries) {
        const ipr::Vec3d expected = lab(p.primary);
        const double c = chromaOf(expected);
        const auto cusp = gamut.cusp(float(expected[1] / c), float(expected[2] / c));
        // Beside the blue primary, the blue-cyan edge climbs in lightness at an almost constant hue:
        // the cusp changes within a fraction of a degree, and the table blurs that corner.
        const double tolerance = p.primary[2] == 1.0f && p.primary[0] == 0.0f && p.primary[1] == 0.0f ? 0.04 : 2e-3;
        if (!check(std::abs(cusp.lightness - expected[0]) < tolerance && std::abs(cusp.chroma - c) < tolerance, p.name))
            std::cerr << "  cusp L " << cusp.lightness << " C " << cusp.chroma << ", expected L " << expected[0] << " C " << c << '\n';
    }
}

void testInsideUntouched()
{
    const auto &gamut = GamutMapping::Gamut::srgb();
    for (const ipr::Vec3f &rgb : {decoded(128, 128, 128), decoded(225, 170, 140), decoded(110, 160, 215),
                                  decoded(40, 120, 60), ipr::Vec3f{0, 0, 0}, ipr::Vec3f{1, 1, 1}}) {
        const ipr::Vec3f out = gamut.map(rgb);
        check(std::abs(out[0] - rgb[0]) < 1e-6f && std::abs(out[1] - rgb[1]) < 1e-6f && std::abs(out[2] - rgb[2]) < 1e-6f,
              "a colour away from the boundary comes back unchanged");
    }
}

void testRandomColours()
{
    const auto &gamut = GamutMapping::Gamut::srgb();
    std::mt19937 random(93);
    std::uniform_real_distribution<float> any(-0.5f, 1.6f);
    int outside = 0;
    double worstHue = 0.0;
    for (int i = 0; i < 20000; ++i) {
        const ipr::Vec3f rgb{any(random), any(random), any(random)};
        const ipr::Vec3f out = gamut.map(rgb);
        if (!within(out)) {
            ++outside;
            continue;
        }
        const ipr::Vec3d before = lab(rgb);
        const ipr::Vec3d after = lab(out);
        // The hue is kept wherever the result keeps some colour, within the hue freedom.
        if (chromaOf(after) > 0.02 && before[0] > 0.05 && before[0] < 0.98)
            worstHue = std::max(worstHue, hueDistance(hueOf(before), hueOf(after)));
    }
    check(outside == 0, "every colour, out of range ones included, ends inside [0, 1]");
    if (!check(worstHue < GamutMapping::Parameters{}.hueFreedom + 0.5, "the hue is kept within the hue freedom"))
        std::cerr << "  worst hue shift " << worstHue << " degrees\n";
}

void testPushedBlues()
{
    const auto &gamut = GamutMapping::Gamut::srgb();
    // The cases of #93: a vivid blue pushed by saturation or vibrance got paler than at 0.
    for (const ipr::Vec3f &start : {decoded(20, 40, 230), decoded(40, 90, 190)}) {
        const ipr::Vec3d origin = lab(start);
        double previous = chromaOf(origin);
        bool progressive = true;
        bool deeper = true;
        for (double gain : {1.25, 1.5, 2.0, 3.0}) {
            const ipr::Vec3d after = lab(gamut.map(pushed(start, gain)));
            progressive = progressive && chromaOf(after) >= previous - 1e-4;
            deeper = deeper && after[0] <= origin[0] + 0.02;
            previous = chromaOf(after);
        }
        check(progressive, "a pushed blue keeps gaining chroma");
        check(deeper, "a pushed blue does not get paler");
    }
}

// A colour of the sRGB gamut, its Oklab chroma scaled and its hue turned.
ipr::Vec3f turned(const ipr::Vec3f &rgb, double gain, double degrees)
{
    const ipr::Vec3d p = lab(rgb);
    const double angle = degrees * 3.14159265358979 / 180.0;
    const double a = p[1] * gain;
    const double b = p[2] * gain;
    const ipr::Vec3d out = WorkingColor::fromOklab({p[0], a * std::cos(angle) - b * std::sin(angle), a * std::sin(angle) + b * std::cos(angle)});
    return {float(out[0]), float(out[1]), float(out[2])};
}

void testTurnedBlues()
{
    // The vibrance turns a vivid blue a few degrees towards cyan while it pushes it: beside the
    // blue primary the boundary's chroma falls steeply there, and the exact hue came back greyer
    // than the blue at 0. Within the hue freedom it keeps at least its chroma.
    const auto &gamut = GamutMapping::Gamut::srgb();
    for (const ipr::Vec3f &start : {decoded(20, 40, 230), decoded(40, 90, 190)}) {
        const ipr::Vec3d origin = lab(start);
        const ipr::Vec3d after = lab(gamut.map(turned(start, 1.5, -3.0)));
        if (!check(chromaOf(after) >= chromaOf(origin) - 0.01, "a pushed blue turned towards cyan keeps its chroma"))
            std::cerr << "  chroma " << chromaOf(after) << ", at 0 " << chromaOf(origin) << '\n';
        check(hueDistance(hueOf(after), hueOf(origin)) < 3.0 + 0.5, "it stays a blue of that hue");
    }
    // Away from the corners the hue is kept exactly: a pushed orange.
    const ipr::Vec3f orange = decoded(230, 120, 40);
    const ipr::Vec3d before = lab(pushed(orange, 2.0));
    const ipr::Vec3d after = lab(gamut.map(pushed(orange, 2.0)));
    check(hueDistance(hueOf(before), hueOf(after)) < 0.5, "an orange keeps its hue");
}

void testContinuity()
{
    // Along a ray crossing the boundary, the result moves by small steps: no jump at the knee.
    const auto &gamut = GamutMapping::Gamut::srgb();
    for (const ipr::Vec3f &start : {decoded(200, 30, 30), decoded(20, 40, 230), decoded(230, 210, 40), decoded(40, 160, 60)}) {
        ipr::Vec3d previous = lab(gamut.map(pushed(start, 0.5)));
        double worst = 0.0;
        for (int i = 1; i <= 300; ++i) {
            const ipr::Vec3d now = lab(gamut.map(pushed(start, 0.5 + i * 0.01)));
            worst = std::max(worst, std::hypot(now[0] - previous[0], std::hypot(now[1] - previous[1], now[2] - previous[2])));
            previous = now;
        }
        if (!check(worst < 0.01, "the mapping is continuous along a pushed ray"))
            std::cerr << "  largest step " << worst << '\n';
    }
}

void testOtherGamut()
{
    // Display P3, D65: a monitor's gamut (#94). Its red is outside sRGB but inside P3.
    const ipr::Matrix33d p3ToXyz(.4865709, .2656677, .1982173,
                                 .2289746, .6917385, .0792869,
                                 .0000000, .0451134, 1.0439444);
    const ipr::Matrix33d srgbToLms(.4122214708, .5363325363, .0514459929,
                                   .2119034982, .6806995451, .1073969566,
                                   .0883024619, .2817188376, .6299787005);
    const GamutMapping::Gamut p3(srgbToLms * WorkingColor::srgbToXyz().inv() * p3ToXyz);
    // The P3 red, on the boundary, is only softened, far beyond the sRGB red.
    const ipr::Vec3f out = p3.map({1.0f, 0.0f, 0.0f});
    const ipr::Matrix33d p3ToSrgb = WorkingColor::srgbToXyz().inv() * p3ToXyz;
    const ipr::Vec3d inSrgb = p3ToSrgb * ipr::Vec3d(out[0], out[1], out[2]);
    const ipr::Vec3d redLab = WorkingColor::toOklab(p3ToSrgb * ipr::Vec3d(1, 0, 0));
    const ipr::Vec3d outLab = WorkingColor::toOklab(inSrgb);
    check(chromaOf(outLab) > 0.95 * chromaOf(redLab) && chromaOf(outLab) > chromaOf(lab({1, 0, 0})) + 0.02 &&
              hueDistance(hueOf(outLab), hueOf(redLab)) < 0.5,
          "the P3 red stays a P3 red");
    std::mt19937 random(94);
    std::uniform_real_distribution<float> any(-0.5f, 1.6f);
    bool all = true;
    for (int i = 0; i < 5000; ++i)
        all = all && within(p3.map({any(random), any(random), any(random)}));
    check(all, "every colour ends inside the P3 gamut");
}

void testSpeed()
{
    // A preview of 2 Mpx with a fifth of its colours saturated, on one thread.
    const auto &gamut = GamutMapping::Gamut::srgb();
    std::mt19937 random(7);
    std::uniform_real_distribution<float> inside(0.05f, 0.95f);
    std::uniform_real_distribution<float> any(-0.3f, 1.3f);
    std::vector<ipr::Vec3f> colours(200000);
    for (size_t i = 0; i < colours.size(); ++i)
        colours[i] = i % 5 == 0 ? ipr::Vec3f{any(random), any(random), any(random)}
                                : ipr::Vec3f{inside(random) * 0.6f + 0.2f, inside(random) * 0.6f + 0.2f, inside(random) * 0.6f + 0.2f};
    QElapsedTimer clock;
    clock.start();
    float sum = 0.0f;
    for (const ipr::Vec3f &c : colours)
        sum += gamut.map(c)[0];
    const double perMegapixel = double(clock.nsecsElapsed()) / 1e6 / (double(colours.size()) / 1e6);
    std::cout << "gamut mapping: " << perMegapixel << " ms per megapixel on one thread (" << sum << ")\n";
    // The sanitizers slow everything several times: their bound says the mapping ends, not how fast.
    check(perMegapixel < 2000.0 * Patience, "the mapping stays affordable");
}

} // namespace

int main()
{
    testCusps();
    testInsideUntouched();
    testRandomColours();
    testPushedBlues();
    testTurnedBlues();
    testContinuity();
    testOtherGamut();
    testSpeed();
    if (failures)
        std::cerr << failures << " check(s) failed\n";
    else
        std::cout << "gamutMappingTests: all checks passed\n";
    return failures ? 1 : 0;
}
