#ifndef IPR_PANORAMA_PANORAMAFILL_H
#define IPR_PANORAMA_PANORAMAFILL_H

#include "Image.h"

#include <functional>

// Completes the empty corners of a panorama from what the image shows elsewhere: on a pyramid,
// each missing pixel looks for a patch of the known image like its surroundings (the randomized
// correspondence search of Barnes et al.) and takes the mean of what those patches propose; the
// fine detail of the same places then comes back at whole resolution. Nothing is learned, and
// a known pixel is never changed. What comes out is invented: credible where the surroundings
// repeat, as in a sky, and only a guess elsewhere. Deterministic, whatever the threads.
namespace PanoramaFill {

enum class Outcome {
    Filled,
    NothingToFill,
    TooLittleKnown,  // not enough of the image to take patches from
    Cancelled
};

struct Options
{
    int workingSide = 4800;       // long side the search runs on, pixels
    int transitionPixels = 64;    // over which the real image's own texture hands over to the invented one
    double minimumKnown = 0.2;    // share of the image that must be known
};

struct Report
{
    Outcome outcome = Outcome::NothingToFill;
    double filledShare = 0.0;     // of the image's pixels
    int levels = 0;
};

// Where each filled pixel was taken from, when the search ran on the image itself and not on a
// reduction of it: what a larger version of the same image needs to be filled alike.
struct Places
{
    ipr::Image patch;     // S16 of two channels: the way to the pixel its detail comes from, (0, 0) on a known pixel
    ipr::Image mirror;    // the same: the way to the real pixel mirrored across the limit
    ipr::Image mirrored;  // F32 of one channel: the share of the mirrored texture, 0 without one
};

// image: F32 of three channels, linear, possibly signed, changed in place where known is 0.
// known: bytes of one channel of the same size, non-zero where the pixel is real.
Report fill(ipr::Image &image, const ipr::Image &known, const Options &options = {}, const std::function<bool()> &cancelled = {},
            const std::function<void(int done, int total)> &progress = {}, Places *places = nullptr);

// A part of an image, and the same part of its reduction.
struct Placement
{
    double cellsPerPixelX = 1.0, cellsPerPixelY = 1.0;  // the reduction
    ipr::Point2i origin;                                // of the part, in the whole image's pixels
    ipr::Point2i cellOrigin;                            // of its reduction, in the whole reduction's
};

// Fills the larger image as its reduction was filled: what the reduction shows, and the fine detail
// of the same places. reduced is the filled reduction, places what its fill gave. A missing pixel
// that the reduction knows on all sides is left to what the reduction shows there.
bool fillLarger(ipr::Image &image, const ipr::Image &known, const ipr::Image &reduced, const ipr::Image &reducedKnown,
                const Places &places, const Placement &placement);

} // namespace PanoramaFill

#endif // IPR_PANORAMA_PANORAMAFILL_H
