#include "StackDrizzle.h"

#include "BayerDrizzle.h"
#include "Filters.h"
#include "Neighbourhood.h"
#include "Parallel.h"
#include "Pixels.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace StackDrizzle {
namespace {

constexpr int spacing = 16;
constexpr int mapRowsPerStrip = 7; // two node rows per colour, then one row of three validity flags
constexpr double dropSide = 0.8;
constexpr int feather = blendContext / 2;
constexpr float invalid = std::numeric_limits<float>::quiet_NaN();

ipr::Point2d project(const ipr::Matrix33d &matrix, ipr::Point2d p)
{
    const auto q = matrix * ipr::Vec3d(p.x, p.y, 1.0);
    return {q[0] / q[2], q[1] / q[2]};
}

ipr::Point2d displacement(const ipr::Image &grid, ipr::Size size, ipr::Point2d p)
{
    if (grid.empty()) return {};
    const double x = std::clamp((p.x + 0.5) * grid.width() / size.width - 0.5, 0.0, double(grid.width() - 1));
    const double y = std::clamp((p.y + 0.5) * grid.height() / size.height - 0.5, 0.0, double(grid.height() - 1));
    const int ix = int(x), iy = int(y);
    const auto *a = grid.row<ipr::Vec2f>(iy);
    const auto *b = grid.row<ipr::Vec2f>(std::min(iy + 1, grid.height() - 1));
    const int right = std::min(ix + 1, grid.width() - 1);
    const auto offset = (a[ix] * (1.0 - (x - ix)) + a[right] * (x - ix)) * (1.0 - (y - iy)) +
                        (b[ix] * (1.0 - (x - ix)) + b[right] * (x - ix)) * (y - iy);
    return {offset[0], offset[1]};
}

struct Registration
{
    const ipr::Matrix33d &referenceToFrame;
    ipr::Matrix33d frameToReference;
    const ipr::Image &localGrid;
    const CameraProfileEngine::LcpSampling &optical;
    ipr::Size size;

    ipr::Point2d correctedAt(ipr::Point2d p) const
    {
        return project(referenceToFrame, p + displacement(localGrid, size, p));
    }

    ipr::Point2d sensorAt(ipr::Point2d p, int channel) const
    {
        const auto corrected = correctedAt(p);
        return optical.sensorAt ? optical.sensorAt(corrected, channel) : corrected;
    }

    ipr::Vec3f forward(ipr::Point2d pixel, int channel) const
    {
        auto p = project(frameToReference, pixel);
        // Invert the composed inverse map (local warp, homography, lens and CA).
        for (int attempt = 0; attempt < 8; ++attempt) {
            if (!std::isfinite(p.x) || !std::isfinite(p.y) ||
                std::abs(p.x) > 4.0 * size.width || std::abs(p.y) > 4.0 * size.height)
                break;
            const auto mapped = sensorAt(p, channel);
            const auto error = pixel - mapped;
            if (std::hypot(error.x, error.y) <= 0.015) {
                const double gain = optical.gainAt ? optical.gainAt(correctedAt(p)) : 1.0;
                return {float(p.x), float(p.y), float(gain)};
            }
            const auto dx = sensorAt(p + ipr::Point2d(0.5, 0), channel) - mapped;
            const auto dy = sensorAt(p + ipr::Point2d(0, 0.5), channel) - mapped;
            const double determinant = dx.x * dy.y - dx.y * dy.x;
            if (!(std::abs(determinant) > 1e-6)) break;
            p.x += 0.5 * (error.x * dy.y - error.y * dy.x) / determinant;
            p.y += 0.5 * (error.y * dx.x - error.x * dx.y) / determinant;
        }
        return {invalid, invalid, invalid};
    }
};

ipr::Vec3f bilinear(const ipr::Vec3f &a, const ipr::Vec3f &b, const ipr::Vec3f &c,
                   const ipr::Vec3f &d, float x, float y)
{
    return (a * (1.f - x) + b * x) * (1.f - y) + (c * (1.f - x) + d * x) * y;
}

void prepareChannel(const Registration &registration, int channel, ipr::Image &map, ipr::Image &usable,
                    const std::function<bool()> &cancelled)
{
    const ipr::Size cells((registration.size.width - 1) / spacing + 1, (registration.size.height - 1) / spacing + 1);
    map = ipr::Image::create({cells.width + 1, cells.height + 1}, ipr::Depth::F32, 3);
    ipr::parallelRows(map.height(), [&](int first, int last) {
        for (int y = first; y < last; ++y) {
            if (cancelled && cancelled()) return;
            auto *row = map.mutableRow<ipr::Vec3f>(y);
            for (int x = 0; x < map.width(); ++x)
                row[x] = registration.forward({double(x * spacing), double(y * spacing)}, channel);
        }
    });
    if (cancelled && cancelled()) return;
    usable = ipr::Image::create(cells, ipr::Depth::U8, 1);
    ipr::parallelRows(cells.height, [&](int first, int last) {
        for (int y = first; y < last; ++y) {
            if (cancelled && cancelled()) return;
            auto *accepted = usable.mutableRow<unsigned char>(y);
            const auto *a = map.row<ipr::Vec3f>(y), *b = map.row<ipr::Vec3f>(y + 1);
            for (int x = 0; x < cells.width; ++x) {
                const auto p = bilinear(a[x], a[x + 1], b[x], b[x + 1], 0.5f, 0.5f);
                if (!std::isfinite(p[0]) || !std::isfinite(p[1])) {
                    accepted[x] = 0;
                    continue;
                }
                const auto observed = registration.sensorAt({p[0], p[1]}, channel);
                accepted[x] = std::hypot(observed.x - (x + 0.5) * spacing,
                                         observed.y - (y + 0.5) * spacing) <= 0.10;
            }
        }
    });
}

bool addSource(Source &source, const ipr::Image &reject, const ipr::Recti &band,
               ipr::Image &sum, ipr::Image &weights, const std::function<bool()> &cancelled)
{
    for (int block = 0; block < int(source.rowRanges.size()); ++block) {
        if (cancelled && cancelled()) return false;
        const auto range = source.rowRanges[size_t(block)];
        if (range[1] + 1 < band.y || range[0] - 1 >= band.y + band.height) continue;
        const int top = block * spacing, rows = std::min(spacing, source.size.height - top);
        ipr::Image mosaic;
        if (!source.file.read(source.size, ipr::Depth::F32, 1, top, rows, mosaic)) return false;
        ipr::Image grid;
        if (!source.geometry.read(source.gridSpoolSize, ipr::Depth::F32, 3,
                                  block * mapRowsPerStrip, mapRowsPerStrip, grid)) return false;
        std::array<const ipr::Vec3f *, 3> left{}, lower{};
        const auto *usable = grid.row<ipr::Vec3f>(mapRowsPerStrip - 1);
        for (size_t c = 0; c < left.size(); ++c) {
            left[c] = grid.row<ipr::Vec3f>(2 * int(c));
            lower[c] = grid.row<ipr::Vec3f>(2 * int(c) + 1);
        }
        for (int row = 0; row < rows; ++row) {
            const auto &channels = source.channels[size_t((top + row) & 1)];
            const auto *pixels = mosaic.row<float>(row);
            for (int col = 0; col < source.size.width; ++col) {
                const int cell = col / spacing;
                const size_t c = size_t(channels[size_t(col & 1)]);
                if (usable[cell][int(c)] == 0.f || !std::isfinite(pixels[col])) continue;
                const auto p = bilinear(left[c][cell], left[c][cell + 1], lower[c][cell], lower[c][cell + 1],
                                       float(col % spacing) / spacing, float(row) / spacing);
                const double x = double(p[0]) - band.x + 0.5, y = double(p[1]) - band.y + 0.5;
                if (!(x > -0.5 && x < band.width + 0.5 && y > -0.5 && y < band.height + 0.5)) continue;
                const auto horizontal = BayerDrizzle::footprint(x, dropSide);
                const auto vertical = BayerDrizzle::footprint(y, dropSide);
                const float value = pixels[col] * p[2] * float(source.gains[int(c)]);
                for (int j = 0; j < 2; ++j) {
                    const int oy = vertical.start + j;
                    if (oy < 0 || oy >= band.height || vertical.weights[size_t(j)] <= 0.0) continue;
                    auto *total = sum.mutableRow<ipr::Vec3f>(oy);
                    auto *weight = weights.mutableRow<ipr::Vec3f>(oy);
                    const float *keep = reject.empty() ? nullptr : reject.row<float>(oy);
                    for (int i = 0; i < 2; ++i) {
                        const int ox = horizontal.start + i;
                        if (ox < 0 || ox >= band.width) continue;
                        const float w = float(horizontal.weights[size_t(i)] * vertical.weights[size_t(j)]) *
                                        (keep ? keep[ox] : 1.f);
                        total[ox][int(c)] += value * w;
                        weight[ox][int(c)] += w;
                    }
                }
            }
        }
    }
    return true;
}

ipr::Image localMinimum(const ipr::Image &weight)
{
    ipr::Image horizontal = ipr::Image::create(weight.size(), ipr::Depth::F32, 1);
    ipr::Image out = ipr::Image::create(weight.size(), ipr::Depth::F32, 1);
    ipr::parallelRows(weight.height(), [&](int first, int last) {
        for (int y = first; y < last; ++y) {
            const auto *src = weight.row<float>(y);
            auto *dst = horizontal.mutableRow<float>(y);
            for (int x = 0; x < weight.width(); ++x)
                dst[x] = *std::min_element(src + std::max(0, x - feather), src + std::min(weight.width(), x + feather + 1));
        }
    });
    ipr::parallelRows(weight.height(), [&](int first, int last) {
        for (int y = first; y < last; ++y) {
            auto *dst = out.mutableRow<float>(y);
            std::copy_n(horizontal.row<float>(y), weight.width(), dst);
            for (int j = std::max(0, y - feather); j <= std::min(weight.height() - 1, y + feather); ++j) {
                const auto *src = horizontal.row<float>(j);
                for (int x = 0; x < weight.width(); ++x)
                    dst[x] = std::min(dst[x], src[x]);
            }
        }
    });
    return out;
}

} // namespace

quint64 scratchBytesNeeded(ipr::Size mosaic)
{
    if (mosaic.empty()) return 0;
    const quint64 strips = quint64((mosaic.height - 1) / spacing + 1);
    const quint64 columns = quint64((mosaic.width - 1) / spacing + 2);
    return sizeof(float) * (quint64(mosaic.width) * quint64(mosaic.height) + columns * strips * mapRowsPerStrip * 3);
}

bool prepare(const RawDecoder::CameraMosaic &mosaic, const ipr::Matrix33d &referenceToFrame,
             const ipr::Image &localGrid, const ipr::Vec3d &gains, Source &source,
             quint64 &bytesWritten, const std::function<bool()> &cancelled)
{
    if (mosaic.pixels.empty() || mosaic.pixels.depth() != ipr::Depth::F32 || mosaic.pixels.channels() != 1)
        return true;
    std::array<int, 3> count{};
    for (const auto &row : mosaic.channels)
        for (int channel : row) {
            if (channel < 0 || channel >= int(count.size())) return true;
            ++count[size_t(channel)];
        }
    if (count != std::array<int, 3>{1, 2, 1}) return true;
    bool invertible = false;
    const auto inverse = referenceToFrame.inv(&invertible);
    if (!invertible) return true;
    const Registration registration{referenceToFrame, inverse, localGrid, mosaic.optical, mosaic.pixels.size()};
    std::array<ipr::Image, 3> map, usable;
    for (int c = 0; c < 3; ++c) {
        prepareChannel(registration, c, map[size_t(c)], usable[size_t(c)], cancelled);
        if (cancelled && cancelled()) return false;
    }
    const float infinity = std::numeric_limits<float>::infinity();
    source.rowRanges.resize(size_t(usable.front().height()), ipr::Vec2f(infinity, -infinity));
    source.gridSpoolSize = {map.front().width(), int(source.rowRanges.size()) * mapRowsPerStrip};
    ipr::Image packed = ipr::Image::create(source.gridSpoolSize, ipr::Depth::F32, 3);
    for (int y = 0; y < int(source.rowRanges.size()); ++y) {
        if (cancelled && cancelled()) return false;
        auto &range = source.rowRanges[size_t(y)];
        auto *flags = packed.mutableRow<ipr::Vec3f>(y * mapRowsPerStrip + mapRowsPerStrip - 1);
        flags[source.gridSpoolSize.width - 1] = {0.f, 0.f, 0.f};
        for (size_t c = 0; c < map.size(); ++c) {
            const auto *accepted = usable[c].row<unsigned char>(y);
            const auto *a = map[c].row<ipr::Vec3f>(y), *b = map[c].row<ipr::Vec3f>(y + 1);
            std::copy_n(a, map[c].width(), packed.mutableRow<ipr::Vec3f>(y * mapRowsPerStrip + 2 * int(c)));
            std::copy_n(b, map[c].width(), packed.mutableRow<ipr::Vec3f>(y * mapRowsPerStrip + 2 * int(c) + 1));
            for (int x = 0; x < usable[c].width(); ++x) {
                flags[x][int(c)] = float(accepted[x]);
                if (!accepted[x]) continue;
                range[0] = std::min({range[0], a[x][1], a[x + 1][1], b[x][1], b[x + 1][1]});
                range[1] = std::max({range[1], a[x][1], a[x + 1][1], b[x][1], b[x + 1][1]});
            }
        }
    }
    source.channels = mosaic.channels;
    source.size = mosaic.pixels.size();
    source.gains = gains;
    return source.file.write(mosaic.pixels, bytesWritten, cancelled) && source.geometry.write(packed, bytesWritten, cancelled);
}

bool merge(const std::vector<std::unique_ptr<Source>> &sources, const std::vector<ipr::Image> &reject,
           const ipr::Recti &band, const ipr::Recti &kept, ipr::Image &rgb, Statistics &statistics,
           const std::function<bool()> &cancelled)
{
    statistics.pixels += quint64(kept.area());
    if (std::none_of(sources.begin(), sources.end(), [](const auto &s) { return s && !s->size.empty(); }))
        return true;
    ipr::Image sums = ipr::filled(band.size(), ipr::Depth::F32, 3, 0.);
    ipr::Image weights = ipr::filled(band.size(), ipr::Depth::F32, 3, 0.);
    const ipr::Image unitWeights;
    for (size_t i = 0; i < sources.size(); ++i)
        if (sources[i] && !sources[i]->size.empty()) {
            const auto &keep = reject.empty() ? unitWeights : reject[i];
            if (!addSource(*sources[i], keep, band, sums, weights, cancelled)) return false;
        }

    ipr::Image confidence = ipr::Image::create(band.size(), ipr::Depth::F32, 1);
    const float expected = std::max(0.5f, float(sources.size()) * 0.25f);
    ipr::parallelRows(band.height, [&](int first, int last) {
        for (int y = first; y < last; ++y) {
            const auto *received = weights.row<ipr::Vec3f>(y);
            auto *out = confidence.mutableRow<float>(y);
            for (int x = 0; x < band.width; ++x) {
                const auto &w = received[x];
                const float share = std::min({w[0], 0.5f * w[1], w[2]}) / expected;
                const float t = std::clamp((share - 0.05f) / 0.55f, 0.f, 1.f);
                out[x] = t * t * (3.f - 2.f * t);
            }
        }
    });
    // The eroded confidence is zero around each hole before it is feathered.
    // Consequently no channel is reconstructed where its sample weight is zero.
    const auto fade = ipr::boxMean(localMinimum(confidence), {2 * feather + 1, 2 * feather + 1}, ipr::BlurBorder::LastPixel);
    const auto part = kept - band.tl();
    for (int y = part.y; y < part.y + part.height; ++y) {
        if (cancelled && cancelled()) return false;
        auto *out = rgb.mutableRow<ipr::Vec3f>(y);
        const auto *total = sums.row<ipr::Vec3f>(y), *w = weights.row<ipr::Vec3f>(y);
        const auto *alpha = fade.row<float>(y), *support = confidence.row<float>(y);
        for (int x = part.x; x < part.x + part.width; ++x) {
            const float blend = std::min(alpha[x], support[x]);
            if (!(blend > 0.f)) continue;
            const ipr::Vec3f sample(total[x][0] / w[x][0], total[x][1] / w[x][1], total[x][2] / w[x][2]);
            out[x] = out[x] * (1.f - blend) + sample * blend;
            ++statistics.contributed;
            statistics.coverage += blend;
        }
    }
    return true;
}

} // namespace StackDrizzle
