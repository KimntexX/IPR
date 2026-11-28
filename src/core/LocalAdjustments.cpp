#include "LocalAdjustments.h"

#include "ImageMath.h"
#include "WorkingColorSpace.h"

#include "Warp.h"
#include "Pixels.h"
#include "Parallel.h"


#include <algorithm>
#include <cmath>
#include <limits>

namespace LocalAdjustments {
namespace {

constexpr int largestMaskCount = 64;
constexpr int largestShapeCount = 64;
constexpr int largestStrokeCount = 4096;
constexpr int largestPointCount = 65536;
constexpr int largestClickCount = 64;

// In the sliders' units; the modules bound the sums with the global values.
constexpr std::array<float, LocalValues::ParameterCount> valueLimit{
    5.0f,    // Exposure
    100.0f,  // Contrast
    5000.0f, // Temperature
    150.0f,  // Tint
    100.0f, 100.0f,                  // Saturation, Vibrance
    100.0f, 100.0f, 100.0f, 100.0f,  // Shadows, Blacks, Highlights, Whites
    100.0f, 100.0f, 100.0f,          // Texture, Clarity, Dehaze
    100.0f, 100.0f,                  // DenoiseLuminance, DenoiseChrominance
    200.0f                           // Sharpening
};

bool finite(const ipr::Point2f &point)
{
    return std::isfinite(point.x) && std::isfinite(point.y);
}

float fadeInside(float position, float feather)
{
    // 1 up to 1 - feather, falling to 0 at 1.
    return feather <= 0.0f ? (position <= 1.0f ? 1.0f : 0.0f)
                           : 1.0f - ImageMath::smoothStep(1.0f - feather, 1.0f, position);
}

ipr::Point2f pixelOf(const ipr::Point2f &point, const ipr::Size &canvas)
{
    return {point.x * float(canvas.width) - 0.5f, point.y * float(canvas.height) - 0.5f};
}

void paintLinear(const Shape &shape, ipr::Image &out)
{
    const ipr::Point2f from = pixelOf(shape.start, out.size()), to = pixelOf(shape.end, out.size());
    const ipr::Point2f axis = to - from;
    const float lengthSquared = axis.dot(axis);
    ipr::parallelRows(out.height(), [&](int first, int last) {
        for (int y = first; y < last; ++y) {
            float *row = out.mutableRow<float>(y);
            for (int x = 0; x < out.width(); ++x) {
                if (lengthSquared <= 0.0f) {
                    // No length: a sharp edge at the point, along no direction: all of it.
                    row[x] = 1.0f;
                    continue;
                }
                const float t = (float(x) - from.x) * axis.x / lengthSquared + (float(y) - from.y) * axis.y / lengthSquared;
                row[x] = 1.0f - ImageMath::smoothStep(0.0f, 1.0f, t);
            }
        }
    });
}

void paintCone(const Shape &shape, ipr::Image &out)
{
    const auto start = pixelOf(shape.start, out.size());
    const auto end = pixelOf(shape.end, out.size());
    const auto axis = end - start;
    const float length = std::sqrt(axis.dot(axis));
    const float scale = float(std::max(out.width(), out.height()));
    const float nearHalf = shape.kind == Kind::Triangle ? 0.0f : shape.startWidth * scale * 0.5f;
    const float farHalf = shape.endWidth * scale * 0.5f;
    if (length < 1e-4f || nearHalf + farHalf < 1e-4f) return;
    const ipr::Point2f normal{-axis.y / length, axis.x / length};
    const float inverseLength = 1.0f / length;
    ipr::parallelRows(out.height(), [&](int first, int last) {
        for (int y = first; y < last; ++y) {
            float *row = out.mutableRow<float>(y);
            for (int x = 0; x < out.width(); ++x) {
                const ipr::Point2f offset{float(x) - start.x, float(y) - start.y};
                const float along = offset.dot(axis) * inverseLength * inverseLength;
                const float halfWidth = nearHalf + along * (farHalf - nearHalf);
                const float across = std::abs(offset.dot(normal));
                if (along < 0 || along > 1 || halfWidth <= 0 || across > halfWidth) {
                    row[x] = 0;
                    continue;
                }
                // Independent axial and transverse limits keep equal-coverage sides
                // straight. Multiplying these ramps rounds the beam into a bulb.
                float edge = 1.0f;
                if (shape.feather > 0) {
                    edge = ImageMath::smoothStep(0.0f, shape.feather, 1.0f - across / halfWidth);
                    edge = std::min(edge, std::clamp((1.0f - along) / (shape.feather * 0.5f), 0.0f, 1.0f));
                    if (nearHalf > 0)
                        edge = std::min(edge, std::clamp(along / (shape.feather * 0.5f), 0.0f, 1.0f));
                }
                row[x] = std::min(edge, 1.0f - shape.diffusion * along);
            }
        }
    });
}

void paintRadial(const Shape &shape, ipr::Image &out)
{
    const ipr::Point2f centre = pixelOf(shape.center, out.size());
    const float radiusX = std::max(1e-3f, shape.radiusX * float(out.width()));
    const float radiusY = std::max(1e-3f, shape.radiusY * float(out.height()));
    const float radians = shape.angle * float(ipr::pi) / 180.0f;
    const float c = std::cos(radians), s = std::sin(radians);
    ipr::parallelRows(out.height(), [&](int first, int last) {
        for (int y = first; y < last; ++y) {
            float *row = out.mutableRow<float>(y);
            const float dy = float(y) - centre.y;
            for (int x = 0; x < out.width(); ++x) {
                const float dx = float(x) - centre.x;
                const float u = (dx * c + dy * s) / radiusX, v = (dy * c - dx * s) / radiusY;
                row[x] = fadeInside(std::sqrt(u * u + v * v), shape.feather);
            }
        }
    });
}

// The points that shape a line, within a distance below what a coverage can show: each span
// keeps its furthest point while it lies too far from the span's straight line.
std::vector<ipr::Point2f> shapingPoints(const std::vector<ipr::Point2f> &line)
{
    constexpr float furthestFromTheLine = 0.05f;   // pixels
    if (line.size() <= 2)
        return line;
    std::vector<char> kept(line.size(), 0);
    kept.front() = kept.back() = 1;
    std::vector<std::pair<size_t, size_t>> spans{{0, line.size() - 1}};
    while (!spans.empty()) {
        const auto [first, last] = spans.back();
        spans.pop_back();
        const ipr::Point2f a = line[first], ab = line[last] - a;
        const float squared = ab.dot(ab);
        float furthest = 0.0f;
        size_t at = first;
        for (size_t i = first + 1; i < last; ++i) {
            const float t = squared > 0.0f ? std::clamp((line[i] - a).dot(ab) / squared, 0.0f, 1.0f) : 0.0f;
            const ipr::Point2f to = line[i] - (a + ab * t);
            const float distance = to.dot(to);
            if (distance > furthest) {
                furthest = distance;
                at = i;
            }
        }
        if (furthest > furthestFromTheLine * furthestFromTheLine) {
            kept[at] = 1;
            spans.emplace_back(first, at);
            spans.emplace_back(at, last);
        }
    }
    std::vector<ipr::Point2f> shaping;
    for (size_t i = 0; i < line.size(); ++i)
        if (kept[i])
            shaping.push_back(line[i]);
    return shaping;
}

// One stroke at a time: within a stroke the coverage is that of its nearest point, so that
// its own overlaps do not build up; strokes then build up as paint does. The distances stay
// exact, at any resolution. The cost stays low because a hand's dense points are first reduced
// to the few that shape the line, and each row only looks at the segments within reach of it.
void paintStroke(const BrushStroke &stroke, ipr::Image &out)
{
    if (stroke.points.empty())
        return;
    const float radius = std::max(0.5f, stroke.size * float(std::max(out.width(), out.height())));
    std::vector<ipr::Point2f> dense;
    dense.reserve(stroke.points.size());
    for (const ipr::Point2f &point : stroke.points)
        dense.push_back(pixelOf(point, out.size()));
    std::vector<ipr::Point2f> points = shapingPoints(dense);
    if (points.size() == 1)
        points.push_back(points.front());

    ipr::Point2f lowest = points.front(), highest = lowest;
    for (const ipr::Point2f &point : points) {
        lowest = {std::min(lowest.x, point.x), std::min(lowest.y, point.y)};
        highest = {std::max(highest.x, point.x), std::max(highest.y, point.y)};
    }
    const int reach = int(std::ceil(radius)) + 1;
    const ipr::Recti area = ipr::Recti(ipr::Point2i(int(std::floor(lowest.x)) - reach, int(std::floor(lowest.y)) - reach),
                                   ipr::Point2i(int(std::ceil(highest.x)) + reach + 1, int(std::ceil(highest.y)) + reach + 1))
                          & ipr::Recti(0, 0, out.width(), out.height());
    if (area.empty())
        return;
    const float reachSquared = radius * radius;
    ipr::parallelRows(area.height, [&](int from, int to) {
        std::vector<size_t> near;
        near.reserve(points.size());
        for (int y = area.y + from; y < area.y + to; ++y) {
            near.clear();
            const float py = float(y);
            for (size_t i = 0; i + 1 < points.size(); ++i)
                if (std::min(points[i].y, points[i + 1].y) - radius <= py && py <= std::max(points[i].y, points[i + 1].y) + radius)
                    near.push_back(i);
            if (near.empty())
                continue;
            float *row = out.mutableRow<float>(y);
            for (int x = area.x; x < area.x + area.width; ++x) {
                const ipr::Point2f pixel{float(x), py};
                float nearest = reachSquared;
                for (const size_t i : near) {
                    const ipr::Point2f &a = points[i], &b = points[i + 1];
                    if (std::min(a.x, b.x) - radius > pixel.x || pixel.x > std::max(a.x, b.x) + radius)
                        continue;
                    const ipr::Point2f ab = b - a;
                    const float squared = ab.dot(ab);
                    const float t = squared > 0.0f ? std::clamp((pixel - a).dot(ab) / squared, 0.0f, 1.0f) : 0.0f;
                    const ipr::Point2f to = pixel - (a + ab * t);
                    nearest = std::min(nearest, to.dot(to));
                }
                if (nearest >= reachSquared)
                    continue;
                const float own = stroke.flow * fadeInside(std::sqrt(nearest) / radius, stroke.feather);
                row[x] = row[x] + own - row[x] * own;
            }
        }
    });
}

void paintRange(const Shape &shape, const ipr::Image &luminance, ipr::Image &out)
{
    if (luminance.empty() || luminance.size() != out.size() || !(luminance.depth() == ipr::Depth::F32 && luminance.channels() == 1))
        return;
    const float feather = std::max(1e-4f, shape.rangeFeather);
    ipr::parallelRows(out.height(), [&](int first, int last) {
        for (int y = first; y < last; ++y) {
            float *row = out.mutableRow<float>(y);
            const float *in = luminance.row<float>(y);
            for (int x = 0; x < out.width(); ++x) {
                const float low = ImageMath::smoothStep(shape.rangeLow - feather, shape.rangeLow, in[x]);
                const float high = 1.0f - ImageMath::smoothStep(shape.rangeHigh, shape.rangeHigh + feather, in[x]);
                row[x] = low * high;
            }
        }
    });
}

// The model's pixels cover the whole canvas: bilinear sampling, pixel centres aligned.
void paintObject(const Shape &shape, ipr::Image &out)
{
    const ipr::Image *pixels = shape.objectPixels.get();
    if (!pixels || pixels->empty() || pixels->depth() != ipr::Depth::U8 || pixels->channels() != 1)
        return;
    const int width = pixels->width(), height = pixels->height();
    const float scaleX = float(width) / float(out.width()), scaleY = float(height) / float(out.height());
    std::vector<int> x0(size_t(out.width())), x1(size_t(out.width()));
    std::vector<float> fx(size_t(out.width()));
    for (int x = 0; x < out.width(); ++x) {
        const float s = std::clamp((float(x) + 0.5f) * scaleX - 0.5f, 0.0f, float(width - 1));
        x0[size_t(x)] = int(s);
        x1[size_t(x)] = std::min(x0[size_t(x)] + 1, width - 1);
        fx[size_t(x)] = s - float(x0[size_t(x)]);
    }
    ipr::parallelRows(out.height(), [&](int from, int to) {
        for (int y = from; y < to; ++y) {
            const float s = std::clamp((float(y) + 0.5f) * scaleY - 0.5f, 0.0f, float(height - 1));
            const int y0 = int(s), y1 = std::min(y0 + 1, height - 1);
            const float fy = s - float(y0);
            const std::uint8_t *top = pixels->row<std::uint8_t>(y0);
            const std::uint8_t *bottom = pixels->row<std::uint8_t>(y1);
            float *row = out.mutableRow<float>(y);
            for (int x = 0; x < out.width(); ++x) {
                const size_t i = size_t(x);
                const float upper = float(top[x0[i]]) + fx[i] * float(int(top[x1[i]]) - int(top[x0[i]]));
                const float lower = float(bottom[x0[i]]) + fx[i] * float(int(bottom[x1[i]]) - int(bottom[x0[i]]));
                row[x] = (upper + fy * (lower - upper)) / 255.0f;
            }
        }
    });
}

void paintPolygon(const std::vector<ipr::Point2f> &polygon, ipr::Image &out)
{
    if (polygon.size() < 3)
        return;
    std::vector<ipr::Point2f> points;
    points.reserve(polygon.size());
    for (const auto &point : polygon)
        points.push_back(pixelOf(point, out.size()));
    ipr::parallelRows(out.height(), [&](int first, int last) {
        std::vector<float> crossings;
        crossings.reserve(points.size());
        for (int y = first; y < last; ++y) {
            crossings.clear();
            auto previous = points.back();
            for (const auto &point : points) {
                if ((previous.y <= y && point.y > y) || (point.y <= y && previous.y > y))
                    crossings.push_back(previous.x + (y - previous.y) * (point.x - previous.x) / (point.y - previous.y));
                previous = point;
            }
            std::sort(crossings.begin(), crossings.end());
            auto *row = out.mutableRow<float>(y);
            for (size_t i = 1; i < crossings.size(); i += 2) {
                const int left = int(std::ceil(std::clamp(crossings[i - 1], 0.0f, float(out.width()))));
                const int right = int(std::ceil(std::clamp(crossings[i], 0.0f, float(out.width()))));
                std::fill(row + left, row + right, 1.0f);
            }
        }
    });
}

ipr::Image shapeCoverage(const Shape &shape, const ipr::Size &canvas, const ipr::Image &luminance)
{
    ipr::Image out = ipr::filled(canvas, ipr::Depth::F32, 1, 0.0);
    switch (shape.kind) {
    case Kind::Linear:
        paintLinear(shape, out);
        break;
    case Kind::Radial:
        paintRadial(shape, out);
        break;
    case Kind::Triangle:
    case Kind::Trapezoid:
        paintCone(shape, out);
        break;
    case Kind::Brush:
        for (const BrushStroke &stroke : shape.strokes)
            paintStroke(stroke, out);
        break;
    case Kind::LuminanceRange:
        paintRange(shape, luminance, out);
        break;
    case Kind::Object:
        paintObject(shape, out);
        break;
    case Kind::Polygon:
        paintPolygon(shape.polygon, out);
        break;
    case Kind::RasterCorrection: // Applied in order by combinedCoverage with its source map.
        break;
    }
    if (shape.inverted)
        out = ipr::subtractedFrom(1.0, out);
    return out;
}

template <typename Key>
void writeFloats(QDataStream &stream, const Key &values)
{
    for (const float value : values)
        stream << value;
}

constexpr std::array<const char *, LocalValues::ParameterCount> parameterNames{
    "exposure", "contrast", "temperature", "tint", "saturation", "vibrance",
    "shadows", "blacks", "highlights", "whites",
    "texture", "clarity", "dehaze", "denoiseLuminance", "denoiseChrominance", "sharpening"};

QVariantList pointValue(const ipr::Point2f &point)
{
    return {double(point.x), double(point.y)};
}

bool readPoint(const QVariant &value, ipr::Point2f &point)
{
    const QVariantList list = value.toList();
    if (list.size() != 2)
        return false;
    bool okX = false, okY = false;
    const float x = list.at(0).toFloat(&okX), y = list.at(1).toFloat(&okY);
    if (!okX || !okY)
        return false;
    point = {x, y};
    return true;
}

bool readFloat(const QVariant &value, float &number)
{
    bool ok = false;
    const float read = value.toFloat(&ok);
    if (ok)
        number = read;
    return ok;
}

} // namespace

bool operator==(const ObjectClick &a, const ObjectClick &b)
{
    return a.point == b.point && a.positive == b.positive;
}

bool operator==(const BrushStroke &a, const BrushStroke &b)
{
    return a.points == b.points && a.size == b.size && a.feather == b.feather && a.flow == b.flow;
}

bool operator==(const Shape &a, const Shape &b)
{
    return a.kind == b.kind && a.combine == b.combine && a.inverted == b.inverted && a.start == b.start && a.end == b.end &&
           a.center == b.center && a.radiusX == b.radiusX && a.radiusY == b.radiusY && a.angle == b.angle &&
           a.feather == b.feather && a.strokes == b.strokes && a.rangeLow == b.rangeLow &&
            a.rangeHigh == b.rangeHigh && a.rangeFeather == b.rangeFeather &&
            a.startWidth == b.startWidth && a.endWidth == b.endWidth && a.diffusion == b.diffusion &&
            a.objectAsset == b.objectAsset && a.objectClicks == b.objectClicks && // same asset, same pixels
            a.polygon == b.polygon && a.raster == b.raster;
}

bool operator==(const Mask &a, const Mask &b)
{
    return a.frame == b.frame && a.name == b.name && a.visible == b.visible && a.opacity == b.opacity && a.shapes == b.shapes && a.values == b.values;
}

bool bound(Masks &masks)
{
    if (int(masks.size()) > largestMaskCount)
        return false;
    // Coordinates may leave the canvas (a gradient can start beyond it), not without limit.
    const auto place = [](ipr::Point2f &point) {
        if (!finite(point))
            return false;
        point = {std::clamp(point.x, -4.0f, 5.0f), std::clamp(point.y, -4.0f, 5.0f)};
        return true;
    };
    qsizetype rasterBytes = 0;
    for (Mask &mask : masks) {
        if (!Geometry::bound(mask.frame) || !std::isfinite(mask.opacity) || int(mask.shapes.size()) > largestShapeCount)
            return false;
        mask.opacity = std::clamp(mask.opacity, 0.0f, 1.0f);
        for (size_t i = 0; i < mask.values.size(); ++i) {
            if (!std::isfinite(mask.values[i]))
                return false;
            mask.values[i] = std::clamp(mask.values[i], -valueLimit[i], valueLimit[i]);
        }
        for (Shape &shape : mask.shapes) {
            rasterBytes += shape.raster.runs.size();
            if (rasterBytes > 2 * 1024 * 1024 || shape.polygon.size() > largestPointCount ||
                (shape.kind == Kind::RasterCorrection && !MaskRaster::valid(shape.raster)))
                return false;
            for (auto &point : shape.polygon)
                if (!place(point))
                    return false;
            if (!place(shape.start) || !place(shape.end) || !place(shape.center) || !std::isfinite(shape.radiusX) ||
                !std::isfinite(shape.radiusY) || !std::isfinite(shape.angle) || !std::isfinite(shape.feather) ||
                !std::isfinite(shape.rangeLow) || !std::isfinite(shape.rangeHigh) || !std::isfinite(shape.rangeFeather) ||
                !std::isfinite(shape.startWidth) || !std::isfinite(shape.endWidth) || !std::isfinite(shape.diffusion) ||
                int(shape.strokes.size()) > largestStrokeCount || int(shape.objectClicks.size()) > largestClickCount ||
                (shape.kind == Kind::Object ? !validAssetName(shape.objectAsset) : !shape.objectAsset.isEmpty()))
                return false;
            for (ObjectClick &click : shape.objectClicks)
                if (!place(click.point))
                    return false;
            shape.rangeLow = std::clamp(shape.rangeLow, 0.0f, 1.0f);
            shape.rangeHigh = std::clamp(shape.rangeHigh, shape.rangeLow, 1.0f);
            shape.rangeFeather = std::clamp(shape.rangeFeather, 0.0f, 1.0f);
            shape.radiusX = std::clamp(shape.radiusX, 0.0f, 8.0f);
            shape.radiusY = std::clamp(shape.radiusY, 0.0f, 8.0f);
            shape.startWidth = std::clamp(shape.startWidth, 0.0f, 8.0f);
            shape.endWidth = std::clamp(shape.endWidth, 0.0f, 8.0f);
            shape.diffusion = std::clamp(shape.diffusion, 0.0f, 1.0f);
            shape.angle = std::clamp(shape.angle, -360.0f, 360.0f);
            shape.feather = std::clamp(shape.feather, 0.0f, 1.0f);
            for (BrushStroke &stroke : shape.strokes) {
                if (!std::isfinite(stroke.size) || !std::isfinite(stroke.feather) || !std::isfinite(stroke.flow) ||
                    int(stroke.points.size()) > largestPointCount)
                    return false;
                stroke.size = std::clamp(stroke.size, 0.0f, 1.0f);
                stroke.feather = std::clamp(stroke.feather, 0.0f, 1.0f);
                stroke.flow = std::clamp(stroke.flow, 0.0f, 1.0f);
                for (ipr::Point2f &point : stroke.points)
                    if (!place(point))
                        return false;
            }
        }
    }
    return true;
}

bool active(const Masks &masks)
{
    return std::any_of(masks.cbegin(), masks.cend(), [](const Mask &mask) {
        return mask.visible && mask.opacity > 0.0f && !mask.shapes.empty() &&
               std::any_of(mask.values.cbegin(), mask.values.cend(), [](float value) { return value != 0.0f; });
    });
}

bool usesLuminance(const Masks &masks)
{
    for (const Mask &mask : masks)
        for (const Shape &shape : mask.shapes)
            if (shape.kind == Kind::LuminanceRange)
                return true;
    return false;
}

ipr::Image rangeLuminance(const ipr::Image &linearRgb)
{
    ipr::Image luminance = ipr::Image::create(linearRgb.size(), ipr::Depth::F32, 1);
    ipr::parallelRows(linearRgb.height(), [&](int first, int last) {
        for (int y = first; y < last; ++y) {
            const ipr::Vec3f *in = linearRgb.row<ipr::Vec3f>(y);
            float *out = luminance.mutableRow<float>(y);
            for (int x = 0; x < linearRgb.width(); ++x)
                out[x] = WorkingColor::srgbEncode(std::clamp(WorkingColor::nonNegativeLuminance(in[x]), 0.0f, 1.0f));
        }
    });
    return luminance;
}

static ipr::Image combinedCoverage(const Mask &mask, const ipr::Size &canvas, const ipr::Image &luminance,
                                   const ipr::Matrix33d *frameToSource)
{
    ipr::Image combined = ipr::filled(canvas, ipr::Depth::F32, 1, 0.0);
    for (const Shape &shape : mask.shapes) {
        if (shape.kind == Kind::RasterCorrection) {
            if (frameToSource)
                MaskRaster::apply(shape.raster, *frameToSource, combined);
            continue;
        }
        const ipr::Image own = shapeCoverage(shape, canvas, luminance);
        switch (shape.combine) {
        case Combine::Add:
            combined = ipr::mapped(combined, own, [](float c, float o) { return (c + o) - c * o; });
            break;
        case Combine::Subtract:
            combined = ipr::mapped(combined, own, [](float c, float o) { return c * (1.0f - o); });
            break;
        case Combine::Intersect:
            combined = ipr::mapped(combined, own, [](float c, float o) { return c * o; });
            break;
        }
    }
    return combined;
}

ipr::Image coverage(const Mask &mask, const ipr::Size &canvas, const ipr::Image &luminance)
{
    const auto identity = ipr::Matrix33d::identity();
    return combinedCoverage(mask, canvas, luminance, &identity);
}

ipr::Image canvasCoverage(const Mask &mask, const Geometry::Settings &geometry,
                         const ipr::Size &source, const ipr::Image &luminance)
{
    if (source.empty()) return {};
    const auto inFrame = Geometry::reframe(luminance, geometry, mask.frame, source);
    bool invertible = false;
    const auto frameToSource = Geometry::homography(mask.frame, source).inv(&invertible);
    return Geometry::reframe(combinedCoverage(mask, Geometry::canvasSize(mask.frame, source), inFrame,
                                    invertible ? &frameToSource : nullptr),
                   mask.frame, geometry, source);
}

static LocalValues::Maps calculateValueMaps(const Masks &masks, const ipr::Size &canvas,
                                          const ipr::Image &luminance,
                                          const Geometry::Settings *geometry, const ipr::Size &source)
{
    LocalValues::Maps maps;
    if (!active(masks) || canvas.empty())
        return maps;
    for (const Mask &mask : masks) {
        if (!mask.visible || mask.opacity <= 0.0f || mask.shapes.empty() ||
            std::all_of(mask.values.cbegin(), mask.values.cend(), [](float value) { return value == 0.0f; }))
            continue;
        // As OpenCV scaled a Mat: the product plus a zero shift.
        const auto covered = geometry ? canvasCoverage(mask, *geometry, source, luminance)
                                      : coverage(mask, canvas, luminance);
        if (covered.empty()) continue;
        const ipr::Image weight = ipr::mapped(covered,
                                              [opacity = mask.opacity](float v) { return v * opacity + 0.0f; });
        for (size_t i = 0; i < mask.values.size(); ++i) {
            if (mask.values[i] == 0.0f)
                continue;
            ipr::Image &map = maps.values[i];
            if (map.empty())
                map = ipr::filled(canvas, ipr::Depth::F32, 1, 0.0);
            map = ipr::addScaled(weight, double(mask.values[i]), map);
        }
    }
    return maps;
}

LocalValues::Maps valueMaps(const Masks &masks, const ipr::Size &canvas, const ipr::Image &luminance)
{
    return calculateValueMaps(masks, canvas, luminance, nullptr, {});
}

LocalValues::Maps canvasValueMaps(const Masks &masks, const Geometry::Settings &geometry,
                                const ipr::Size &source, const ipr::Image &luminance)
{
    return calculateValueMaps(masks, Geometry::canvasSize(geometry, source), luminance, &geometry, source);
}

void appendKey(QDataStream &stream, const Masks &masks)
{
    if (!active(masks))
        return;
    stream << qint32(masks.size());
    for (const Mask &mask : masks) {
        const auto &g = mask.frame;
        stream << qint32(g.quarterTurns) << g.flipHorizontal << g.flipVertical << g.rotation
               << qint32(g.vertical) << qint32(g.horizontal) << qint32(g.aspect) << qint32(g.scale)
               << qint32(g.offsetX) << qint32(g.offsetY);
        stream << mask.visible << mask.opacity << qint32(mask.shapes.size());
        writeFloats(stream, mask.values);
        for (const Shape &shape : mask.shapes) {
            stream << qint32(shape.kind) << qint32(shape.combine) << shape.inverted << shape.start.x << shape.start.y
                   << shape.end.x << shape.end.y << shape.center.x << shape.center.y << shape.radiusX << shape.radiusY
                   << shape.angle << shape.feather << shape.rangeLow << shape.rangeHigh << shape.rangeFeather
                   << qint32(shape.strokes.size());
            if (shape.kind == Kind::Triangle || shape.kind == Kind::Trapezoid)
                stream << shape.startWidth << shape.endWidth << shape.diffusion;
            if (shape.kind == Kind::Object)
                stream << shape.objectAsset << bool(shape.objectPixels);
            if (shape.kind == Kind::Polygon) {
                stream << qint32(shape.polygon.size());
                for (const auto &point : shape.polygon)
                    stream << point.x << point.y;
            }
            if (shape.kind == Kind::RasterCorrection)
                stream << shape.raster.source << shape.raster.bounds << shape.raster.runs;
            for (const BrushStroke &stroke : shape.strokes) {
                stream << stroke.size << stroke.feather << stroke.flow << qint32(stroke.points.size());
                for (const ipr::Point2f &point : stroke.points)
                    stream << point.x << point.y;
            }
        }
    }
}

QString parameterName(int parameter)
{
    return parameter >= 0 && parameter < LocalValues::ParameterCount ? QString::fromLatin1(parameterNames[size_t(parameter)]) : QString();
}

int parameterNamed(const QString &name)
{
    for (size_t i = 0; i < parameterNames.size(); ++i)
        if (name == QLatin1String(parameterNames[i]))
            return int(i);
    return -1;
}

QString kindName(Kind kind)
{
    switch (kind) {
    case Kind::Linear: return QStringLiteral("linear");
    case Kind::Radial: return QStringLiteral("radial");
    case Kind::Brush: return QStringLiteral("brush");
    case Kind::LuminanceRange: return QStringLiteral("luminanceRange");
    case Kind::Triangle: return QStringLiteral("triangle");
    case Kind::Trapezoid: return QStringLiteral("trapezoid");
    case Kind::Object: return QStringLiteral("object");
    case Kind::Polygon: return QStringLiteral("polygon");
    case Kind::RasterCorrection: return QStringLiteral("rasterCorrection");
    }
    return {};
}

QString combineName(Combine combine)
{
    switch (combine) {
    case Combine::Add: return QStringLiteral("add");
    case Combine::Subtract: return QStringLiteral("subtract");
    case Combine::Intersect: return QStringLiteral("intersect");
    }
    return {};
}

bool kindNamed(const QString &name, Kind &kind)
{
    for (const Kind candidate : {Kind::Linear, Kind::Radial, Kind::Brush, Kind::LuminanceRange, Kind::Triangle,
                                 Kind::Trapezoid, Kind::Polygon, Kind::RasterCorrection, Kind::Object})
        if (name == kindName(candidate)) {
            kind = candidate;
            return true;
        }
    return false;
}

bool combineNamed(const QString &name, Combine &combine)
{
    for (const Combine candidate : {Combine::Add, Combine::Subtract, Combine::Intersect})
        if (name == combineName(candidate)) {
            combine = candidate;
            return true;
        }
    return false;
}

std::vector<QString> objectAssets(const Masks &masks)
{
    std::vector<QString> names;
    for (const Mask &mask : masks)
        for (const Shape &shape : mask.shapes)
            if (shape.kind == Kind::Object && std::find(names.begin(), names.end(), shape.objectAsset) == names.end())
                names.push_back(shape.objectAsset);
    return names;
}

void attachObjectPixels(Masks &masks, const std::function<std::shared_ptr<const ipr::Image>(const QString &)> &lookup)
{
    for (Mask &mask : masks)
        for (Shape &shape : mask.shapes) {
            if (shape.kind != Kind::Object)
                continue;
            auto pixels = lookup ? lookup(shape.objectAsset) : nullptr;
            const bool usable = pixels && !pixels->empty() && pixels->depth() == ipr::Depth::U8 && pixels->channels() == 1;
            shape.objectPixels = usable ? std::move(pixels) : nullptr;
        }
}

bool objectMissing(const Masks &masks)
{
    return std::any_of(masks.cbegin(), masks.cend(), [](const Mask &mask) {
        return std::any_of(mask.shapes.cbegin(), mask.shapes.cend(),
                           [](const Shape &shape) { return shape.kind == Kind::Object && !shape.objectPixels; });
    });
}

bool validAssetName(const QString &name)
{
    return name.size() == 64 && std::all_of(name.cbegin(), name.cend(), [](QChar c) {
        return (c >= QLatin1Char('0') && c <= QLatin1Char('9')) || (c >= QLatin1Char('a') && c <= QLatin1Char('f'));
    });
}

QVariantList describe(const Masks &masks)
{
    QVariantList list;
    for (const Mask &mask : masks) {
        QVariantMap values;
        for (size_t i = 0; i < mask.values.size(); ++i)
            values.insert(parameterName(int(i)), double(mask.values[i]));
        QVariantList shapes;
        for (const Shape &shape : mask.shapes)
            shapes.append(QVariantMap{
                {QStringLiteral("kind"), kindName(shape.kind)}, {QStringLiteral("combine"), combineName(shape.combine)},
                {QStringLiteral("inverted"), shape.inverted}, {QStringLiteral("start"), pointValue(shape.start)},
                {QStringLiteral("end"), pointValue(shape.end)}, {QStringLiteral("center"), pointValue(shape.center)},
                {QStringLiteral("radiusX"), double(shape.radiusX)}, {QStringLiteral("radiusY"), double(shape.radiusY)},
                {QStringLiteral("startWidth"), double(shape.startWidth)}, {QStringLiteral("endWidth"), double(shape.endWidth)},
                {QStringLiteral("diffusion"), double(shape.diffusion)},
                {QStringLiteral("angle"), double(shape.angle)}, {QStringLiteral("feather"), double(shape.feather)},
                {QStringLiteral("strokes"), int(shape.strokes.size())},
                {QStringLiteral("rangeLow"), double(shape.rangeLow)}, {QStringLiteral("rangeHigh"), double(shape.rangeHigh)},
                {QStringLiteral("rangeFeather"), double(shape.rangeFeather)},
                {QStringLiteral("clicks"), int(shape.objectClicks.size())},
                {QStringLiteral("missing"), shape.kind == Kind::Object && !shape.objectPixels}});
        list.append(QVariantMap{{QStringLiteral("name"), mask.name}, {QStringLiteral("visible"), mask.visible},
                                {QStringLiteral("opacity"), double(mask.opacity)}, {QStringLiteral("values"), values},
                                {QStringLiteral("shapes"), shapes}});
    }
    return list;
}

QVariantList describeOnCanvas(const Masks &masks, const Geometry::Settings &geometry, const ipr::Size &source)
{
    QVariantList list = describe(masks);
    if (source.empty()) return list;
    const auto current = Geometry::homography(geometry, source);
    for (size_t i = 0; i < masks.size(); ++i) {
        const auto frame = Geometry::homography(masks[i].frame, source);
        bool valid = false;
        const auto toCanvas = current * frame.inv(&valid);
        if (!valid) continue;
        const auto toFrame = toCanvas.inv(&valid);
        if (!valid) continue;
        QVariantList forward, inverse;
        for (int y = 0; y < 3; ++y)
            for (int x = 0; x < 3; ++x) { forward.append(toCanvas(y,x)); inverse.append(toFrame(y,x)); }
        QVariantMap item = list[qsizetype(i)].toMap();
        item.insert(QStringLiteral("frameToCanvas"), forward);
        item.insert(QStringLiteral("canvasToFrame"), inverse);
        const auto size = Geometry::canvasSize(masks[i].frame, source);
        item.insert(QStringLiteral("frameAspect"), double(size.width) / size.height);
        list[qsizetype(i)] = item;
    }
    return list;
}

bool setShapeFields(Shape &shape, const QVariantMap &values)
{
    for (auto field = values.cbegin(); field != values.cend(); ++field) {
        const QString &key = field.key();
        const QVariant &value = field.value();
        bool ok = true;
        if (key == QStringLiteral("start")) ok = readPoint(value, shape.start);
        else if (key == QStringLiteral("end")) ok = readPoint(value, shape.end);
        else if (key == QStringLiteral("center")) ok = readPoint(value, shape.center);
        else if (key == QStringLiteral("radiusX")) ok = readFloat(value, shape.radiusX);
        else if (key == QStringLiteral("radiusY")) ok = readFloat(value, shape.radiusY);
        else if (key == QStringLiteral("startWidth")) ok = readFloat(value, shape.startWidth);
        else if (key == QStringLiteral("endWidth")) ok = readFloat(value, shape.endWidth);
        else if (key == QStringLiteral("diffusion")) ok = readFloat(value, shape.diffusion);
        else if (key == QStringLiteral("angle")) ok = readFloat(value, shape.angle);
        else if (key == QStringLiteral("feather")) ok = readFloat(value, shape.feather);
        else if (key == QStringLiteral("rangeLow")) ok = readFloat(value, shape.rangeLow);
        else if (key == QStringLiteral("rangeHigh")) ok = readFloat(value, shape.rangeHigh);
        else if (key == QStringLiteral("rangeFeather")) ok = readFloat(value, shape.rangeFeather);
        else if (key == QStringLiteral("inverted")) shape.inverted = value.toBool();
        else if (key == QStringLiteral("combine")) ok = combineNamed(value.toString(), shape.combine);
        else ok = false;
        if (!ok)
            return false;
    }
    return true;
}

} // namespace LocalAdjustments
