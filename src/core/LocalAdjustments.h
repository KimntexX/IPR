#ifndef IPR_CORE_LOCALADJUSTMENTS_H
#define IPR_CORE_LOCALADJUSTMENTS_H

#include "Geometry.h"
#include "LocalValues.h"
#include "MaskRaster.h"
#include "Types.h"

#include <QDataStream>
#include <QString>
#include <QVariantList>
#include <QVariantMap>
#include "Image.h"

#include <array>
#include <functional>
#include <memory>
#include <vector>

// The masks of an image (ADR-0021, B2). A mask is not an image laid over another: it is a
// zone, made of shapes, that carries its own values of the existing settings. They act in
// the processing chain: at each stage, a pixel takes the global value plus the masks' values
// weighted by their coverage. List order is organizational: masks add up, without blend modes.
//
// Shapes are vectors, in a fixed creation canvas of Geometry, anchored to the source before
// the crop, u and v in [0, 1] across the pixels' outer edges. They render the same at every
// resolution. Mask::frame maps this canvas to the source and the current geometry.
namespace LocalAdjustments {

enum class Kind { Linear, Radial, Brush, LuminanceRange, Triangle, Trapezoid, Polygon, RasterCorrection, Object };
enum class Combine { Add, Subtract, Intersect };

struct BrushStroke
{
    std::vector<ipr::Point2f> points;
    float size = 0.05f;      // radius, as a share of the canvas's long side
    float feather = 0.5f;    // share of the radius that fades, in [0, 1]
    float flow = 1.0f;       // coverage at the stroke's centre, in [0, 1]
};

// A click that designated an object: a point of the creation canvas, kept or excluded.
struct ObjectClick
{
    ipr::Point2f point;
    bool positive = true;
};

struct Shape
{
    Kind kind = Kind::Linear;
    Combine combine = Combine::Add;
    bool inverted = false;
    // Linear: whole effect before start, none after end.
    ipr::Point2f start{0.5f, 0.25f};
    ipr::Point2f end{0.5f, 0.75f};
    // Radial: an ellipse, its radii as shares of the canvas's width and height.
    ipr::Point2f center{0.5f, 0.5f};
    float radiusX = 0.25f;
    float radiusY = 0.25f;
    float angle = 0.0f;      // degrees, clockwise
    float feather = 0.5f;    // share of the radius that fades, in [0, 1]
    // Full widths perpendicular to start -> end, in shares of the canvas's
    // long side. A triangle always has zero width at its start.
    float startWidth = 0.12f;
    float endWidth = 0.4f;
    float diffusion = 0.0f;  // cone: axial attenuation towards end, in [0, 1]
    std::vector<BrushStroke> strokes;
    std::vector<ipr::Point2f> polygon;
    MaskRaster::Correction raster;
    // Luminance range: what the image shows before any edit, encoded as the eye reads it,
    // whole between low and high, fading over feather on each side. Alone it selects tones;
    // intersected with another shape, the tones of a zone.
    float rangeLow = 0.0f;
    float rangeHigh = 1.0f;
    float rangeFeather = 0.1f;
    // Object: a pixel mask proposed by a segmentation model on the creation canvas (B5 D4).
    // The recipe keeps the SHA-256 of its asset, stored beside the sidecar, and the clicks
    // that produced it. The pixels (U8, one channel, 255 inside, covering the whole canvas)
    // are attached when the recipe is opened; until then, or when the asset is lost, the
    // shape covers nothing and is reported missing.
    QString objectAsset;
    std::vector<ObjectClick> objectClicks;
    std::shared_ptr<const ipr::Image> objectPixels;
};

// In the units of the global sliders; see LocalValues.
using Values = std::array<float, LocalValues::ParameterCount>;

struct Mask
{
    Geometry::Settings frame; // creation canvas, fixed relative to the oriented source
    QString name;
    bool visible = true;
    float opacity = 1.0f;    // in [0, 1]
    std::vector<Shape> shapes;
    Values values{};
};

using Masks = std::vector<Mask>;

bool operator==(const ObjectClick &a, const ObjectClick &b);
bool operator==(const BrushStroke &a, const BrushStroke &b);
bool operator==(const Shape &a, const Shape &b);
bool operator==(const Mask &a, const Mask &b);

// Clamps every field to its range; false on a non-finite value, or beyond the limits a
// recipe keeps its size within.
bool bound(Masks &masks);

// Whether these masks change anything at all.
bool active(const Masks &masks);

// Assets the object shapes refer to, each once.
std::vector<QString> objectAssets(const Masks &masks);
// Attaches the pixels of every object shape from lookup (asset -> pixels, null when lost).
// Pixels that are not one channel of U8 are treated as lost.
void attachObjectPixels(Masks &masks, const std::function<std::shared_ptr<const ipr::Image>(const QString &)> &lookup);
// Whether an object shape has no pixels to show.
bool objectMissing(const Masks &masks);
// The name of an object asset: lowercase SHA-256 of its stored bytes.
bool validAssetName(const QString &name);

// Whether a shape reads the image: the caller then prepares its luminance.
bool usesLuminance(const Masks &masks);
// The luminance a range reads, from linear RGB (F32 of three channels): F32 of one channel, encoded in [0, 1].
ipr::Image rangeLuminance(const ipr::Image &linearRgb);

// Coverage in [0, 1] of a mask's shapes, F32 of one channel of this size; opacity and visibility apart.
// luminance: from rangeLuminance, of this size. Without it, a range covers nothing.
ipr::Image coverage(const Mask &mask, const ipr::Size &canvas, const ipr::Image &luminance = {});
// Reproject the fixed creation frame onto the current canvas; zero outside it.
ipr::Image canvasCoverage(const Mask &mask, const Geometry::Settings &geometry,
                         const ipr::Size &source, const ipr::Image &luminance = {});

// What the masks add per setting, for an image of this size. A setting no mask touches stays
// an empty map, so that its module keeps its global path.
LocalValues::Maps valueMaps(const Masks &masks, const ipr::Size &canvas, const ipr::Image &luminance = {});
LocalValues::Maps canvasValueMaps(const Masks &masks, const Geometry::Settings &geometry,
                                const ipr::Size &source, const ipr::Image &luminance = {});
// Add bidirectional frame/canvas maps to the UI description, without changing recipe data.
QVariantList describeOnCanvas(const Masks &masks, const Geometry::Settings &geometry, const ipr::Size &source);

// What a render's result depends on, for the cache keys.
void appendKey(QDataStream &stream, const Masks &masks);

// The names the recipe and the panel use. -1 for an unknown one.
QString parameterName(int parameter);
int parameterNamed(const QString &name);
QString kindName(Kind kind);
QString combineName(Combine combine);
bool kindNamed(const QString &name, Kind &kind);
bool combineNamed(const QString &name, Combine &combine);

// The masks as the panel reads them, strokes as a count.
QVariantList describe(const Masks &masks);
// Applies the fields present in values to a shape; false on a field of the wrong type.
bool setShapeFields(Shape &shape, const QVariantMap &values);

} // namespace LocalAdjustments

#endif // IPR_CORE_LOCALADJUSTMENTS_H
