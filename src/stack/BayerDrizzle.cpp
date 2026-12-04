#include "BayerDrizzle.h"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace BayerDrizzle {
namespace {

bool refuse(QString *reason, const QString &why)
{
    if (reason) *reason = why;
    return false;
}

double sample(const ipr::Image &mosaic, int x, int y)
{
    switch (mosaic.depth()) {
    case ipr::Depth::U8: return double(mosaic.row<std::uint8_t>(y)[x]);
    case ipr::Depth::U16: return double(mosaic.row<std::uint16_t>(y)[x]);
    case ipr::Depth::S16: return double(mosaic.row<std::int16_t>(y)[x]);
    case ipr::Depth::S32: return double(mosaic.row<std::int32_t>(y)[x]);
    case ipr::Depth::F32: return double(mosaic.row<float>(y)[x]);
    case ipr::Depth::F64: return mosaic.row<double>(y)[x];
    default: return std::nan("");
    }
}

// The channel (0 red, 1 green, 2 blue) of the site at row parity r and column parity c.
int channelOf(Pattern pattern, int r, int c)
{
    static constexpr int colours[4][2][2] = {
        {{0, 1}, {1, 2}},   // RGGB
        {{2, 1}, {1, 0}},   // BGGR
        {{1, 0}, {2, 1}},   // GRBG
        {{1, 2}, {0, 1}},   // GBRG
    };
    return colours[int(pattern)][r][c];
}

bool validInput(const std::vector<Frame> &frames, ipr::Size reference, int scale, double pixfrac, QString *reason)
{
    if (frames.empty() || !frames.front().mosaic)
        return refuse(reason, QStringLiteral("one transform per frame and a mosaic required"));
    if ((scale != 1 && scale != 2) || !std::isfinite(pixfrac) || !(pixfrac > 0.0 && pixfrac <= 1.0) || reference.empty())
        return refuse(reason, QStringLiteral("invalid reference dimensions, scale or drop size"));
    const ipr::Image &first = *frames.front().mosaic;
    for (const Frame &frame : frames) {
        if (!frame.mosaic || frame.mosaic->empty() || frame.mosaic->channels() != 1 ||
            frame.mosaic->size() != first.size() || frame.mosaic->depth() != first.depth())
            return refuse(reason, QStringLiteral("expected equally sized linear CFA mosaics"));
        for (const auto &row : frame.transform)
            for (double value : row)
                if (!std::isfinite(value))
                    return refuse(reason, QStringLiteral("expected finite 3 x 3 homographies"));
        if (!std::isfinite(frame.weight) || frame.weight < 0.0 ||
            (frame.valid && (frame.valid->size() != first.size() || frame.valid->depth() != ipr::Depth::U8 ||
                             frame.valid->channels() != 1)))
            return refuse(reason, QStringLiteral("invalid frame weights or sample masks"));
        for (int y = 0; y < first.height(); ++y)
            for (int x = 0; x < first.width(); ++x)
                if (!std::isfinite(sample(*frame.mosaic, x, y)))
                    return refuse(reason, QStringLiteral("expected finite CFA values"));
    }
    return true;
}

} // namespace

Footprint footprint(double center, double side)
{
    const double radius = side / 2.0;
    const int first = int(std::floor(center - radius));
    Footprint box{first, {}};
    for (int i = 0; i < 3; ++i) {
        const double left = first + i;
        const double overlap = std::min(left + 1.0, center + radius) - std::max(left, center - radius);
        box.weights[size_t(i)] = std::max(0.0, overlap) / side;
    }
    return box;
}

std::optional<Result> accumulate(const std::vector<Frame> &frames, Pattern pattern, ipr::Size reference, int scale,
                                 double pixfrac, QString *reason)
{
    if (!validInput(frames, reference, scale, pixfrac, reason))
        return std::nullopt;
    const int width = scale * reference.width, height = scale * reference.height;
    Result result{ipr::Image::create({width, height}, ipr::Depth::F64, 3), ipr::Image::create({width, height}, ipr::Depth::F64, 3)};
    for (int y = 0; y < height; ++y) {
        std::fill_n(result.rgb.mutableRow<double>(y), size_t(width) * 3, 0.0);
        std::fill_n(result.weights.mutableRow<double>(y), size_t(width) * 3, 0.0);
    }
    const double side = scale * pixfrac;
    const double radius = side / 2.0;
    for (const Frame &frame : frames) {
        if (frame.weight == 0.0)
            continue;
        const auto &h = frame.transform;
        const ipr::Image &mosaic = *frame.mosaic;
        for (int row = 0; row < mosaic.height(); ++row) {
            const std::uint8_t *valid = frame.valid ? frame.valid->row<std::uint8_t>(row) : nullptr;
            const double y = row + 0.5;
            for (int column = 0; column < mosaic.width(); ++column) {
                if (valid && !valid[column])
                    continue;
                const double x = column + 0.5;
                const double denominator = h[2][0] * x + h[2][1] * y + h[2][2];
                const double cx = scale * (h[0][0] * x + h[0][1] * y + h[0][2]) / denominator;
                const double cy = scale * (h[1][0] * x + h[1][1] * y + h[1][2]) / denominator;
                if (!(cx > -radius && cx < width + radius && cy > -radius && cy < height + radius))
                    continue;   // also a centre sent to infinity or NaN
                const double value = sample(mosaic, column, row);
                const int channel = channelOf(pattern, row % 2, column % 2);
                const auto horizontal = footprint(cx, side);
                const auto vertical = footprint(cy, side);
                // A drop of side <= 2 touches at most three output cells per axis.
                for (int dy = 0; dy < 3; ++dy) {
                    const int iy = vertical.start + dy;
                    const double wy = vertical.weights[size_t(dy)];
                    if (iy < 0 || iy >= height || !(wy > 0.0))
                        continue;
                    double *sums = result.rgb.mutableRow<double>(int(iy));
                    double *weights = result.weights.mutableRow<double>(int(iy));
                    for (int dx = 0; dx < 3; ++dx) {
                        const int ix = horizontal.start + dx;
                        const double wx = horizontal.weights[size_t(dx)];
                        if (ix < 0 || ix >= width || !(wx > 0.0))
                            continue;
                        const double weight = wx * wy * frame.weight;
                        sums[ix * 3 + channel] += weight * value;
                        weights[ix * 3 + channel] += weight;
                    }
                }
            }
        }
    }
    for (int y = 0; y < height; ++y) {
        double *sums = result.rgb.mutableRow<double>(y);
        const double *weights = result.weights.row<double>(y);
        for (int i = 0; i < width * 3; ++i) {
            if (!std::isfinite(sums[i]) || !std::isfinite(weights[i])) {
                if (reason) *reason = QStringLiteral("accumulation exceeds the double range");
                return std::nullopt;
            }
            sums[i] = weights[i] > 0.0 ? sums[i] / weights[i] : 0.0;
        }
    }
    return result;
}

} // namespace BayerDrizzle
