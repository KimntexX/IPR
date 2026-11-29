#include "GuideRefinement.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <utility>

namespace GuideRefinement {
namespace {

constexpr int radius = 12;
constexpr float margin = 0.10f;
constexpr float infinity = std::numeric_limits<float>::infinity();
using Byte = std::uint8_t;
using Poll = std::function<bool()>;

struct Rect
{
    int left;
    int top;
    int right;
    int bottom;

    int width() const { return right - left; }
    int height() const { return bottom - top; }
    bool empty() const { return width() <= 0 || height() <= 0; }
    int index(int x, int y) const { return (y - top) * width() + x - left; }
};

Rect grow(Rect rect, int n, const Input &input)
{
    return {std::max(0, rect.left - n), std::max(0, rect.top - n),
            std::min(input.width, rect.right + n), std::min(input.height, rect.bottom + n)};
}

bool stop(const Poll &poll)
{
    return poll && poll();
}

bool findBoundary(const Input &input, Rect &bounds, const Poll &poll)
{
    for (int y = 0; y < input.height; ++y) {
        if (stop(poll))
            return false;
        const auto row = input.guide + y * input.width;
        for (int x = 0; x < input.width; ++x) {
            if (row[x] > 1)
                return false;
            const bool right = x + 1 < input.width && row[x] != row[x + 1];
            const bool below = y + 1 < input.height && row[x] != row[x + input.width];
            if (right || below) {
                bounds.left = std::min(bounds.left, x);
                bounds.top = std::min(bounds.top, y);
                bounds.right = std::max(bounds.right, x + 1 + int(right));
                bounds.bottom = std::max(bounds.bottom, y + 1 + int(below));
            }
        }
    }
    return true;
}

struct Band
{
    Rect rect;
    std::vector<int> ids;
    std::vector<int> pixels;
};

bool makeBand(const Input &input, Band &band, const Poll &poll)
{
    const Rect rect = band.rect;
    const int width = rect.width();
    const int height = rect.height();
    // A square window is mixed iff its separable min and max differ.
    std::vector<Byte> horizontal(static_cast<std::size_t>(width) * height);
    for (int y = 0; y < height; ++y) {
        if (stop(poll))
            return false;
        const auto row = input.guide + (rect.top + y) * input.width + rect.left;
        int sum = 0;
        for (int x = 0; x < std::min(width, radius + 1); ++x)
            sum += row[x];
        for (int x = 0; x < width; ++x) {
            const int count = std::min(width - 1, x + radius) - std::max(0, x - radius) + 1;
            horizontal[y * width + x] = Byte((sum > 0 ? 1 : 0) | (sum < count ? 2 : 0));
            if (x >= radius)
                sum -= row[x - radius];
            if (x + radius + 1 < width)
                sum += row[x + radius + 1];
        }
    }
    band.ids.assign(horizontal.size(), -1);
    std::vector<int> foreground(width), background(width);
    const auto accumulate = [&](int row, int direction) {
        for (int x = 0; x < width; ++x) {
            auto flags = horizontal[row * width + x];
            foreground[x] += direction * (flags & 1);
            background[x] += direction * (flags >> 1);
        }
    };
    for (int y = 0; y < std::min(height, radius + 1); ++y)
        accumulate(y, 1);
    for (int y = 0; y < height; ++y) {
        if (stop(poll))
            return false;
        const int first = (rect.top + y) * input.width + rect.left;
        for (int x = 0; x < width; ++x) {
            if (foreground[x] && background[x]) {
                band.ids[y * width + x] = static_cast<int>(band.pixels.size());
                band.pixels.push_back(first + x);
            }
        }
        if (y >= radius)
            accumulate(y - radius, -1);
        if (y + radius + 1 < height)
            accumulate(y + radius + 1, 1);
    }
    return true;
}

// Three fractional box passes per axis reproduce the fixed sigma 1.5 RGB8
// filter used by the reference bench. The outer taps extend each pass by 2 px.
// For variance 0.75 per pass the fractional box radius is 1 + 1/26.
bool filteredRgb(const Input &input, Rect region, std::vector<Byte> &pixels, const Poll &poll)
{
    constexpr std::uint32_t scale = 1u << 24;
    constexpr auto inner = static_cast<std::uint32_t>(scale / (2.0f * (1.0f + 1.0f / 26.0f) + 1.0f));
    constexpr auto outer = (scale - 3 * inner) / 2;
    const int width = region.width();
    const int height = region.height();
    const auto stride = 3 * static_cast<std::size_t>(width);
    pixels.resize(stride * height);
    std::vector<Byte> temp(pixels.size());
    for (int y = 0; y < height; ++y)
        std::copy_n(input.rgb + 3 * static_cast<std::size_t>((region.top + y) * input.width + region.left),
                    stride, pixels.data() + y * stride);
    for (bool horizontal : {true, false}) {
        for (int pass = 0; pass < 3; ++pass) {
            for (int y = 0; y < height; ++y) {
                if (stop(poll))
                    return false;
                std::array<std::size_t, 5> row;
                for (int d = -2; d <= 2; ++d)
                    row[d + 2] = std::clamp(y + (horizontal ? 0 : d), 0, height - 1) * stride;
                for (int x = 0; x < width; ++x) {
                    std::array<std::size_t, 5> at;
                    for (int d = -2; d <= 2; ++d)
                        at[d + 2] = row[d + 2] + 3 * std::clamp(x + (horizontal ? d : 0), 0, width - 1);
                    for (int c = 0; c < 3; ++c) {
                        const auto sum = inner * (pixels[at[1] + c] + pixels[at[2] + c] + pixels[at[3] + c])
                            + outer * (pixels[at[0] + c] + pixels[at[4] + c]);
                        temp[at[2] + c] = static_cast<Byte>((sum + scale / 2) / scale);
                    }
                }
            }
            pixels.swap(temp);
        }
    }
    return true;
}

struct Node
{
    std::array<int, 4> neighbours = {-1, -1, -1, -1};
    std::array<float, 4> costs{};
};

using Distances = std::array<float, 2>;

template<class RgbAt>
bool classify(const Input &input, const Band &band, RgbAt rgbAt,
              std::vector<Byte> &labels, const Poll &poll)
{
    const auto count = band.pixels.size();
    std::vector<Node> nodes(count);
    std::vector<Distances> distances(count, {infinity, infinity}), next(count);
    constexpr std::array<int, 4> dx{0, 0, -1, 1}, dy{-1, 1, 0, 0};
    for (std::size_t i = 0; i < count; ++i) {
        if ((i % 4096 == 0) && stop(poll))
            return false;
        const int pixel = band.pixels[i];
        const int x = pixel % input.width, y = pixel / input.width;
        const auto source = rgbAt(x, y);
        for (int k = 0; k < 4; ++k) {
            const int xx = x + dx[k], yy = y + dy[k];
            if (xx < 0 || xx >= input.width || yy < 0 || yy >= input.height)
                continue;
            const auto other = rgbAt(xx, yy);
            int squared = 0;
            for (int c = 0; c < 3; ++c) {
                const int delta = source[c] - other[c];
                squared += delta * delta;
            }
            const float cost = 1.0f + std::min((static_cast<float>(squared) / 3.0f) / 144.0f, 20.0f);
            const Rect rect = band.rect;
            const int neighbour = (xx >= rect.left && xx < rect.right && yy >= rect.top && yy < rect.bottom)
                ? band.ids[rect.index(xx, yy)] : -1;
            if (neighbour >= 0) {
                nodes[i].neighbours[k] = neighbour;
                nodes[i].costs[k] = cost;
            } else {
                auto &anchor = distances[i][input.guide[yy * input.width + xx]];
                anchor = std::min(anchor, cost);
            }
        }
    }
    // Keep the reference's bounded synchronous relaxation. Paths longer than
    // this pixel-hop budget must not influence the output.
    for (int step = 0; step < 3 * radius; ++step) {
        bool changed = false;
        for (std::size_t i = 0; i < count; ++i) {
            if ((i % 4096 == 0) && stop(poll))
                return false;
            auto best = distances[i];
            const auto &node = nodes[i];
            for (int k = 0; k < 4; ++k) {
                if (node.neighbours[k] >= 0) {
                    const auto &prior = distances[node.neighbours[k]];
                    best[0] = std::min(best[0], prior[0] + node.costs[k]);
                    best[1] = std::min(best[1], prior[1] + node.costs[k]);
                }
            }
            changed |= best != distances[i];
            next[i] = best;
        }
        distances.swap(next);
        if (!changed)
            break;
    }
    labels.resize(count);
    for (std::size_t i = 0; i < count; ++i) {
        const auto [bg, fg] = distances[i];
        const float advantage = std::isfinite(bg) && std::isfinite(fg) ? (bg - fg) / (bg + fg) : 0.0f;
        labels[i] = std::abs(advantage) > margin ? Byte(advantage > 0.0f) : input.guide[band.pixels[i]];
    }
    return true;
}

} // namespace

Result refine(const Input &input, const Poll &cancelled)
{
    constexpr int limit = std::numeric_limits<int>::max() - 32;
    if (!input.rgb || !input.guide || input.width <= 0 || input.height <= 0 ||
        input.width > limit / input.height)
        return {};
    const auto pixels = static_cast<std::size_t>(input.width * input.height);
    if (pixels > std::numeric_limits<std::size_t>::max() / 3 ||
        input.guideBytes != pixels || input.rgbBytes != pixels * 3)
        return {};
    Rect bounds{input.width, input.height, 0, 0};
    bool aborted = false;
    const auto poll = [&] { return aborted || (aborted = stop(cancelled)); };
    if (!findBoundary(input, bounds, poll))
        return {aborted ? Status::Cancelled : Status::InvalidInput, {}};
    std::vector<Byte> result(input.guide, input.guide + pixels);
    if (bounds.empty())
        return {Status::Completed, std::move(result)};

    Band band{grow(bounds, radius, input), {}, {}};
    if (!makeBand(input, band, poll))
        return {Status::Cancelled, {}};
    std::vector<Byte> original, filtered, softened;
    const auto nativeAt = [&](int x, int y) { return input.rgb + 3 * static_cast<std::size_t>(y * input.width + x); };
    if (!classify(input, band, nativeAt, original, poll))
        return {Status::Cancelled, {}};
    const Rect region = grow(band.rect, 7, input); // one anchor pixel, plus six pixels of filter support
    if (!filteredRgb(input, region, filtered, poll))
        return {Status::Cancelled, {}};
    const auto filteredAt = [&](int x, int y) {
        return filtered.data() + 3 * static_cast<std::size_t>(region.index(x, y));
    };
    if (!classify(input, band, filteredAt, softened, poll) || poll())
        return {Status::Cancelled, {}};
    for (std::size_t i = 0; i < band.pixels.size(); ++i) {
        if (original[i] == softened[i])
            result[band.pixels[i]] = original[i];
    }
    return {Status::Completed, std::move(result)};
}

} // namespace GuideRefinement
