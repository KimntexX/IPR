#ifndef IPR_STACK_BAYERDRIZZLE_H
#define IPR_STACK_BAYERDRIZZLE_H

#include "Image.h"

#include <QString>

#include <array>
#include <optional>
#include <vector>

// Bayer drizzle (#76): the CFA samples of registered frames dropped onto a reference grid, at its
// size or twice it, each as a square of `pixfrac` of an input pixel, so that every output site
// gathers real red, green and blue samples from the sub-pixel shifts between frames instead of
// interpolated ones. The C++ port of Codex's tests/bayer_drizzle.py, checked against
// tests/fixtures/bayer-drizzle-parity-v1.json. Accumulation only: registration, frame weights
// and the development of the result are the stacking's.
namespace BayerDrizzle {

enum class Pattern { RGGB, BGGR, GRBG, GBRG };

struct Footprint
{
    int start;
    std::array<double, 3> weights;
};

// Square drop projected on one axis. The caller clips the three cells to its band.
Footprint footprint(double center, double side);

struct Frame
{
    const ipr::Image *mosaic = nullptr;   // one channel, linear CFA values (U8, U16, S16, S32, F32 or F64)
    // Frame to reference, acting on pixel centres (x + 0.5, y + 0.5) in pixel boundary coordinates.
    std::array<std::array<double, 3>, 3> transform{{{1, 0, 0}, {0, 1, 0}, {0, 0, 1}}};
    double weight = 1.0;                  // the frame's quality; zero leaves it out
    const ipr::Image *valid = nullptr;    // optional U8 mask of the mosaic, zero: sample left out
};

struct Result
{
    ipr::Image rgb;       // F64, three channels: the weighted mean, zero where nothing fell
    ipr::Image weights;   // F64, three channels: the weight each output channel received
};

// nullopt with a reason for frames of different sizes or types, a scale other than 1 or 2, a
// pixfrac outside (0, 1], a non-finite value, a transform or weight, or a mask of another size.
std::optional<Result> accumulate(const std::vector<Frame> &frames, Pattern pattern, ipr::Size reference, int scale,
                                 double pixfrac, QString *reason);

} // namespace BayerDrizzle

#endif // IPR_STACK_BAYERDRIZZLE_H
