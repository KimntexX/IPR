#include "GesturePrompt.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>

namespace ipr::neural {
namespace {

constexpr std::size_t kView = kSegmentationInputSide;   // 1024
constexpr std::size_t kLow = kSegmentationMaskSide;     // 256
constexpr std::size_t kAnchorStride = kView / kLow;     // 4
constexpr int kPrecisionBits = 32 - 8 - 2;              // Pillow, 8-bit resampling

// Pillow resampling weights along one axis (Resample.c, precompute_coeffs).
struct Coefficients {
    std::size_t ksize = 0;
    std::vector<int> first;
    std::vector<int> count;
    std::vector<double> weights;  // ksize per output sample
};

template <class Filter>
Coefficients coefficients(std::size_t input, std::size_t output, double filterSupport, Filter filter)
{
    const double scale = static_cast<double>(input) / static_cast<double>(output);
    const double filterScale = scale < 1.0 ? 1.0 : scale;
    const double support = filterSupport * filterScale;
    Coefficients c;
    c.ksize = static_cast<std::size_t>(std::ceil(support)) * 2 + 1;
    c.first.resize(output);
    c.count.resize(output);
    c.weights.assign(output * c.ksize, 0.0);
    const double inverse = 1.0 / filterScale;
    for (std::size_t xx = 0; xx < output; ++xx) {
        const double center = (static_cast<double>(xx) + 0.5) * scale;
        int low = static_cast<int>(center - support + 0.5);
        if (low < 0) low = 0;
        int high = static_cast<int>(center + support + 0.5);
        if (high > static_cast<int>(input)) high = static_cast<int>(input);
        const int n = high - low;
        double* k = &c.weights[xx * c.ksize];
        double total = 0.0;
        for (int x = 0; x < n; ++x) {
            const double w = filter((x + low - center + 0.5) * inverse);
            k[x] = w;
            total += w;
        }
        for (int x = 0; x < n; ++x)
            if (total != 0.0) k[x] /= total;
        c.first[xx] = low;
        c.count[xx] = n;
    }
    return c;
}

double boxFilter(double x) { return x > -0.5 && x <= 0.5 ? 1.0 : 0.0; }
double bilinearFilter(double x)
{
    x = std::abs(x);
    return x < 1.0 ? 1.0 - x : 0.0;
}

std::vector<int> fixedPoint(const std::vector<double>& weights)
{
    std::vector<int> fixed(weights.size());
    constexpr double one = static_cast<double>(1 << kPrecisionBits);
    for (std::size_t i = 0; i < weights.size(); ++i)
        fixed[i] = weights[i] < 0 ? static_cast<int>(-0.5 + weights[i] * one)
                                  : static_cast<int>(0.5 + weights[i] * one);
    return fixed;
}

std::uint8_t clip8(int sum)
{
    if (sum < 0) return 0;
    return static_cast<std::uint8_t>(std::min(sum >> kPrecisionBits, 255));
}

bool positiveSize(std::size_t width, std::size_t height)
{
    return width && height && width <= std::numeric_limits<std::size_t>::max() / height;
}

// Pillow bilinear resampling of a float image (mode F), thresholded at zero:
// the horizontal pass stores floats, the vertical one sums in double.
std::vector<std::uint8_t> bilinearAboveZero(const std::vector<float>& values, std::size_t width,
                                            std::size_t height, std::size_t outWidth, std::size_t outHeight)
{
    std::vector<float> horizontal;
    const std::vector<float>* rows = &values;
    if (outWidth != width) {
        const auto c = coefficients(width, outWidth, 1.0, bilinearFilter);
        horizontal.resize(height * outWidth);
        for (std::size_t y = 0; y < height; ++y)
            for (std::size_t xx = 0; xx < outWidth; ++xx) {
                const double* k = &c.weights[xx * c.ksize];
                double sum = 0.0;
                for (int x = 0; x < c.count[xx]; ++x)
                    sum += static_cast<double>(values[y * width + static_cast<std::size_t>(x + c.first[xx])]) * k[x];
                horizontal[y * outWidth + xx] = static_cast<float>(sum);
            }
        rows = &horizontal;
    }
    std::vector<std::uint8_t> mask(outWidth * outHeight, 0);
    if (outHeight == height) {
        for (std::size_t i = 0; i < mask.size(); ++i) mask[i] = (*rows)[i] > 0.0f ? 255 : 0;
        return mask;
    }
    const auto c = coefficients(height, outHeight, 1.0, bilinearFilter);
    for (std::size_t yy = 0; yy < outHeight; ++yy) {
        const double* k = &c.weights[yy * c.ksize];
        for (std::size_t xx = 0; xx < outWidth; ++xx) {
            double sum = 0.0;
            for (int y = 0; y < c.count[yy]; ++y)
                sum += static_cast<double>((*rows)[static_cast<std::size_t>(y + c.first[yy]) * outWidth + xx]) * k[y];
            mask[yy * outWidth + xx] = static_cast<float>(sum) > 0.0f ? 255 : 0;
        }
    }
    return mask;
}

// numpy-compatible farthest-point choice of at most six samples among the
// eligible pixels of a 256 x 256 grid, starting nearest to their mean.
void farthestPoints(const std::vector<std::uint8_t>& eligible, bool positive, std::vector<Anchor>& anchors)
{
    std::vector<std::pair<std::int64_t, std::int64_t>> yx;  // row-major, as numpy.argwhere
    for (std::size_t y = 0; y < kLow; ++y)
        for (std::size_t x = 0; x < kLow; ++x)
            if (eligible[y * kLow + x]) yx.emplace_back(static_cast<std::int64_t>(y), static_cast<std::int64_t>(x));
    if (yx.empty()) return;
    const std::size_t step = std::max<std::size_t>(1, yx.size() / 4096);
    std::vector<std::pair<std::int64_t, std::int64_t>> samples;
    for (std::size_t i = 0; i < yx.size(); i += step) samples.push_back(yx[i]);
    double meanY = 0, meanX = 0;
    for (const auto& [y, x] : samples) {
        meanY += static_cast<double>(y);
        meanX += static_cast<double>(x);
    }
    meanY /= static_cast<double>(samples.size());
    meanX /= static_cast<double>(samples.size());
    std::size_t next = 0;
    double best = std::numeric_limits<double>::infinity();
    for (std::size_t i = 0; i < samples.size(); ++i) {
        const double dy = static_cast<double>(samples[i].first) - meanY;
        const double dx = static_cast<double>(samples[i].second) - meanX;
        const double d = dy * dy + dx * dx;
        if (d < best) {
            best = d;
            next = i;
        }
    }
    std::vector<double> distance(samples.size(), std::numeric_limits<double>::infinity());
    const std::size_t wanted = std::min<std::size_t>(6, samples.size());
    for (std::size_t n = 0; n < wanted; ++n) {
        const auto [cy, cx] = samples[next];
        const double stride = static_cast<double>(kAnchorStride);
        anchors.push_back({static_cast<float>(static_cast<double>(cx) * stride + 1.5),
                           static_cast<float>(static_cast<double>(cy) * stride + 1.5), positive});
        double farthest = -1.0;
        for (std::size_t i = 0; i < samples.size(); ++i) {
            const std::int64_t dy = samples[i].first - cy;
            const std::int64_t dx = samples[i].second - cx;
            distance[i] = std::min(distance[i], static_cast<double>(dy * dy + dx * dx));
            if (distance[i] > farthest) {
                farthest = distance[i];
                next = i;
            }
        }
    }
}

std::vector<std::uint8_t> invert(std::vector<std::uint8_t> mask)
{
    for (auto& v : mask) v = v ? 0 : 1;
    return mask;
}

bool inside(const Anchor& anchor, const PixelBox& box)
{
    return anchor.x >= static_cast<float>(box.left) && anchor.x < static_cast<float>(box.right)
        && anchor.y >= static_cast<float>(box.top) && anchor.y < static_cast<float>(box.bottom);
}

// Whether the box holds a point in pixels; a point that is not a number is nowhere.
bool shows(const PixelBox& box, double x, double y)
{
    return x >= static_cast<double>(box.left) && x < static_cast<double>(box.right)
        && y >= static_cast<double>(box.top) && y < static_cast<double>(box.bottom);
}

} // namespace

std::optional<PixelBox> maskBounds(const BinaryMask& mask)
{
    if (!positiveSize(mask.width, mask.height) || mask.values.size() != mask.width * mask.height)
        throw std::invalid_argument("Invalid mask");
    PixelBox box{mask.width, mask.height, 0, 0};
    bool any = false;
    for (std::size_t y = 0; y < mask.height; ++y)
        for (std::size_t x = 0; x < mask.width; ++x)
            if (mask.values[y * mask.width + x]) {
                any = true;
                box.left = std::min(box.left, x);
                box.top = std::min(box.top, y);
                box.right = std::max(box.right, x + 1);
                box.bottom = std::max(box.bottom, y + 1);
            }
    if (!any) return std::nullopt;
    return box;
}

std::optional<PixelBox> gestureArea(const BinaryMask& guide)
{
    const auto bounds = maskBounds(guide);
    if (!bounds) return std::nullopt;
    // Python round(): ties to even, the default rounding mode of nearbyint.
    const double longer = static_cast<double>(std::max(bounds->width(), bounds->height()));
    const auto margin = static_cast<std::size_t>(std::max(128.0, std::nearbyint(0.18 * longer)));
    return PixelBox{bounds->left > margin ? bounds->left - margin : 0, bounds->top > margin ? bounds->top - margin : 0,
                    std::min(guide.width, bounds->right + margin), std::min(guide.height, bounds->bottom + margin)};
}

std::optional<PixelBox> gestureArea(const BinaryMask& guide, const std::vector<Click>& clicks)
{
    auto area = gestureArea(guide);
    if (!area) return std::nullopt;
    constexpr double margin = 128.0;
    for (const auto& click : clicks) {
        const double x = static_cast<double>(click.x) * static_cast<double>(guide.width);
        const double y = static_cast<double>(click.y) * static_cast<double>(guide.height);
        const bool onPhoto = shows({0, 0, guide.width, guide.height}, x, y);
        if (!click.positive || !onPhoto || shows(*area, x, y)) continue;
        area->left = std::min(area->left, static_cast<std::size_t>(std::max(0.0, x - margin)));
        area->top = std::min(area->top, static_cast<std::size_t>(std::max(0.0, y - margin)));
        area->right = std::max(area->right, std::min(guide.width, static_cast<std::size_t>(x + margin) + 1));
        area->bottom = std::max(area->bottom, std::min(guide.height, static_cast<std::size_t>(y + margin) + 1));
    }
    return area;
}

std::vector<std::uint8_t> resizeBox8(const std::vector<std::uint8_t>& values, std::size_t width,
                                     std::size_t height, std::size_t channels, std::size_t outWidth,
                                     std::size_t outHeight)
{
    if (!positiveSize(width, height) || !positiveSize(outWidth, outHeight) || !channels
        || values.size() != width * height * channels)
        throw std::invalid_argument("Invalid image for resampling");
    if (outWidth == width && outHeight == height) return values;  // Image.resize returns a copy
    std::vector<std::uint8_t> horizontal;
    const std::vector<std::uint8_t>* rows = &values;
    std::size_t rowWidth = width;
    if (outWidth != width) {
        const auto c = coefficients(width, outWidth, 0.5, boxFilter);
        const auto k = fixedPoint(c.weights);
        horizontal.resize(height * outWidth * channels);
        for (std::size_t y = 0; y < height; ++y)
            for (std::size_t xx = 0; xx < outWidth; ++xx)
                for (std::size_t ch = 0; ch < channels; ++ch) {
                    int sum = 1 << (kPrecisionBits - 1);
                    for (int x = 0; x < c.count[xx]; ++x)
                        sum += values[(y * width + static_cast<std::size_t>(x + c.first[xx])) * channels + ch]
                            * k[xx * c.ksize + static_cast<std::size_t>(x)];
                    horizontal[(y * outWidth + xx) * channels + ch] = clip8(sum);
                }
        rows = &horizontal;
        rowWidth = outWidth;
    }
    if (outHeight == height) return *rows;
    const auto c = coefficients(height, outHeight, 0.5, boxFilter);
    const auto k = fixedPoint(c.weights);
    std::vector<std::uint8_t> out(outWidth * outHeight * channels);
    for (std::size_t yy = 0; yy < outHeight; ++yy)
        for (std::size_t xx = 0; xx < rowWidth; ++xx)
            for (std::size_t ch = 0; ch < channels; ++ch) {
                int sum = 1 << (kPrecisionBits - 1);
                for (int y = 0; y < c.count[yy]; ++y)
                    sum += (*rows)[(static_cast<std::size_t>(y + c.first[yy]) * rowWidth + xx) * channels + ch]
                        * k[yy * c.ksize + static_cast<std::size_t>(y)];
                out[(yy * outWidth + xx) * channels + ch] = clip8(sum);
            }
    return out;
}

std::vector<std::uint8_t> dilateSquare(const std::vector<std::uint8_t>& mask, std::size_t width,
                                       std::size_t height, std::size_t radius)
{
    if (!positiveSize(width, height) || mask.size() != width * height)
        throw std::invalid_argument("Invalid mask for dilation");
    std::vector<std::uint8_t> out(mask.size());
    for (std::size_t i = 0; i < mask.size(); ++i) out[i] = mask[i] ? 1 : 0;
    if (!radius) return out;
    // Separable maximum over [-r, r] on each axis, r capped at the size - 1.
    const std::size_t rx = std::min(radius, width - 1), ry = std::min(radius, height - 1);
    std::vector<std::uint8_t> pass(out.size());
    for (std::size_t y = 0; y < height; ++y)
        for (std::size_t x = 0; x < width; ++x) {
            const std::size_t low = x > rx ? x - rx : 0, high = std::min(width - 1, x + rx);
            std::uint8_t v = 0;
            for (std::size_t i = low; i <= high && !v; ++i) v = out[y * width + i];
            pass[y * width + x] = v;
        }
    for (std::size_t y = 0; y < height; ++y)
        for (std::size_t x = 0; x < width; ++x) {
            const std::size_t low = y > ry ? y - ry : 0, high = std::min(height - 1, y + ry);
            std::uint8_t v = 0;
            for (std::size_t i = low; i <= high && !v; ++i) v = pass[i * width + x];
            out[y * width + x] = v;
        }
    return out;
}

std::vector<Anchor> anchorPoints(const std::vector<std::uint8_t>& mask256)
{
    if (mask256.size() != kLow * kLow) throw std::invalid_argument("A 256 x 256 mask is required");
    // Inside: the mask eroded by 3; around: between 6 and 22 cells from it.
    const auto foreground = invert(dilateSquare(invert(mask256), kLow, kLow, 3));
    const auto near = dilateSquare(mask256, kLow, kLow, 6);
    const auto far = dilateSquare(mask256, kLow, kLow, 22);
    std::vector<std::uint8_t> background(kLow * kLow);
    for (std::size_t i = 0; i < background.size(); ++i) background[i] = far[i] && !near[i];
    std::vector<Anchor> anchors;
    farthestPoints(foreground, true, anchors);
    farthestPoints(background, false, anchors);
    return anchors;
}

std::vector<float> upsampleLogits(const std::vector<float>& logits)
{
    if (logits.size() != kLow * kLow) throw std::invalid_argument("A 256 x 256 logit map is required");
    std::vector<std::size_t> low(kView), offset(kView);
    std::vector<float> w0(kView), w1(kView);
    const float scale = static_cast<float>(kLow) / static_cast<float>(kView);
    for (std::size_t i = 0; i < kView; ++i) {
        float real = scale * (static_cast<float>(i) + 0.5f) - 0.5f;
        if (real < 0) real = 0;
        const auto index = static_cast<std::size_t>(real);
        const float lambda = std::min(std::max(real - static_cast<float>(index), 0.0f), 1.0f);
        low[i] = index;
        offset[i] = index < kLow - 1 ? 1 : 0;
        w0[i] = 1.0f - lambda;
        w1[i] = lambda;
    }
    std::vector<float> out(kView * kView);
    for (std::size_t y = 0; y < kView; ++y) {
        const float* a = &logits[low[y] * kLow];
        const float* b = a + offset[y] * kLow;
        for (std::size_t x = 0; x < kView; ++x) {
            const std::size_t i0 = low[x], i1 = low[x] + offset[x];
            float top = a[i0] * w0[x];
            top += a[i1] * w1[x];
            float bottom = b[i0] * w0[x];
            bottom += b[i1] * w1[x];
            float value = top * w0[y];
            value += bottom * w1[y];
            out[y * kView + x] = value;
        }
    }
    return out;
}

GesturePrompt gesturePrompt(const Rgb8Image& image, const BinaryMask& guide, const PixelBox& area,
                            GesturePromptKind kind)
{
    if (!positiveSize(image.width, image.height) || image.values.size() != image.width * image.height * 3
        || guide.width != image.width || guide.height != image.height
        || guide.values.size() != guide.width * guide.height)
        throw std::invalid_argument("The image and the gesture must have the same size");
    if (area.right > image.width || area.bottom > image.height || area.left >= area.right || area.top >= area.bottom)
        throw std::invalid_argument("The area must lie within the photo");
    const std::size_t w = area.width(), h = area.height();
    std::vector<std::uint8_t> rgb(w * h * 3), cover(w * h);
    bool any = false;
    for (std::size_t y = 0; y < h; ++y)
        for (std::size_t x = 0; x < w; ++x) {
            const std::size_t source = (area.top + y) * image.width + area.left + x;
            for (std::size_t c = 0; c < 3; ++c) rgb[(y * w + x) * 3 + c] = image.values[source * 3 + c];
            cover[y * w + x] = guide.values[source] ? 255 : 0;
            any |= guide.values[source] != 0;
        }
    if (!any) throw std::invalid_argument("The gesture is empty in this area");

    // Letterbox: the longer side becomes 1024 (Python round, ties to even).
    const double scale = static_cast<double>(kView) / static_cast<double>(std::max(w, h));
    const auto sw = static_cast<std::size_t>(std::max(1.0, std::nearbyint(static_cast<double>(w) * scale)));
    const auto sh = static_cast<std::size_t>(std::max(1.0, std::nearbyint(static_cast<double>(h) * scale)));
    const auto small = resizeBox8(rgb, w, h, 3, sw, sh);
    const auto smallCover = resizeBox8(cover, w, h, 1, sw, sh);
    const std::size_t lr = (kView - sw) / 2, tb = (kView - sh) / 2;

    GesturePrompt prompt;
    prompt.area = area;
    prompt.placement = {lr, tb, lr + sw, tb + sh};
    prompt.view.width = kView;
    prompt.view.height = kView;
    prompt.view.values.resize(kView * kView * 3);
    std::vector<std::uint8_t> stage(kView * kView, 0);
    for (std::size_t y = 0; y < kView; ++y) {
        const std::size_t sy = std::min(sh - 1, y < tb ? 0 : y - tb);  // edge padding
        for (std::size_t x = 0; x < kView; ++x) {
            const std::size_t sx = std::min(sw - 1, x < lr ? 0 : x - lr);
            for (std::size_t c = 0; c < 3; ++c)
                prompt.view.values[(y * kView + x) * 3 + c] = static_cast<float>(small[(sy * sw + sx) * 3 + c]) / 255.0f;
        }
    }
    for (std::size_t y = 0; y < sh; ++y)
        for (std::size_t x = 0; x < sw; ++x) stage[(tb + y) * kView + lr + x] = smallCover[y * sw + x];
    const auto coverage = resizeBox8(stage, kView, kView, 1, kLow, kLow);
    std::vector<float> coarse(kLow * kLow);
    std::vector<std::uint8_t> mask256(kLow * kLow);
    for (std::size_t i = 0; i < coarse.size(); ++i) {
        const float c = static_cast<float>(coverage[i]) / 255.0f;
        float logit = 8.0f * c;
        logit -= 4.0f;
        coarse[i] = logit;
        mask256[i] = logit > 0.0f;
    }

    const auto anchors = anchorPoints(mask256);
    std::vector<Anchor> chosen;
    if (kind == GesturePromptKind::Mask) {
        chosen = anchors;
        prompt.request.previousLogits = coarse;
    } else {
        for (const auto& a : anchors)
            if (a.positive && inside(a, prompt.placement)) chosen.push_back(a);
        if (chosen.empty()) throw std::invalid_argument("No anchor fits inside the gesture");
        for (const auto& a : anchorPoints(dilateSquare(mask256, kLow, kLow, 10)))
            if (!a.positive && inside(a, prompt.placement)) chosen.push_back(a);
        for (auto& v : coarse) v *= 0.25f;
        prompt.request.previousLogits = std::move(coarse);
        prompt.answer = GestureAnswer::FirstAlternative;
    }
    if (chosen.empty()) throw std::invalid_argument("No anchor for this gesture");
    for (const auto& a : chosen)
        prompt.request.clicks.push_back({a.x / static_cast<float>(kView), a.y / static_cast<float>(kView), a.positive});
    return prompt;
}

std::size_t addClicks(GesturePrompt& prompt, const std::vector<Click>& clicks, std::size_t width, std::size_t height)
{
    if (!prompt.area.width() || !prompt.area.height() || prompt.area.right > width || prompt.area.bottom > height)
        throw std::invalid_argument("The prompt does not match the photo");
    const auto along = [](double at, std::size_t from, std::size_t length, std::size_t placed, std::size_t placedLength) {
        return static_cast<float>((static_cast<double>(placed)
            + (at - static_cast<double>(from)) * static_cast<double>(placedLength) / static_cast<double>(length))
            / static_cast<double>(kView));
    };
    std::size_t outside = 0;
    for (const auto& click : clicks) {
        const double x = static_cast<double>(click.x) * static_cast<double>(width);
        const double y = static_cast<double>(click.y) * static_cast<double>(height);
        if (!shows(prompt.area, x, y)) {
            ++outside;
            continue;
        }
        prompt.request.clicks.push_back(
            {along(x, prompt.area.left, prompt.area.width(), prompt.placement.left, prompt.placement.width()),
             along(y, prompt.area.top, prompt.area.height(), prompt.placement.top, prompt.placement.height()),
             click.positive});
    }
    return outside;
}

BinaryMask gestureMask(const SegmentationResult& result, const GesturePrompt& prompt, const BinaryMask& guide)
{
    if (!result || result.candidates.size() != kSegmentationCandidates)
        throw std::invalid_argument("A successful answer with four candidates is required");
    if (!positiveSize(guide.width, guide.height) || guide.values.size() != guide.width * guide.height
        || prompt.area.right > guide.width || prompt.area.bottom > guide.height)
        throw std::invalid_argument("The gesture does not match the prompt");
    std::size_t kept = 1;
    if (prompt.answer == GestureAnswer::Dynamic) {
        kept = chooseCandidate(result.candidates, 2);   // single mask unless it is unstable
    } else if (prompt.answer == GestureAnswer::BestAlternative) {
        for (std::size_t i = 2; i < result.candidates.size(); ++i)
            if (result.candidates[i].predictedIoU > result.candidates[kept].predictedIoU) kept = i;
    }
    const auto up = upsampleLogits(result.candidates[kept].logits);
    const auto& p = prompt.placement;
    std::vector<float> placed(p.width() * p.height());
    for (std::size_t y = 0; y < p.height(); ++y)
        std::copy_n(&up[(p.top + y) * kView + p.left], p.width(), &placed[y * p.width()]);
    const auto local = bilinearAboveZero(placed, p.width(), p.height(), prompt.area.width(), prompt.area.height());
    BinaryMask mask{guide.width, guide.height, std::vector<std::uint8_t>(guide.values.size())};
    for (std::size_t i = 0; i < guide.values.size(); ++i) mask.values[i] = guide.values[i] ? 255 : 0;
    for (std::size_t y = 0; y < prompt.area.height(); ++y)
        std::copy_n(&local[y * prompt.area.width()], prompt.area.width(),
                    &mask.values[(prompt.area.top + y) * guide.width + prompt.area.left]);
    return mask;
}

} // namespace ipr::neural
