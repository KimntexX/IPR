#include "DisplayColor.h"
#include "RenderJobs.h"

#include "controlled_memory.h"

#include <QColorSpace>
#include <QCoreApplication>
#include <QImage>
#include <QVariantMap>

#include <iostream>

namespace {

bool check(bool condition, const char *message)
{
    if (condition)
        return true;
    std::cerr << "FAILED: " << message << '\n';
    return false;
}

ColorPipeline::WorkingImage photo(int width, int height)
{
    QImage image(width, height, QImage::Format_RGBA8888);
    for (int y = 0; y < height; ++y)
        for (int x = 0; x < width; ++x)
            image.setPixelColor(x, y, QColor(40 + x % 180, 60 + y % 160, 120, 255));
    return ColorPipeline::fromSourceImage(image);
}

} // namespace

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    using Target = RenderJobs::ObjectProposal::Target;

    {
        // The refinement under way and an object proposal join the recipe the preview renders.
        RenderJobs::Settings settings;
        settings.localMasks.resize(2);
        MaskRaster::Correction correction;
        correction.source = QSize(8, 8);
        const auto none = RenderJobs::withTransientShapes(settings, -1, correction, {});
        if (!check(none.settings.localMasks.size() == 2 && none.settings.localMasks[0].shapes.empty() &&
                       none.maskOverlay == -1 && none.retouchOverlay == -1,
                   "nothing transient, nothing added")) return 1;
        const auto refined = RenderJobs::withTransientShapes(settings, 1, correction, {});
        const auto outside = RenderJobs::withTransientShapes(settings, 5, correction, {});
        if (!check(refined.settings.localMasks[1].shapes.size() == 1 &&
                       refined.settings.localMasks[1].shapes[0].kind == LocalAdjustments::Kind::RasterCorrection &&
                       outside.settings.localMasks[1].shapes.empty(),
                   "the refinement joins its mask, never another")) return 1;

        const auto pixels = std::make_shared<const ipr::Image>(ipr::Image::create({8, 8}, ipr::Depth::U8, 1));
        Geometry::Settings frame;
        frame.rotation = 4.0f;
        const auto onMask = RenderJobs::withTransientShapes(settings, -1, correction,
                                                            {Target::Mask, pixels, 7, 0, frame, Retouch::Kind::Remove});
        const auto newMask = RenderJobs::withTransientShapes(settings, -1, correction,
                                                             {Target::Mask, pixels, 8, -1, frame, Retouch::Kind::Remove});
        const auto retouch = RenderJobs::withTransientShapes(settings, -1, correction,
                                                             {Target::Retouch, pixels, 9, -1, frame, Retouch::Kind::Heal});
        if (!check(onMask.maskOverlay == 0 && onMask.settings.localMasks[0].shapes.size() == 1 &&
                       onMask.settings.localMasks[0].shapes[0].objectAsset == QStringLiteral("proposal-7"),
                   "a proposal on a mask joins it and shows its zone")) return 1;
        if (!check(newMask.maskOverlay == 2 && newMask.settings.localMasks.size() == 3 &&
                       newMask.settings.localMasks[2].frame.rotation == 4.0f,
                   "a proposal for a new mask makes it, on the canvas it was chosen on")) return 1;
        if (!check(retouch.retouchOverlay == 0 && retouch.settings.retouches.size() == 1 &&
                       !retouch.settings.retouches[0].visible && retouch.settings.retouches[0].kind == Retouch::Kind::Heal &&
                       retouch.maskOverlay == -1,
                   "a retouch proposal shows its zone and fills nothing")) return 1;
    }
    {
        // The detail's view: the crop, or the whole canvas.
        Geometry::Settings geometry;
        const ipr::Recti whole = RenderJobs::detailCrop(geometry, {300, 200});
        geometry.cropX = 0.1; geometry.cropY = 0.2; geometry.cropWidth = 0.5; geometry.cropHeight = 0.5;
        const ipr::Recti cropped = RenderJobs::detailCrop(geometry, {300, 200});
        if (!check(whole == ipr::Recti(0, 0, 300, 200) && cropped.x == 30 && cropped.y == 40 && cropped.width == 150 &&
                       cropped.height == 100,
                   "the detail shows the crop, else the whole canvas")) return 1;
    }
    {
        // Tiles listed for QML with their place and address.
        const std::vector<DetailTiles::Tile> tiles{{0, 0}, {1, 0}};
        const QVariantList list = RenderJobs::tileList(tiles, {4000, 1000}, QStringLiteral("tile"), QStringLiteral("revision=3"));
        if (!check(list.size() == 2 && list[0].toMap().value("x").toInt() == 0 &&
                       list[1].toMap().value("x").toInt() > 0 &&
                       list[1].toMap().value("source").toString() == QStringLiteral("image://editor/tile-1-0?revision=3"),
                   "each tile has its place and its address")) return 1;
    }
    {
        // Renders: the preview, the full-resolution detail and tiles of the photo and of the original.
        ImageCacheController controller(nullptr, controlledMemory);
        RenderStageCache stages;
        const auto source = std::make_shared<const ColorPipeline::WorkingImage>(photo(320, 200));
        RenderJobs::Settings settings;
        settings.brightness = 0.4f;
        RenderJobs::PreviewRequest request;
        request.source = source;
        request.settings = settings;
        request.includeOriginal = true;
        const auto preview = RenderJobs::preview(request, controller, stages);
        request.fastGeometry = true;
        request.displaySize = {160, 100};
        const auto fast = RenderJobs::preview(request, controller, stages);
        if (!check(preview.error.isEmpty() && preview.preview.size() == QSize(320, 200) && !preview.originalPreview.isNull() &&
                       fast.preview.size() == QSize(160, 100),
                   "the preview renders, at the display size during a geometry gesture")) return 1;
        const auto detail = RenderJobs::detail(*source, settings, controller, nullptr);
        if (!check(detail.error.isEmpty() && detail.preview.size() == QSize(320, 200), "the detail renders whole")) return 1;

        const ipr::Recti region(64, 32, 128, 96);
        const auto first = RenderJobs::tile(*source, settings, region, std::nullopt, nullptr);
        const auto next = RenderJobs::tile(*source, settings, region, first.measures, nullptr);
        if (!check(first.error.isEmpty() && first.image.size() == QSize(128, 96) && first.measures && !next.measures &&
                       next.image == first.image,
                   "a first tile measures the whole image, the next ones reuse it")) return 1;
        // The zoom's tiles are rendered for the monitor (#94).
        const auto p3 = DisplayColor::Profile::fromIcc(QColorSpace(QColorSpace::DisplayP3).iccProfile());
        const auto forP3 = RenderJobs::tile(*source, settings, region, first.measures, p3.get());
        if (!check(p3 && forP3.image.colorSpace() == p3->colorSpace() && first.image.colorSpace() == QColorSpace(QColorSpace::SRgb),
                   "a tile is rendered for the monitor's profile")) return 1;
        Geometry::Settings straight;
        const auto original = RenderJobs::originalTile(*source, straight, region, std::nullopt, nullptr);
        Geometry::Settings turned;
        turned.rotation = 3.0f;
        const auto rotated = RenderJobs::originalTile(*source, turned, region, std::nullopt, nullptr);
        if (!check(original.error.isEmpty() && original.image.size() == QSize(128, 96) && !original.originalFloor &&
                       rotated.originalFloor && !rotated.image.isNull(),
                   "an original tile measures the warp floor only when the framing resamples")) return 1;
    }
    std::cout << "render jobs tests passed\n";
    return 0;
}
