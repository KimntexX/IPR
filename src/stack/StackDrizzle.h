#ifndef IPR_STACK_STACKDRIZZLE_H
#define IPR_STACK_STACKDRIZZLE_H

#include "FrameSpool.h"
#include "RawDecoder.h"

#include <array>
#include <functional>
#include <memory>
#include <vector>

namespace StackDrizzle {

// Grid margins needed on both sides of each merged band for the seamless RGB fallback.
constexpr int blendContext = 6;

struct Statistics
{
    quint64 pixels = 0;
    quint64 contributed = 0; // pixels with non-zero CFA blend
    double coverage = 0;     // sum of the blend coefficients over the kept pixels
};

struct Source
{
    Source(const QString &path, const QString &mapPath) : file(path), geometry(mapPath) {}
    FrameSpool file;
    FrameSpool geometry;
    std::array<std::array<int, 2>, 2> channels{};
    std::vector<ipr::Vec2f> rowRanges; // min/max destination y for each source strip
    ipr::Size size;
    ipr::Size gridSpoolSize;
    ipr::Vec3d gains{1., 1., 1.};
};

quint64 scratchBytesNeeded(ipr::Size mosaic);

bool prepare(const RawDecoder::CameraMosaic &mosaic, const ipr::Matrix33d &referenceToFrame,
             const ipr::Image &localGrid, const ipr::Vec3d &gains, Source &source,
             quint64 &bytesWritten, const std::function<bool()> &cancelled);

// RGB and rejection weights use the same reference rectangle. 'kept' is inside that
// rectangle in image coordinates. The return value also reports an unreadable spool.
bool merge(const std::vector<std::unique_ptr<Source>> &sources, const std::vector<ipr::Image> &reject,
           const ipr::Recti &band, const ipr::Recti &kept, ipr::Image &rgb, Statistics &statistics,
           const std::function<bool()> &cancelled);

} // namespace StackDrizzle

#endif // IPR_STACK_STACKDRIZZLE_H
