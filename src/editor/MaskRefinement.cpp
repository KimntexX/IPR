#include "MaskRefinement.h"
#include "GuideRefinement.h"

#include <QCoreApplication>
#include <algorithm>

namespace MaskRefinement {

bool eligible(const LocalAdjustments::Mask &mask)
{
    using LocalAdjustments::Kind;
    bool hasGuide = false;
    for (const auto &shape : mask.shapes) {
        if (shape.kind == Kind::Brush) {
            hasGuide |= !shape.strokes.empty();
        } else if (shape.kind == Kind::Polygon) {
            hasGuide |= shape.polygon.size() >= 3;
        } else if (shape.kind != Kind::RasterCorrection) {
            return false;
        }
    }
    return hasGuide;
}

Proposal propose(const ColorPipeline::WorkingImage &source, const LocalAdjustments::Mask &mask,
                 const std::function<bool()> &cancelled)
{
    const auto stopped = [&] { return cancelled && cancelled(); };
    const auto error = [](const char *text) { return Proposal{{}, QCoreApplication::translate("MaskRefinement", text)}; };
    if (source.isNull() || !eligible(mask) || stopped())
        return {};
    const auto size = source.linearRgba.size();
    std::vector<std::uint8_t> guide(size_t(size.width) * size.height);
    {
        const auto coverage = LocalAdjustments::canvasCoverage(mask, {}, size);
        if (coverage.empty() || coverage.size() != size)
            return error("Impossible de préparer la zone à affiner.");
        bool inside = false, outside = false;
        for (int y = 0; y < size.height; ++y) {
            if (stopped())
                return {};
            const auto row = coverage.row<float>(y);
            for (int x = 0; x < size.width; ++x) {
                const bool value = row[x] >= 0.5f;
                guide[size_t(y) * size.width + x] = value;
                inside |= value;
                outside |= !value;
            }
        }
        if (!inside || !outside)
            return error("Tracez une zone qui couvre une partie de l’image.");
    }
    std::vector<std::uint8_t> rgb(guide.size() * 3);
    {
        const auto image = ColorPipeline::toSrgb(source, ColorPipeline::OutputFormat::Preview8Bit)
                               .convertToFormat(QImage::Format_RGB888);
        if (image.isNull() || image.width() != size.width || image.height() != size.height)
            return error("Impossible de préparer les couleurs de l’image pour l’affinage.");
        const size_t rowBytes = size_t(size.width) * 3;
        for (int y = 0; y < size.height; ++y) {
            if (stopped())
                return {};
            std::copy_n(image.constScanLine(y), rowBytes, rgb.data() + size_t(y) * rowBytes);
        }
    }
    auto result = GuideRefinement::refine(
        {rgb.data(), rgb.size(), guide.data(), guide.size(), size.width, size.height}, stopped);
    if (stopped() || result.status == GuideRefinement::Status::Cancelled)
        return {};
    if (result.status != GuideRefinement::Status::Completed)
        return error("Impossible de calculer l’affinage.");
    if (guide == result.mask)
        return error("Aucune correction de contour proposée.");
    auto correction = MaskRaster::difference(size, guide, result.mask);
    if (!MaskRaster::valid(correction))
        return error("La correction calculée dépasse la taille prise en charge.");
    return {std::move(correction), {}};
}

} // namespace MaskRefinement
