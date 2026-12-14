#include "Warp.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include <iostream>
#include <random>
#include <stdexcept>

using namespace ipr;

namespace {

void check(bool condition, const char *what)
{
    if (!condition) throw std::runtime_error(what);
}

Image filled(Size size, int channels, const std::function<float(int x, int y, int c)> &value)
{
    Image image = Image::create(size, Depth::F32, channels);
    for (int y = 0; y < size.height; ++y)
        for (int x = 0; x < size.width; ++x)
            for (int c = 0; c < channels; ++c)
                image.mutableRow<float>(y)[x * channels + c] = value(x, y, c);
    return image;
}

float at(const Image &image, int x, int y, int c = 0)
{
    return image.row<float>(y)[x * image.channels() + c];
}

Matrix33d translation(double dx, double dy)
{
    Matrix33d m = Matrix33d::identity();
    m(0, 2) = dx;
    m(1, 2) = dy;
    return m;
}

const Resampling all[] = {Resampling::Linear, Resampling::Cubic, Resampling::Lanczos4};

// Read on whole pixels, every kernel gives each pixel back: its weights are one at the centre.
void wholePixelsComeBack()
{
    std::mt19937 random(4);
    std::uniform_real_distribution<float> uniform(0.0f, 1.0f);
    const Image image = filled({23, 17}, 3, [&](int, int, int) { return uniform(random); });
    for (const Resampling resampling : all) {
        Image out = Image::create({20, 14}, Depth::F32, 3);
        warpPerspectiveInto(image, out, translation(2, 3), resampling, Outside::LastPixel);
        for (int y = 0; y < 14; ++y)
            for (int x = 0; x < 20; ++x)
                for (int c = 0; c < 3; ++c)
                    check(std::abs(at(out, x, y, c) - at(image, x + 2, y + 3, c)) < 1e-6f, "a shift by whole pixels");
        const Image mapX = filled({20, 14}, 1, [](int x, int, int) { return float(x + 2); });
        const Image mapY = filled({20, 14}, 1, [](int, int y, int) { return float(y + 3); });
        Image remapped = Image::create({20, 14}, Depth::F32, 3);
        remapInto(image, remapped, mapX, mapY, resampling, Outside::Zero);
        for (int y = 0; y < 14; ++y)
            for (int x = 0; x < 20; ++x)
                check(std::abs(at(remapped, x, y, 1) - at(image, x + 2, y + 3, 1)) < 1e-6f, "the same through maps");
    }
}

void aFlatImageStaysFlatInside()
{
    const Image flat = filled({30, 20}, 2, [](int, int, int c) { return 0.5f + 0.25f * float(c); });
    Matrix33d turn = Matrix33d::identity();
    turn(0, 0) = 0.9;
    turn(0, 1) = 0.2;
    turn(1, 0) = -0.2;
    turn(1, 1) = 0.9;
    turn(0, 2) = 4.3;
    turn(1, 2) = 2.7;
    for (const Resampling resampling : all) {
        Image out = Image::create({30, 20}, Depth::F32, 2);
        warpPerspectiveInto(flat, out, turn, resampling, Outside::LastPixel);
        for (int y = 0; y < 20; ++y)
            for (int x = 0; x < 30; ++x)
                check(std::abs(at(out, x, y, 1) - 0.75f) < 1e-5f, "the last pixel keeps a flat image flat");
    }
}

// Halfway between two pixels, linear takes their mean; far beyond, the last pixel or zero.
void betweenAndBeyond()
{
    const Image row = filled({4, 1}, 1, [](int x, int, int) { return float(x); });
    const Image mapX = filled({3, 1}, 1, [](int x, int, int) { return x == 0 ? 1.5f : x == 1 ? -9.0f : 40.0f; });
    const Image mapY = filled({3, 1}, 1, [](int, int, int) { return 0.0f; });
    Image out = Image::create({3, 1}, Depth::F32, 1);
    remapInto(row, out, mapX, mapY, Resampling::Linear, Outside::LastPixel);
    check(std::abs(at(out, 0, 0) - 1.5f) < 1e-6f, "the mean of two pixels");
    check(at(out, 1, 0) == 0.0f && at(out, 2, 0) == 3.0f, "the last pixel on each side");
    remapInto(row, out, mapX, mapY, Resampling::Linear, Outside::Zero);
    check(at(out, 1, 0) == 0.0f && at(out, 2, 0) == 0.0f, "zero beyond");
    const Image mapNaN = filled({3, 1}, 1, [](int, int, int) { return std::nanf(""); });
    remapInto(row, out, mapNaN, mapY, Resampling::Cubic, Outside::Zero);
    check(at(out, 0, 0) == 0.0f, "a position that is not a number reads beyond");
}

void fractionalImpulse()
{
    const Image impulse = filled({5, 5}, 1, [](int x, int y, int) {
        return x == 2 && y == 2 ? 1.0f : 0.0f;
    });
    const Image mapX = filled({3, 1}, 1, [](int x, int, int) {
        constexpr float positions[] = {1.5f, 1.504f, 0.5f};
        return positions[x];
    });
    const Image mapY = filled({3, 1}, 1, [](int, int, int) { return 1.5f; });
    Image output = Image::create({3, 1}, Depth::F32, 1);
    remapInto(impulse, output, mapX, mapY, Resampling::Linear, Outside::Zero);
    check(at(output, 0, 0) == 0.25f && std::abs(at(output, 1, 0) - 0.252f) < 1e-6f &&
          at(output, 2, 0) == 0.0f, "bilinear remap reads the unquantized coordinate");

    // Keys cubic with a = -0.75 has half-pixel weights [-3, 19, 19, -3] / 32.
    remapInto(impulse, output, mapX, mapY, Resampling::Cubic, Outside::Zero);
    check(std::abs(at(output, 0, 0) - 361.0f / 1024.0f) < 1e-6f &&
          std::abs(at(output, 2, 0) + 57.0f / 1024.0f) < 1e-6f,
          "Keys cubic half-pixel impulse and negative lobe");
    check(at(output, 1, 0) > at(output, 0, 0), "cubic remap reads the unquantized coordinate");

    Image single = Image::create({1, 1}, Depth::F32, 1);
    warpPerspectiveInto(impulse, single, translation(1.504, 1.5), Resampling::Linear, Outside::Zero);
    check(std::abs(at(single, 0, 0) - 0.252f) < 1e-6f, "perspective reads the unquantized coordinate");
    warpPerspectiveInto(impulse, single, translation(1.5, 1.5), Resampling::Cubic, Outside::Zero);
    check(std::abs(at(single, 0, 0) - 361.0f / 1024.0f) < 1e-6f, "cubic perspective half-pixel impulse");
}

// Lanczos reads its positions at a 1/32 of a pixel, rounded to the nearest, ties to even: halfway
// between two steps, it reads the even one. Not a number, or far beyond, reads beyond the image.
void lanczosPositionsAreRoundedToEven()
{
    std::mt19937 random(11);
    std::uniform_real_distribution<float> uniform(0.0f, 1.0f);
    const Image image = filled({24, 20}, 3, [&](int, int, int) { return uniform(random); });
    const float step = 1.0f / 32.0f;
    // Each pair: the position read, and the step it must give.
    const float read[][2] = {{8.0f + 1.5f * step, 8.0f + 2.0f * step},   // tie, to the even step 2
                             {8.0f + 2.5f * step, 8.0f + 2.0f * step},   // tie, to the even step 2
                             {8.0f + 0.5f * step, 8.0f},                  // tie, to the even step 0
                             {8.0f + 2.6f * step, 8.0f + 3.0f * step},   // nearest
                             {-0.5f * step, 0.0f},                        // a tie below zero, to zero
                             {-1.5f * step, -2.0f * step}};               // to the even step -2
    const int count = int(sizeof(read) / sizeof(read[0]));
    const auto sampled = [&](int column) {
        return filled({count, 1}, 1, [&](int x, int, int) { return read[x][column]; });
    };
    const Image mapY = filled({count, 1}, 1, [](int, int, int) { return 6.0f + 3.5f / 32.0f; });
    Image got = Image::create({count, 1}, Depth::F32, 3), wanted = Image::create({count, 1}, Depth::F32, 3);
    remapInto(image, got, sampled(0), mapY, Resampling::Lanczos4, Outside::LastPixel);
    remapInto(image, wanted, sampled(1), mapY, Resampling::Lanczos4, Outside::LastPixel);
    for (int x = 0; x < count; ++x)
        for (int c = 0; c < 3; ++c)
            check(at(got, x, 0, c) == at(wanted, x, 0, c), "a map position rounded to the nearest 1/32, ties to even");

    // The same rounding for a perspective position: a shift of 2.5/32 reads the step 2/32.
    Image shifted = Image::create({8, 6}, Depth::F32, 3), even = Image::create({8, 6}, Depth::F32, 3);
    warpPerspectiveInto(image, shifted, translation(4.0 + 2.5 / 32.0, 5.0), Resampling::Lanczos4, Outside::LastPixel);
    warpPerspectiveInto(image, even, translation(4.0 + 2.0 / 32.0, 5.0), Resampling::Lanczos4, Outside::LastPixel);
    for (int y = 0; y < 6; ++y)
        for (int v = 0; v < 8 * 3; ++v)
            check(shifted.row<float>(y)[v] == even.row<float>(y)[v], "a perspective position rounded to even");

    // Not a number reads beyond: zero there, or the last pixel. So does a position beyond any int.
    const Image beyond = filled({3, 1}, 1, [](int x, int, int) {
        return x == 0 ? std::nanf("") : x == 1 ? 1e30f : -1e30f;
    });
    const Image row = filled({3, 1}, 1, [](int, int, int) { return 5.0f; });
    Image out = Image::create({3, 1}, Depth::F32, 3);
    remapInto(image, out, beyond, row, Resampling::Lanczos4, Outside::Zero);
    for (int x = 0; x < 3; ++x)
        check(at(out, x, 0, 0) == 0.0f, "Lanczos reads zero beyond the image");
    remapInto(image, out, beyond, row, Resampling::Lanczos4, Outside::LastPixel);
    check(at(out, 1, 0, 2) == at(image, 23, 5, 2) && at(out, 2, 0, 2) == at(image, 0, 5, 2),
          "Lanczos reads the last pixel far beyond the image");
    Matrix33d away = translation(0.0, 0.0);
    away(2, 2) = 0.0; // every point sent to infinity reads at the origin
    Image origin = Image::create({2, 2}, Depth::F32, 3);
    warpPerspectiveInto(image, origin, away, Resampling::Lanczos4, Outside::LastPixel);
    check(origin.row<float>(1)[3 + 1] == at(image, 0, 0, 1), "a point at infinity reads at the origin");
}

double interpolationWeight(double distance, Resampling kernel)
{
    const double r = std::abs(distance);
    if (kernel == Resampling::Linear)
        return std::max(0.0, 1.0 - r);
    // Keys' two cubic polynomials with a = -3/4.
    if (r <= 1.0)
        return 1.0 - 2.25 * r * r + 1.25 * r * r * r;
    if (r >= 2.0)
        return 0.0;
    return -0.75 * (r - 1.0) * (r - 2.0) * (r - 2.0);
}

void projectiveOracle()
{
    const auto sample = [](int x, int y, int) {
        return float((x * 41 + y * 31 + x * y * 7) % 211) / 210.0f;
    };
    const Image source = filled({37, 29}, 1, sample);
    const Image mapX = filled({31, 25}, 1, [](int x, int y, int) {
        return float((.93 * x + .08 * y + 2.503) / (1.0 + .0013 * x - .0009 * y));
    });
    const Image mapY = filled({31, 25}, 1, [](int x, int y, int) {
        return float((-.07 * x + 1.04 * y + 1.217) / (1.0 + .0013 * x - .0009 * y));
    });
    Matrix33d mapping = Matrix33d::identity();
    mapping(0, 0) = .93; mapping(0, 1) = .08; mapping(0, 2) = 2.503;
    mapping(1, 0) = -.07; mapping(1, 1) = 1.04; mapping(1, 2) = 1.217;
    mapping(2, 0) = .0013; mapping(2, 1) = -.0009;
    for (Resampling kernel : {Resampling::Linear, Resampling::Cubic}) {
        Image warped = Image::create({31, 25}, Depth::F32, 1);
        Image remapped = Image::create({31, 25}, Depth::F32, 1);
        warpPerspectiveInto(source, warped, mapping, kernel, Outside::Zero);
        remapInto(source, remapped, mapX, mapY, kernel, Outside::Zero);
        const auto expected = [&](double sx, double sy) {
            double value = 0.0;
            for (int iy = std::max(0, int(std::floor(sy)) - 1); iy <= std::min(28, int(std::floor(sy)) + 2); ++iy)
                for (int ix = std::max(0, int(std::floor(sx)) - 1); ix <= std::min(36, int(std::floor(sx)) + 2); ++ix)
                    value += sample(ix, iy, 0) * interpolationWeight(sx - ix, kernel)
                             * interpolationWeight(sy - iy, kernel);
            return value;
        };
        double maxWarp = 0.0;
        double maxRemap = 0.0;
        for (int y = 0; y < 25; ++y) {
            for (int x = 0; x < 31; ++x) {
                const double w = 1.0 + .0013 * x - .0009 * y;
                const double sx = (.93 * x + .08 * y + 2.503) / w;
                const double sy = (-.07 * x + 1.04 * y + 1.217) / w;
                maxWarp = std::max(maxWarp, std::abs(at(warped, x, y) - expected(sx, sy)));
                maxRemap = std::max(maxRemap, std::abs(at(remapped, x, y) - expected(at(mapX, x, y), at(mapY, x, y))));
            }
        }
        const char *name = kernel == Resampling::Linear ? "linear" : "cubic";
        std::cout << "projective " << name << ' ' << maxWarp << ' ' << maxRemap << '\n';
        check(maxWarp < 1e-5 && maxRemap < 1e-5, "projective warp against the analytic kernel");
    }
}

void threadsDoNotChangeTheResult()
{
    std::mt19937 random(7);
    std::uniform_real_distribution<float> uniform(0.0f, 1.0f);
    const Image image = filled({301, 211}, 4, [&](int, int, int) { return uniform(random); });
    Matrix33d m = translation(3.3, -2.6);
    m(2, 0) = 1e-4;
    for (const Resampling resampling : all) {
        Image one = Image::create({290, 200}, Depth::F32, 4), many = Image::create({290, 200}, Depth::F32, 4);
        warpPerspectiveInto(image, one, m, resampling, Outside::Zero, 1);
        warpPerspectiveInto(image, many, m, resampling, Outside::Zero, 8);
        for (int y = 0; y < 200; ++y)
            for (int v = 0; v < 290 * 4; ++v)
                check(one.row<float>(y)[v] == many.row<float>(y)[v], "bit for bit");
    }
}

void refusals()
{
    const auto refused = [](const std::function<void()> &call) {
        try {
            call();
        } catch (const std::invalid_argument &) {
            return true;
        }
        return false;
    };
    const Image image = Image::create({4, 4}, Depth::F32, 3);
    Image out = Image::create({4, 4}, Depth::F32, 3), other = Image::create({4, 4}, Depth::F32, 1);
    const Image map = Image::create({4, 4}, Depth::F32, 1), small = Image::create({3, 4}, Depth::F32, 1);
    check(refused([&] { Image none; warpPerspectiveInto(image, none, Matrix33d::identity(), Resampling::Linear, Outside::Zero); }), "no output");
    check(refused([&] { warpPerspectiveInto(image, other, Matrix33d::identity(), Resampling::Linear, Outside::Zero); }), "other channels");
    check(refused([&] { remapInto(image, out, small, map, Resampling::Linear, Outside::Zero); }), "a map of another size");
    check(refused([&] { remapInto(image, out, image, map, Resampling::Linear, Outside::Zero); }), "a map of three channels");
    check(refused([&] {
        Image words = Image::create({4, 4}, Depth::U16, 3);
        warpPerspectiveInto(words, out, Matrix33d::identity(), Resampling::Linear, Outside::Zero);
    }), "another depth");
}

} // namespace

int main()
{
    try {
        wholePixelsComeBack();
        aFlatImageStaysFlatInside();
        betweenAndBeyond();
        fractionalImpulse();
        lanczosPositionsAreRoundedToEven();
        projectiveOracle();
        threadsDoNotChangeTheResult();
        refusals();
    } catch (const std::exception &error) {
        std::cerr << "FAILED: " << error.what() << '\n';
        return 1;
    }
    std::cout << "image warp: all passed\n";
    return 0;
}
