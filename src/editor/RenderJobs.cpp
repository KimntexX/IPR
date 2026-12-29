#include "RenderJobs.h"

#include "Pixels.h"
#include "SystemMemory.h"

#include <QCoreApplication>
#include <QScopeGuard>
#include <QVariantMap>

namespace RenderJobs {
namespace {

quint64 processingPeak(const ColorPipeline::WorkingImage &source)
{
    return SystemMemory::estimateProcessingPeak(quint64(source.linearRgba.width()) * quint64(source.linearRgba.height()));
}

} // namespace

Composed withTransientShapes(Settings settings, int refinedMask, const MaskRaster::Correction &refinement,
                             const ObjectProposal &proposal)
{
    Composed composed;
    if (refinedMask >= 0 && refinedMask < int(settings.localMasks.size())) {
        LocalAdjustments::Shape shape;
        shape.kind = LocalAdjustments::Kind::RasterCorrection;
        shape.raster = refinement;
        settings.localMasks[size_t(refinedMask)].shapes.push_back(std::move(shape));
    }
    if (proposal.pixels) {
        // A name per proposal: the render's caches tell one proposal from the next.
        const QString name = QStringLiteral("proposal-%1").arg(proposal.serial);
        LocalAdjustments::Shape shape;
        shape.kind = LocalAdjustments::Kind::Object;
        shape.objectAsset = name;
        shape.objectPixels = proposal.pixels;
        using Target = ObjectProposal::Target;
        if (proposal.target == Target::Mask && proposal.mask >= 0 && proposal.mask < int(settings.localMasks.size())) {
            settings.localMasks[size_t(proposal.mask)].shapes.push_back(std::move(shape));
            composed.maskOverlay = proposal.mask;
        } else if (proposal.target == Target::Mask && proposal.mask < 0) {
            LocalAdjustments::Mask created;   // no values yet: only its zone shows
            created.frame = proposal.frame;
            created.shapes.push_back(std::move(shape));
            settings.localMasks.push_back(std::move(created));
            composed.maskOverlay = int(settings.localMasks.size()) - 1;
        } else if (proposal.target == Target::Retouch) {
            Retouch::Operation operation;
            operation.frame = proposal.frame;
            operation.kind = proposal.retouchKind;
            operation.visible = false;   // its zone shows; nothing is filled before it is applied
            operation.objectAsset = name;
            operation.objectPixels = proposal.pixels;
            settings.retouches.push_back(std::move(operation));
            composed.retouchOverlay = int(settings.retouches.size()) - 1;
        }
    }
    composed.settings = std::move(settings);
    return composed;
}

RenderChain::Preview preview(const PreviewRequest &request, ImageCacheController &controller, RenderStageCache &stages)
{
    const auto admission = controller.acquire({}, processingPeak(*request.source), false).takeResult();
    if (!admission.reservation) { RenderChain::Preview result; result.error = admission.error; return result; }
    const auto release = qScopeGuard([&] { controller.release(admission.reservation); });
    auto result = RenderChain::preview(*request.source, request.settings, request.includeOriginal, request.pixelScale,
                                       &stages, request.pointColorOverlay, request.maskOverlay, request.wholeCanvas,
                                       request.retouchOverlay, request.original.get(), request.display.get());
    return request.fastGeometry ? RenderChain::displaySized(std::move(result), request.displaySize) : result;
}

RenderChain::Preview detail(const ColorPipeline::WorkingImage &source, const Settings &settings,
                            ImageCacheController &controller, const DisplayColor::Profile *display)
{
    const auto admission = controller.acquire({}, processingPeak(source), false).takeResult();
    if (!admission.reservation) { RenderChain::Preview result; result.error = admission.error; return result; }
    const auto release = qScopeGuard([&] { controller.release(admission.reservation); });
    // The export's render: full resolution, no stage cache, no overlay.
    return RenderChain::preview(source, settings, false, 1.0, nullptr, -1, -1, false, -1, nullptr, display);
}

ipr::Recti detailCrop(const Geometry::Settings &geometry, ipr::Size sourceSize)
{
    const ipr::Size canvas = Geometry::canvasSize(geometry, sourceSize);
    return Geometry::hasCrop(geometry) ? Geometry::cropRect(geometry, canvas) : ipr::Recti(0, 0, canvas.width, canvas.height);
}

Tile tile(const ColorPipeline::WorkingImage &source, const Settings &settings, const ipr::Recti &region,
          const std::optional<RenderChain::WholeMeasures> &measures, const DisplayColor::Profile *display)
{
    Tile result;
    RenderChain::WholeMeasures used;
    if (measures) {
        used = *measures;
    } else if (RenderChain::measureWhole(source, settings, used)) {
        result.measures = used;
    } else {
        result.error = QCoreApplication::translate("RenderJobs", "mesure de l'image entière impossible");
        return result;
    }
    const ColorPipeline::WorkingImage part = RenderChain::workingRegion(source, settings, region, used);
    QString error;
    if (!part.isNull())
        result.image = ColorPipeline::toDisplay(part, display, &error);
    if (result.image.isNull())
        result.error = error.isEmpty() ? QCoreApplication::translate("RenderJobs", "rendu de la tuile impossible") : error;
    return result;
}

Tile originalTile(const ColorPipeline::WorkingImage &source, const Geometry::Settings &geometry,
                  const ipr::Recti &region, const std::optional<std::vector<float>> &floor,
                  const DisplayColor::Profile *display)
{
    Tile result;
    std::vector<float> used;
    if (floor) {
        used = *floor;
    } else if (Geometry::resamples(geometry)) {
        used = Geometry::warpFloor(ipr::withoutAlpha(source.linearRgba));
        result.originalFloor = used;
    }
    const ColorPipeline::WorkingImage part = RenderChain::originalRegion(source, geometry, region, used);
    QString error;
    if (!part.isNull())
        result.image = ColorPipeline::toDisplay(part, display, &error);
    if (result.image.isNull())
        result.error = error.isEmpty() ? QCoreApplication::translate("RenderJobs", "rendu de la tuile impossible") : error;
    return result;
}

QVariantList tileList(const std::vector<DetailTiles::Tile> &tiles, ipr::Size view, const QString &prefix,
                      const QString &query)
{
    QVariantList list;
    for (const DetailTiles::Tile &tile : tiles) {
        const ipr::Recti rect = DetailTiles::rectOf(tile, view);
        list.append(QVariantMap{{QStringLiteral("x"), rect.x}, {QStringLiteral("y"), rect.y},
                                {QStringLiteral("width"), rect.width}, {QStringLiteral("height"), rect.height},
                                {QStringLiteral("source"), QStringLiteral("image://editor/%1-%2-%3?%4")
                                     .arg(prefix).arg(tile.column).arg(tile.row).arg(query)}});
    }
    return list;
}

} // namespace RenderJobs
