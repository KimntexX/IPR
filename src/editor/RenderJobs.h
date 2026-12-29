#ifndef IPR_EDITOR_RENDERJOBS_H
#define IPR_EDITOR_RENDERJOBS_H

#include "ColorPipeline.h"
#include "DetailTiles.h"
#include "EditRecipe.h"
#include "ImageCacheController.h"
#include "MaskRaster.h"
#include "RenderChain.h"
#include "RenderStageCache.h"

#include <QImage>
#include <QString>
#include <QVariantList>

#include <memory>
#include <optional>
#include <vector>

// The rendering work of the editor (palier E8 of plan-imageeditor-orchestrateur): what the preview,
// the full-resolution detail and its tiles compute, and the transient overlays the preview adds to
// the recipe. Stateless functions run in the editor's tasks; the editor keeps the tasks, their
// watchers, the revisions, the tile order and what the view shows.
namespace RenderJobs {

using Settings = EditRecipe::Settings;

// --- Preview ---

// An object chosen by clicks, shown before it is applied (B6).
struct ObjectProposal
{
    enum class Target { None, Mask, Retouch };
    Target target = Target::None;
    std::shared_ptr<const ipr::Image> pixels;   // null: no proposal
    quint64 serial = 0;                          // tells the render's caches one proposal from the next
    int mask = -1;                               // the mask it joins, -1 for a new one
    Geometry::Settings frame;                    // the canvas it was chosen on
    Retouch::Kind retouchKind = Retouch::Kind::Remove;
};
// The recipe the preview renders: the user's, with the refinement under way on `refinedMask` and
// the object proposal. The overlays show the zones they touch, or -1.
struct Composed
{
    Settings settings;
    int maskOverlay = -1;
    int retouchOverlay = -1;
};
Composed withTransientShapes(Settings settings, int refinedMask, const MaskRaster::Correction &refinement,
                             const ObjectProposal &proposal);

struct PreviewRequest
{
    std::shared_ptr<const ColorPipeline::WorkingImage> source;
    std::shared_ptr<const ColorPipeline::WorkingImage> original;   // the before view's source, else the source
    Settings settings;
    bool includeOriginal = false;
    double pixelScale = 1.0;
    int pointColorOverlay = -1, maskOverlay = -1, retouchOverlay = -1;
    bool wholeCanvas = false;
    bool fastGeometry = false;       // a lighter proxy during a geometry gesture, shown at displaySize
    ipr::Size displaySize;
    std::shared_ptr<const DisplayColor::Profile> display;   // the monitor the images are for; null: sRGB
};
// The preview under a memory reservation, through the stage cache.
RenderChain::Preview preview(const PreviewRequest &request, ImageCacheController &controller, RenderStageCache &stages);

// --- Detail at full resolution ---

// The export's render of the whole photo: full resolution, no stage cache, no overlay.
RenderChain::Preview detail(const ColorPipeline::WorkingImage &source, const Settings &settings,
                            ImageCacheController &controller, const DisplayColor::Profile *display);

// The part of the canvas the detail shows: the crop, or the whole canvas.
ipr::Recti detailCrop(const Geometry::Settings &geometry, ipr::Size sourceSize);

// A tile of the detail, with what the next tiles of the same settings can reuse.
struct Tile
{
    QImage image;
    std::optional<RenderChain::WholeMeasures> measures;   // measured for this tile, to keep
    std::optional<std::vector<float>> originalFloor;      // measured for an original tile, to keep
    QString error;
};
// A tile of the edited photo; `measures` are the whole image's, measured here when absent.
Tile tile(const ColorPipeline::WorkingImage &source, const Settings &settings, const ipr::Recti &region,
          const std::optional<RenderChain::WholeMeasures> &measures, const DisplayColor::Profile *display);
// A tile of the original, framed as the photo; `floor` is the warp floor, measured here when absent.
Tile originalTile(const ColorPipeline::WorkingImage &source, const Geometry::Settings &geometry,
                  const ipr::Recti &region, const std::optional<std::vector<float>> &floor,
                  const DisplayColor::Profile *display);

// For QML: each tile's place in the view and its image address, `prefix-column-row` + `query`.
QVariantList tileList(const std::vector<DetailTiles::Tile> &tiles, ipr::Size view, const QString &prefix,
                      const QString &query);

} // namespace RenderJobs

#endif // IPR_EDITOR_RENDERJOBS_H
