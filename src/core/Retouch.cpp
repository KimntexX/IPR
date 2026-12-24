#include "Retouch.h"

#include "PanoramaFill.h"

#include "Filters.h"
#include "Pixels.h"
#include "Parallel.h"
#include "Resize.h"

#include <QStringLiteral>
#include <QVariantMap>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>

namespace Retouch {
namespace {

constexpr int mostOperations = 1000;
constexpr int mostStrokesPerOperation = 2000;
constexpr int mostPointsPerStroke = 20000;
constexpr float zoneEdge = 0.02f;          // coverage from which a pixel counts as in the zone
constexpr int previewLongSide = 2048;      // the preview's (RenderChain::editProxy): a fill searches there, at any resolution
constexpr double contextOfZone = 1.0;      // around a zone, what it is invented from: this many of its sides
constexpr int smallestContext = 48;        // pixels
constexpr double healBlurOfZone = 0.35;    // of a zone's long side: how slowly a heal's level varies
constexpr int suggestionSteps = 12;        // of the search for a source, per direction
constexpr int suggestionSamples = 400;     // pixels around a zone compared per candidate

constexpr float holdsPhoto = 0.999f;       // presence from which a pixel is wholly the photo's
constexpr float unseenWeight = 0.25f;      // coverage from which a part the preview misses is worth its own search

// A row of the presence, whose absence means the photo everywhere.
class Presence
{
public:
    Presence(const ipr::Image &present, int y, int x = 0) : m_row(present.empty() ? nullptr : present.row<float>(y) + x) {}
    bool operator[](int x) const { return !m_row || m_row[x] >= holdsPhoto; }

private:
    const float *m_row;
};

ipr::Recti zoneOf(const ipr::Image &zone)
{
    int left = zone.width(), right = -1, top = zone.height(), bottom = -1;
    for (int y = 0; y < zone.height(); ++y) {
        const float *row = zone.row<float>(y);
        for (int x = 0; x < zone.width(); ++x) {
            if (row[x] > zoneEdge) {
                left = std::min(left, x);
                right = std::max(right, x);
                top = std::min(top, y);
                bottom = y;
            }
        }
    }
    return right < 0 ? ipr::Recti() : ipr::Recti(left, top, right - left + 1, bottom - top + 1);
}

void blendIn(ipr::Image &rgb, const ipr::Image &zone, const ipr::Recti &area, const ipr::Image &result, float opacity,
             const ipr::Image &present)
{
    for (int y = 0; y < area.height; ++y) {
        const float *weight = zone.row<float>(y + area.y) + area.x;
        const ipr::Vec3f *in = result.row<ipr::Vec3f>(y);
        ipr::Vec3f *out = rgb.mutableRow<ipr::Vec3f>(y + area.y) + area.x;
        const Presence photo(present, y + area.y, area.x);
        for (int x = 0; x < area.width; ++x) {
            const float amount = weight[x] * opacity;
            if (amount > 0.0f && photo[x])
                out[x] = out[x] * (1.0f - amount) + in[x] * amount;
        }
    }
}

// A zone, what it is invented from, and which of those pixels are real.
struct Removal
{
    ipr::Recti area;
    ipr::Image region;
    ipr::Image known;
};

ipr::Recti removalArea(const ipr::Recti &box, const ipr::Size &image)
{
    const int reach = std::max(smallestContext, int(contextOfZone * std::max(box.width, box.height)));
    return ipr::Recti(box.x - reach, box.y - reach, box.width + 2 * reach, box.height + 2 * reach) &
           ipr::Recti(0, 0, image.width, image.height);
}

// region: the image over the area. zone and present: of the whole image.
Removal removalOf(const ipr::Image &zone, const ipr::Recti &area, ipr::Image region, const ipr::Image &present)
{
    Removal removal{area, std::move(region), ipr::Image::create(area.size(), ipr::Depth::U8, 1)};
    for (int y = 0; y < area.height; ++y) {
        const float *weight = zone.row<float>(y + area.y) + area.x;
        const Presence photo(present, y + area.y, area.x);
        std::uint8_t *out = removal.known.mutableRow<std::uint8_t>(y);
        for (int x = 0; x < area.width; ++x)
            out[x] = weight[x] > zoneEdge || !photo[x] ? 0 : 255;
    }
    return removal;
}

// The search on the image's own pixels.
bool searched(Removal &removal, const ipr::Recti &box, PanoramaFill::Places *places)
{
    PanoramaFill::Options options;
    options.workingSide = std::max({64, removal.area.width, removal.area.height});
    options.transitionPixels = std::max(4, std::min(box.width, box.height) / 3);
    return PanoramaFill::fill(removal.region, removal.known, options, {}, {}, places).outcome == PanoramaFill::Outcome::Filled;
}

// The parts of a zone that fall between the preview's pixels: a speck, a thread. Moved out of the
// zone, into an image of their own; empty when the preview holds the whole zone.
ipr::Image takeUnseen(ipr::Image &zone, const ipr::Recti &box, const ipr::Image &previewZone)
{
    const double toCellX = double(previewZone.width()) / zone.width(), toCellY = double(previewZone.height()) / zone.height();
    ipr::Image unseen;
    for (int y = box.y; y < box.y + box.height; ++y) {
        const float *weight = zone.row<float>(y);
        // The four cells fillLarger reads around a pixel.
        const double cellY = (y + 0.5) * toCellY - 0.5;
        const int top = std::clamp(int(std::floor(cellY)), 0, previewZone.height() - 1), bottom = std::min(top + 1, previewZone.height() - 1);
        const float *above = previewZone.row<float>(top), *below = previewZone.row<float>(bottom);
        for (int x = box.x; x < box.x + box.width; ++x) {
            if (weight[x] <= unseenWeight)
                continue;
            const double cellX = (x + 0.5) * toCellX - 0.5;
            const int left = std::clamp(int(std::floor(cellX)), 0, previewZone.width() - 1), right = std::min(left + 1, previewZone.width() - 1);
            if (std::max({above[left], above[right], below[left], below[right]}) > zoneEdge)
                continue;
            if (unseen.empty())
                unseen = ipr::Image::zeros(zone.size(), ipr::Depth::F32, 1);
            unseen.mutableRow<float>(y)[x] = weight[x];
        }
    }
    if (!unseen.empty())
        zone = ipr::mapped(zone, unseen, [](float whole, float part) { return part > 0.0f ? 0.0f : whole; });
    return unseen;
}

// Each of those parts, invented at the image's own resolution from what is close to it.
bool removeUnseen(ipr::Image &rgb, ipr::Image unseen, const Operation &operation, const ipr::Image &present)
{
    const ipr::Size size = rgb.size();
    std::vector<ipr::Point2i> part, stack;
    ipr::Image waiting = unseen.clone();   // 0 once a pixel is in a part
    for (int y = 0; y < size.height; ++y) {
        for (int x = 0; x < size.width; ++x) {
            if (!(waiting.row<float>(y)[x] > 0.0f))
                continue;
            part.clear();
            stack.assign(1, ipr::Point2i(x, y));
            waiting.mutableRow<float>(y)[x] = 0.0f;
            ipr::Recti box(x, y, 1, 1);
            while (!stack.empty()) {
                const ipr::Point2i p = stack.back();
                stack.pop_back();
                part.push_back(p);
                const int left = std::min(box.x, p.x), top = std::min(box.y, p.y);
                box = ipr::Recti(left, top, std::max(box.x + box.width, p.x + 1) - left, std::max(box.y + box.height, p.y + 1) - top);
                for (int dy = -1; dy <= 1; ++dy)
                    for (int dx = -1; dx <= 1; ++dx) {
                        const ipr::Point2i q(p.x + dx, p.y + dy);
                        if (q.x < 0 || q.y < 0 || q.x >= size.width || q.y >= size.height || !(waiting.row<float>(q.y)[q.x] > 0.0f))
                            continue;
                        waiting.mutableRow<float>(q.y)[q.x] = 0.0f;
                        stack.push_back(q);
                    }
            }
            const ipr::Recti area = removalArea(box, size);
            Removal removal = removalOf(unseen, area, rgb.copy(area), present);
            if (!searched(removal, box, nullptr))
                return false;
            for (const ipr::Point2i &p : part) {
                const float amount = unseen.row<float>(p.y)[p.x] * operation.opacity;
                if (Presence(present, p.y)[p.x]) {
                    ipr::Vec3f &out = rgb.mutableRow<ipr::Vec3f>(p.y)[p.x];
                    out = out * (1.0f - amount) + removal.region.row<ipr::Vec3f>(p.y - area.y)[p.x - area.x] * amount;
                }
                unseen.mutableRow<float>(p.y)[p.x] = 0.0f;   // now a part of the photo for the next ones
            }
        }
    }
    return true;
}

bool removeZone(ipr::Image &rgb, ipr::Image zone, const ipr::Recti &box, const Operation &operation, const ipr::Image &present)
{
    const double toPreview = double(previewLongSide) / std::max(rgb.width(), rgb.height());
    if (toPreview >= 1.0) {
        const ipr::Recti area = removalArea(box, rgb.size());
        Removal removal = removalOf(zone, area, rgb.copy(area), present);
        if (!searched(removal, box, nullptr))
            return false;
        blendIn(rgb, zone, area, removal.region, operation.opacity, present);
        return true;
    }
    // Larger than the preview: the preview decides, on the same pixels as it has, and this
    // resolution adds the fine detail of the places the preview took.
    const ipr::Size preview(std::max(1, int(std::lround(rgb.width() * toPreview))),
                            std::max(1, int(std::lround(rgb.height() * toPreview))));
    const ipr::Image previewZone = coverage(operation, preview);
    const ipr::Recti previewBox = zoneOf(previewZone);
    ipr::Image unseen = takeUnseen(zone, box, previewZone);
    if (!previewBox.empty()) {
        const ipr::Recti cells = removalArea(previewBox, preview);
        const ipr::Recti area = ipr::resizeRegionSource(rgb.size(), preview, cells, ipr::Interpolation::Area);
        Removal whole = removalOf(zone, area, rgb.copy(area), present);
        const auto reduced = [&](const ipr::Image &region, int channels) {
            ipr::Image out = ipr::Image::create(cells.size(), ipr::Depth::F32, channels);
            ipr::resizeRegionInto(region, ipr::Point2i(area.x, area.y), rgb.size(), out, ipr::Point2i(cells.x, cells.y),
                                  preview, ipr::Interpolation::Area);
            return out;
        };
        Removal seen = removalOf(previewZone, cells, reduced(whole.region, 3), {});
        if (!present.empty()) {
            const ipr::Image cellPresence = reduced(present.copy(area), 1);
            for (int y = 0; y < cells.height; ++y) {
                const Presence photo(cellPresence, y);
                std::uint8_t *known = seen.known.mutableRow<std::uint8_t>(y);
                for (int x = 0; x < cells.width; ++x)
                    if (!photo[x])
                        known[x] = 0;
            }
        }
        PanoramaFill::Places places;
        const PanoramaFill::Placement placement{double(preview.width) / rgb.width(), double(preview.height) / rgb.height(),
                                                ipr::Point2i(area.x, area.y), ipr::Point2i(cells.x, cells.y)};
        if (!searched(seen, previewBox, &places) ||
            !PanoramaFill::fillLarger(whole.region, whole.known, seen.region, seen.known, places, placement))
            return false;
        blendIn(rgb, zone, area, whole.region, operation.opacity, present);
    }
    return unseen.empty() || removeUnseen(rgb, std::move(unseen), operation, present);
}

// Heal and Clone: the source's pixels, at the zone's level for a heal. False when the source
// falls outside the image.
bool copyZone(ipr::Image &rgb, const ipr::Image &zone, const ipr::Recti &box, const Operation &operation, const ipr::Image &present)
{
    const int shiftX = int(std::lround(operation.source.x * rgb.width()));
    const int shiftY = int(std::lround(operation.source.y * rgb.height()));
    const ipr::Recti image(0, 0, rgb.width(), rgb.height());
    if ((shiftX == 0 && shiftY == 0) || (box + ipr::Point2i(shiftX, shiftY) & image) != box + ipr::Point2i(shiftX, shiftY))
        return false;
    ipr::Image result = rgb.copy(box + ipr::Point2i(shiftX, shiftY));
    // Reprojection can leave the sampled area outside the available canvas.
    // Refuse that correction instead of copying its empty pixels as black.
    for (int y = 0; y < box.height; ++y) {
        const Presence photo(present, box.y + y + shiftY, box.x + shiftX);
        const auto *weights = zone.row<float>(box.y + y) + box.x;
        for (int x = 0; x < box.width; ++x)
            if (weights[x] > 0 && !photo[x]) return false;
    }
    if (operation.kind == Kind::Heal) {
        // What separates this place from the source, measured around the zone, and carried
        // smoothly across it.
        const int reach = std::max(8, int(healBlurOfZone * std::max(box.width, box.height)) * 2);
        const ipr::Recti area = ipr::Recti(box.x - reach, box.y - reach, box.width + 2 * reach, box.height + 2 * reach) & image;
        const ipr::Recti shifted = (area + ipr::Point2i(shiftX, shiftY)) & image;
        const ipr::Recti measured = (shifted - ipr::Point2i(shiftX, shiftY)) & area;
        ipr::Image difference = ipr::Image::zeros(measured.size(), ipr::Depth::F32, 3);
        ipr::Image weight = ipr::Image::zeros(measured.size(), ipr::Depth::F32, 1);
        for (int y = 0; y < measured.height; ++y) {
            const float *in = zone.row<float>(y + measured.y) + measured.x;
            const float *inSource = zone.row<float>(y + measured.y + shiftY) + measured.x + shiftX;
            const ipr::Vec3f *here = rgb.row<ipr::Vec3f>(y + measured.y) + measured.x;
            const ipr::Vec3f *there = rgb.row<ipr::Vec3f>(y + measured.y + shiftY) + measured.x + shiftX;
            const Presence photoHere(present, y + measured.y, measured.x);
            const Presence photoThere(present, y + measured.y + shiftY, measured.x + shiftX);
            ipr::Vec3f *outDifference = difference.mutableRow<ipr::Vec3f>(y);
            float *outWeight = weight.mutableRow<float>(y);
            for (int x = 0; x < measured.width; ++x) {
                if (in[x] <= zoneEdge && inSource[x] <= zoneEdge && photoHere[x] && photoThere[x]) {
                    outDifference[x] = here[x] - there[x];
                    outWeight[x] = 1.0f;
                }
            }
        }
        const double sigma = std::max(2.0, healBlurOfZone * std::max(box.width, box.height));
        difference = ipr::gaussianBlurred(difference, sigma, ipr::BlurBorder::LastPixel);
        weight = ipr::gaussianBlurred(weight, sigma, ipr::BlurBorder::LastPixel);
        for (int y = 0; y < box.height; ++y) {
            ipr::Vec3f *out = result.mutableRow<ipr::Vec3f>(y);
            for (int x = 0; x < box.width; ++x) {
                const ipr::Point2i p(box.x + x - measured.x, box.y + y - measured.y);
                if (p.x < 0 || p.y < 0 || p.x >= measured.width || p.y >= measured.height)
                    continue;
                const float amount = weight.row<float>(p.y)[p.x];
                if (amount > 1e-4f)
                    out[x] += difference.row<ipr::Vec3f>(p.y)[p.x] * (1.0f / amount);
            }
        }
    }
    blendIn(rgb, zone, box, result, operation.opacity, present);
    return true;
}

constexpr float largestObjectMargin = 0.05f;   // of the canvas's long side
constexpr double farAway = 1e20;              // squared distance of a pixel no object reaches

// Squared distance to the nearest zero of f along a line (Felzenszwalb and Huttenlocher, 2012).
// v, z: work buffers of n and n + 1 values.
void squaredDistances(const double *f, int n, double *d, int *v, double *z)
{
    int k = 0;
    v[0] = 0;
    z[0] = -farAway;
    z[1] = farAway;
    for (int q = 1; q < n; ++q) {
        double s = ((f[q] + double(q) * q) - (f[v[k]] + double(v[k]) * v[k])) / (2.0 * (q - v[k]));
        while (s <= z[k]) {
            --k;
            s = ((f[q] + double(q) * q) - (f[v[k]] + double(v[k]) * v[k])) / (2.0 * (q - v[k]));
        }
        ++k;
        v[k] = q;
        z[k] = s;
        z[k + 1] = farAway;
    }
    k = 0;
    for (int q = 0; q < n; ++q) {
        while (z[k + 1] < q)
            ++k;
        d[q] = double(q - v[k]) * (q - v[k]) + f[v[k]];
    }
}

// The object, F32 of one channel in [0, 1], on this canvas; empty without its pixels.
ipr::Image objectCoverage(const Operation &operation, const ipr::Size &canvas)
{
    if (!operation.objectPixels || canvas.empty())
        return {};
    LocalAdjustments::Shape shape;
    shape.kind = LocalAdjustments::Kind::Object;
    shape.objectAsset = operation.objectAsset;
    shape.objectPixels = operation.objectPixels;
    LocalAdjustments::Mask mask;
    mask.shapes.push_back(std::move(shape));
    const ipr::Image object = LocalAdjustments::coverage(mask, canvas);
    return widened(object, operation.objectMargin * float(std::max(canvas.width, canvas.height)));
}

} // namespace

ipr::Image widened(const ipr::Image &object, float radius)
{
    if (object.empty() || object.depth() != ipr::Depth::F32 || object.channels() != 1 || !std::isfinite(radius))
        return {};
    const int width = object.width(), height = object.height();
    ipr::Image out = ipr::Image::zeros(object.size(), ipr::Depth::F32, 1);
    if (radius <= 0.0f) {
        ipr::parallelRows(height, [&](int first, int last) {
            for (int y = first; y < last; ++y) {
                const float *in = object.row<float>(y);
                float *row = out.mutableRow<float>(y);
                for (int x = 0; x < width; ++x)
                    row[x] = in[x] >= 0.5f ? 1.0f : 0.0f;
            }
        });
        return out;
    }
    // Exact Euclidean distance, columns then rows.
    std::vector<double> distance(size_t(width) * size_t(height));
    ipr::parallelRows(width, [&](int first, int last) {
        const std::size_t rows = std::size_t(height);
        std::vector<double> f(rows), d(rows), z(rows + 1);
        std::vector<int> v(rows);
        for (int x = first; x < last; ++x) {
            for (int y = 0; y < height; ++y)
                f[size_t(y)] = object.row<float>(y)[x] >= 0.5f ? 0.0 : farAway;
            squaredDistances(f.data(), height, d.data(), v.data(), z.data());
            for (int y = 0; y < height; ++y)
                distance[size_t(y) * size_t(width) + size_t(x)] = d[size_t(y)];
        }
    });
    const double outer = double(radius) + 1.0;
    ipr::parallelRows(height, [&](int first, int last) {
        const std::size_t columns = std::size_t(width);
        std::vector<double> d(columns), z(columns + 1);
        std::vector<int> v(columns);
        for (int y = first; y < last; ++y) {
            double *line = distance.data() + size_t(y) * size_t(width);
            squaredDistances(line, width, d.data(), v.data(), z.data());
            float *row = out.mutableRow<float>(y);
            for (int x = 0; x < width; ++x) {
                const double reach = std::sqrt(d[size_t(x)]);
                row[x] = reach <= radius ? 1.0f : reach < outer ? float(outer - reach) : 0.0f;
            }
        }
    });
    return out;
}

bool hasZone(const Operation &operation)
{
    return !operation.strokes.empty() || operation.objectPixels;
}

std::vector<QString> objectAssets(const Operations &operations)
{
    std::vector<QString> names;
    for (const Operation &operation : operations)
        if (!operation.objectAsset.isEmpty() &&
            std::find(names.begin(), names.end(), operation.objectAsset) == names.end())
            names.push_back(operation.objectAsset);
    return names;
}

void attachObjectPixels(Operations &operations,
                        const std::function<std::shared_ptr<const ipr::Image>(const QString &)> &lookup)
{
    for (Operation &operation : operations) {
        if (operation.objectAsset.isEmpty()) {
            operation.objectPixels.reset();
            continue;
        }
        auto pixels = lookup ? lookup(operation.objectAsset) : nullptr;
        const bool usable = pixels && !pixels->empty() && pixels->depth() == ipr::Depth::U8 && pixels->channels() == 1;
        operation.objectPixels = usable ? std::move(pixels) : nullptr;
    }
}

bool objectMissing(const Operations &operations)
{
    return std::any_of(operations.cbegin(), operations.cend(), [](const Operation &operation) {
        return !operation.objectAsset.isEmpty() && !operation.objectPixels;
    });
}

bool operator==(const Operation &a, const Operation &b)
{
    return a.frame == b.frame && a.kind == b.kind && a.visible == b.visible && a.opacity == b.opacity &&
           a.source == b.source && a.strokes == b.strokes && a.objectAsset == b.objectAsset &&
           a.objectMargin == b.objectMargin;
}

bool bound(Operations &operations)
{
    if (int(operations.size()) > mostOperations)
        return false;
    for (Operation &operation : operations) {
        if (!Geometry::bound(operation.frame) || !std::isfinite(operation.opacity) || !std::isfinite(operation.source.x) || !std::isfinite(operation.source.y) ||
            int(operation.strokes.size()) > mostStrokesPerOperation || !std::isfinite(operation.objectMargin) ||
            (!operation.objectAsset.isEmpty() && !LocalAdjustments::validAssetName(operation.objectAsset)))
            return false;
        operation.opacity = std::clamp(operation.opacity, 0.0f, 1.0f);
        operation.objectMargin = std::clamp(operation.objectMargin, 0.0f, largestObjectMargin);
        operation.source.x = std::clamp(operation.source.x, -1.0f, 1.0f);
        operation.source.y = std::clamp(operation.source.y, -1.0f, 1.0f);
        for (LocalAdjustments::BrushStroke &stroke : operation.strokes) {
            if (!std::isfinite(stroke.size) || !std::isfinite(stroke.feather) || !std::isfinite(stroke.flow) ||
                int(stroke.points.size()) > mostPointsPerStroke)
                return false;
            stroke.size = std::clamp(stroke.size, 0.0f, 1.0f);   // drawn at half a pixel at least
            stroke.feather = std::clamp(stroke.feather, 0.0f, 1.0f);
            stroke.flow = 1.0f;
            for (ipr::Point2f &point : stroke.points) {
                if (!std::isfinite(point.x) || !std::isfinite(point.y))
                    return false;
                point.x = std::clamp(point.x, -1.0f, 2.0f);
                point.y = std::clamp(point.y, -1.0f, 2.0f);
            }
        }
    }
    return true;
}

bool active(const Operations &operations)
{
    return std::any_of(operations.cbegin(), operations.cend(), [](const Operation &operation) {
        return operation.visible && operation.opacity > 0.0f && hasZone(operation);
    });
}

ipr::Image coverage(const Operation &operation, const ipr::Size &canvas)
{
    LocalAdjustments::Shape shape;
    shape.kind = LocalAdjustments::Kind::Brush;
    shape.strokes = operation.strokes;
    LocalAdjustments::Mask mask;
    mask.shapes.push_back(std::move(shape));
    ipr::Image zone = LocalAdjustments::coverage(mask, canvas);
    ipr::Image object = objectCoverage(operation, canvas);
    if (object.empty())
        return zone;
    if (zone.empty() || zone.size() != object.size())
        return object;
    return ipr::mapped(zone, object, [](float a, float b) { return std::max(a, b); });
}

namespace {
LocalAdjustments::Mask asMask(const Operation &operation)
{
    LocalAdjustments::Mask mask;
    mask.frame = operation.frame;
    LocalAdjustments::Shape shape;
    shape.kind = LocalAdjustments::Kind::Brush;
    shape.strokes = operation.strokes;
    mask.shapes.push_back(std::move(shape));
    return mask;
}
}

ipr::Image canvasCoverage(const Operation &operation, const Geometry::Settings &geometry, const ipr::Size &source)
{
    ipr::Image zone = LocalAdjustments::canvasCoverage(asMask(operation), geometry, source);
    if (!operation.objectPixels)
        return zone;
    ipr::Image object = Geometry::reframe(objectCoverage(operation, Geometry::canvasSize(operation.frame, source)),
                                                operation.frame, geometry, source);
    if (object.empty())
        return zone;
    if (zone.empty() || zone.size() != object.size())
        return object;
    return ipr::mapped(zone, object, [](float a, float b) { return std::max(a, b); });
}

namespace {
bool validPresence(const ipr::Image &present, const ipr::Size &size)
{
    return present.empty() || (present.size() == size && present.depth() == ipr::Depth::F32 && present.channels() == 1);
}
}

int applyOnCanvas(ipr::Image &rgb, const Operations &operations, const Geometry::Settings &geometry, const ipr::Size &source,
                  const ipr::Image &present)
{
    if (rgb.empty() || rgb.depth() != ipr::Depth::F32 || rgb.channels() != 3 || source.empty()) return 0;
    int notDone = 0;
    const auto current = Geometry::homography(geometry, source);
    for (const auto &operation : operations) {
        if (!operation.visible || operation.opacity <= 0 || !hasZone(operation)) continue;
        if (current == Geometry::homography(operation.frame, source)) {
            notDone += apply(rgb, {operation}, present);
            continue;
        }
        const auto before = Geometry::reframe(rgb, geometry, operation.frame, source);
        // The creation frame may look beyond the canvas, where nothing is.
        const auto inFrame = Geometry::reframe(present.empty() ? ipr::filled(rgb.size(), ipr::Depth::F32, 1, 1.0) : present.share(),
                                               geometry, operation.frame, source);
        if (before.empty() || inFrame.size() != before.size()) { ++notDone; continue; }
        auto corrected = before.clone();
        const int failed = apply(corrected, {operation}, inFrame);
        if (failed) { notDone += failed; continue; }
        const auto delta = ipr::mapped(corrected, before, [](float a, float b) { return a-b; });
        const auto projected = Geometry::reframe(delta, operation.frame, geometry, source);
        if (projected.empty() || projected.size() != rgb.size()) { ++notDone; continue; }
        ipr::parallelRows(rgb.height(), [&](int first, int last) {
            for (int y=first; y<last; ++y) {
                auto *out = rgb.mutableRow<ipr::Vec3f>(y);
                const auto *change = projected.row<ipr::Vec3f>(y);
                const Presence photo(present, y);
                for (int x=0; x<rgb.width(); ++x)
                    if (change[x] != ipr::Vec3f(0,0,0) && photo[x]) out[x] += change[x];
            }
        });
    }
    return notDone;
}

ipr::Point2f suggestSourceOnCanvas(const ipr::Image &rgb, const Operation &operation,
                                  const Geometry::Settings &geometry, const ipr::Size &source, const ipr::Image &present)
{
    if (rgb.empty())
        return {0.0f, 0.0f};
    return suggestSource(Geometry::reframe(rgb, geometry, operation.frame, source), operation,
                         Geometry::reframe(present.empty() ? ipr::filled(rgb.size(), ipr::Depth::F32, 1, 1.0) : present.share(),
                                           geometry, operation.frame, source));
}

int apply(ipr::Image &rgb, const Operations &operations, const ipr::Image &present)
{
    if (rgb.empty() || !(rgb.depth() == ipr::Depth::F32 && rgb.channels() == 3) || !validPresence(present, rgb.size()))
        return 0;
    int notDone = 0;
    for (const Operation &operation : operations) {
        if (!operation.visible || operation.opacity <= 0.0f || !hasZone(operation))
            continue;
        const ipr::Image zone = coverage(operation, rgb.size());
        const ipr::Recti box = zoneOf(zone);
        if (box.empty())
            continue;
        const bool done = operation.kind == Kind::Remove ? removeZone(rgb, zone.share(), box, operation, present)
                                                         : copyZone(rgb, zone, box, operation, present);
        if (!done)
            ++notDone;
    }
    return notDone;
}

ipr::Point2f suggestSource(const ipr::Image &rgb, const Operation &operation, const ipr::Image &present)
{
    if (rgb.empty() || !(rgb.depth() == ipr::Depth::F32 && rgb.channels() == 3) || !hasZone(operation) ||
        !validPresence(present, rgb.size()))
        return {0.0f, 0.0f};
    const ipr::Image zone = coverage(operation, rgb.size());
    const ipr::Recti box = zoneOf(zone);
    if (box.empty())
        return {0.0f, 0.0f};

    // The zone's surroundings: what the source must match.
    const int ring = std::max(4, std::max(box.width, box.height) / 4);
    const ipr::Recti around = ipr::Recti(box.x - ring, box.y - ring, box.width + 2 * ring, box.height + 2 * ring) & ipr::Recti(0, 0, rgb.width(), rgb.height());
    const ipr::PixelReader<ipr::Vec3f> pixel(rgb);
    const ipr::PixelReader<float> zoneAt(zone);
    std::vector<ipr::Point2i> samples;
    const int stride = std::max(1, int(std::sqrt(double(around.area()) / suggestionSamples)));
    for (int y = around.y; y < around.y + around.height; y += stride)
        for (int x = around.x; x < around.x + around.width; x += stride)
            if (zoneAt(y, x) <= zoneEdge && Presence(present, y)[x])
                samples.emplace_back(x, y);
    if (samples.empty())
        return {0.0f, 0.0f};

    const int reachStep = std::max(2, std::max(box.width, box.height) / 2);
    const ipr::Recti whole(0, 0, rgb.width(), rgb.height());
    float bestCost = std::numeric_limits<float>::max();
    ipr::Point2i best(0, 0);
    for (int stepY = -suggestionSteps; stepY <= suggestionSteps; ++stepY) {
        for (int stepX = -suggestionSteps; stepX <= suggestionSteps; ++stepX) {
            const ipr::Point2i shift(stepX * reachStep, stepY * reachStep);
            const ipr::Recti moved = box + shift;
            // The source must be real, and not the zone itself.
            if ((moved & whole) != moved || (moved & box).area() > 0)
                continue;
            float sum = 0.0f;
            int count = 0;
            bool usable = true;
            for (const ipr::Point2i &sample : samples) {
                const ipr::Point2i there = sample + shift;
                if (!whole.contains(there))
                    continue;
                const ipr::Vec3f &value = pixel(there.y, there.x);
                if (!Presence(present, there.y)[there.x] || zoneAt(there.y, there.x) > zoneEdge) {
                    usable = false;
                    break;
                }
                const ipr::Vec3f &here = pixel(sample.y, sample.x);
                sum += std::abs(std::sqrt(std::max(0.0f, here[1])) - std::sqrt(std::max(0.0f, value[1])));
                ++count;
            }
            if (!usable || count * 2 < int(samples.size()))
                continue;
            // Among equals, the closest: the light is likelier to be the same.
            const float distance = float(std::hypot(shift.x, shift.y)) / float(std::max(rgb.width(), rgb.height()));
            const float cost = sum / float(count) + 0.02f * distance;
            if (cost < bestCost) {
                bestCost = cost;
                best = shift;
            }
        }
    }
    return {float(best.x) / float(rgb.width()), float(best.y) / float(rgb.height())};
}

void appendKey(QDataStream &stream, const Operations &operations)
{
    if (!active(operations))
        return;
    stream << qint32(operations.size());
    for (const Operation &operation : operations) {
        if (!operation.visible || operation.opacity <= 0.0f)
            continue;
        const auto &g = operation.frame;
        stream << qint32(g.quarterTurns) << g.flipHorizontal << g.flipVertical << g.rotation
               << qint32(g.vertical) << qint32(g.horizontal) << qint32(g.aspect) << qint32(g.scale)
               << qint32(g.offsetX) << qint32(g.offsetY);
        stream << qint32(operation.kind) << operation.opacity << operation.source.x << operation.source.y << qint32(operation.strokes.size());
        stream << operation.objectAsset << operation.objectMargin << bool(operation.objectPixels);
        for (const LocalAdjustments::BrushStroke &stroke : operation.strokes) {
            stream << stroke.size << stroke.feather << qint32(stroke.points.size());
            for (const ipr::Point2f &point : stroke.points)
                stream << point.x << point.y;
        }
    }
}

QString kindName(Kind kind)
{
    switch (kind) {
    case Kind::Remove: return QStringLiteral("remove");
    case Kind::Heal: return QStringLiteral("heal");
    case Kind::Clone: return QStringLiteral("clone");
    }
    return {};
}

bool kindNamed(const QString &name, Kind &kind)
{
    for (const Kind candidate : {Kind::Remove, Kind::Heal, Kind::Clone}) {
        if (kindName(candidate) == name) {
            kind = candidate;
            return true;
        }
    }
    return false;
}

QVariantList describe(const Operations &operations)
{
    QVariantList list;
    for (const Operation &operation : operations) {
        QVariantMap entry;
        entry.insert(QStringLiteral("kind"), kindName(operation.kind));
        entry.insert(QStringLiteral("visible"), operation.visible);
        entry.insert(QStringLiteral("opacity"), double(operation.opacity));
        entry.insert(QStringLiteral("strokes"), int(operation.strokes.size()));
        entry.insert(QStringLiteral("object"), !operation.objectAsset.isEmpty());
        entry.insert(QStringLiteral("objectMargin"), double(operation.objectMargin));
        entry.insert(QStringLiteral("missing"), !operation.objectAsset.isEmpty() && !operation.objectPixels);
        entry.insert(QStringLiteral("sourceX"), double(operation.source.x));
        entry.insert(QStringLiteral("sourceY"), double(operation.source.y));
        ipr::Point2f centre(0.5f, 0.5f);
        qint64 points = 0;
        ipr::Point2d sum(0.0, 0.0);
        for (const LocalAdjustments::BrushStroke &stroke : operation.strokes) {
            for (const ipr::Point2f &point : stroke.points) {
                sum += ipr::Point2d(point);
                ++points;
            }
        }
        if (points > 0)
            centre = ipr::Point2f(float(sum.x / double(points)), float(sum.y / double(points)));
        else if (const ipr::Image *object = operation.objectPixels.get()) {
            // The object's centre, from a sample of its pixels.
            const int stride = std::max(1, std::max(object->width(), object->height()) / 256);
            for (int y = 0; y < object->height(); y += stride) {
                const std::uint8_t *row = object->row<std::uint8_t>(y);
                for (int x = 0; x < object->width(); x += stride) {
                    if (row[x] >= 128) {
                        sum += ipr::Point2d((x + 0.5) / object->width(), (y + 0.5) / object->height());
                        ++points;
                    }
                }
            }
            if (points > 0)
                centre = ipr::Point2f(float(sum.x / double(points)), float(sum.y / double(points)));
        }
        entry.insert(QStringLiteral("centerX"), double(centre.x));
        entry.insert(QStringLiteral("centerY"), double(centre.y));
        list.append(entry);
    }
    return list;
}

QVariantList describeOnCanvas(const Operations &operations, const Geometry::Settings &geometry, const ipr::Size &source)
{
    auto list = describe(operations);
    LocalAdjustments::Masks masks;
    for (const auto &operation : operations) masks.push_back(asMask(operation));
    const auto frames = LocalAdjustments::describeOnCanvas(masks, geometry, source);
    for (qsizetype i=0; i<list.size(); ++i) {
        auto entry = list[i].toMap(); const auto frame = frames[i].toMap();
        for (const auto &key : {QStringLiteral("frameToCanvas"),QStringLiteral("canvasToFrame"),QStringLiteral("frameAspect")})
            if (frame.contains(key)) entry.insert(key, frame.value(key));
        list[i] = entry;
    }
    return list;
}

} // namespace Retouch
