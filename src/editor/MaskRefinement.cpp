#include "MaskRefinement.h"
#include "GesturePrompt.h"
#include "GuideRefinement.h"

#include <QCoreApplication>
#include <QDebug>
#include <algorithm>
#include <stdexcept>

namespace MaskRefinement {
namespace {

// SAM guided by the gesture over the area around it; 0 or 1 per pixel, like the guide.
// Empty when cancelled; throws with the reason when the model cannot answer.
std::vector<std::uint8_t> modelMask(ipr::neural::ObjectSegmenter &segmenter, const ipr::neural::Rgb8Image &image,
                                    const ipr::neural::BinaryMask &guide, const std::function<bool()> &stopped)
{
    using namespace ipr::neural;
    const auto area = gestureArea(guide);
    if (!area)
        throw std::invalid_argument("empty gesture");
    // Mask and anchors, best alternative: the least regressions of the beta model on the 32
    // development gestures (docs/validation/raw/b5-gesture-prompt-choice-v001-*.json).
    auto prompt = gesturePrompt(image, guide, *area, GesturePromptKind::Mask);
    prompt.answer = GestureAnswer::BestAlternative;
    const auto analysis = segmenter.analyse(prompt.view, stopped);
    if (analysis.status == SegmentationStatus::Cancelled || stopped())
        return {};
    if (!analysis)
        throw std::runtime_error(analysis.error);
    const auto answer = segmenter.segment(*analysis.embedding, prompt.request);
    if (!answer)
        throw std::runtime_error(answer.error);
    auto mask = gestureMask(answer, prompt, guide).values;
    for (auto &value : mask) value = value ? 1 : 0;
    return mask;
}

} // namespace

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
                 const std::function<bool()> &cancelled, const SegmenterProvider &segmenter)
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
    // Detection model first, when authorised and loaded; the edge refinement otherwise.
    if (const auto model = segmenter ? segmenter() : nullptr) {
        const std::size_t width = std::size_t(size.width), height = std::size_t(size.height);
        ipr::neural::Rgb8Image image{width, height, std::move(rgb)};
        const ipr::neural::BinaryMask gesture{width, height, guide};
        std::vector<std::uint8_t> refined;
        try {
            refined = modelMask(*model, image, gesture, stopped);
        } catch (const std::exception &failure) {
            qWarning() << "Detection model unavailable for this gesture, edge refinement used:" << failure.what();
        }
        rgb = std::move(image.values);   // back to the edge refinement if needed
        if (stopped())
            return {};
        if (!refined.empty()) {
            if (refined == guide)
                return error("Aucune correction proposée par le modèle de détection.");
            auto correction = MaskRaster::difference(size, guide, refined);
            if (!MaskRaster::valid(correction))
                return error("La correction calculée dépasse la taille prise en charge.");
            return {std::move(correction), {}, true};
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
