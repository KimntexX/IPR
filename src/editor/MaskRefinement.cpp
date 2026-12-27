#include "MaskRefinement.h"
#include "GesturePrompt.h"
#include "GuideRefinement.h"

#include <QCoreApplication>
#include <QDebug>
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace MaskRefinement {
namespace {

Proposal failure(const QString &reason)
{
    return Proposal{{}, reason, false, {}};
}

// The clicks of the mask's canvas, normalized on the photo; one that leaves it is dropped.
std::vector<ipr::neural::Click> photoClicks(const Clicks &clicks, const Geometry::Settings &frame, ipr::Size size)
{
    std::vector<ipr::neural::Click> placed;
    bool invertible = false;
    const auto toPhoto = Geometry::homography(frame, size).inv(&invertible);
    if (!invertible)
        return placed;
    for (const auto &click : clicks) {
        const double x = click.point.x, y = click.point.y;
        const double w = toPhoto(2, 0) * x + toPhoto(2, 1) * y + toPhoto(2, 2);
        if (!std::isfinite(x) || !std::isfinite(y) || w <= 1e-9)
            continue;
        const double px = (toPhoto(0, 0) * x + toPhoto(0, 1) * y + toPhoto(0, 2)) / w;
        const double py = (toPhoto(1, 0) * x + toPhoto(1, 1) * y + toPhoto(1, 2)) / w;
        if (px >= 0.0 && px < 1.0 && py >= 0.0 && py < 1.0)
            placed.push_back({float(px), float(py), click.positive});
    }
    return placed;
}

ipr::Size photoSize(const ModelSession &session)
{
    return ipr::Size(int(session.guide.width), int(session.guide.height));
}

// SAM guided by the gesture over the area around it, analysed once. Null when cancelled;
// throws with the reason when the model cannot answer.
std::shared_ptr<const ModelSession> analyse(const std::shared_ptr<ipr::neural::ObjectSegmenter> &segmenter,
                                            const ipr::neural::Rgb8Image &image, ipr::neural::BinaryMask guide,
                                            const Geometry::Settings &frame, const Clicks &clicks,
                                            const std::function<bool()> &stopped)
{
    using namespace ipr::neural;
    const ipr::Size size(int(guide.width), int(guide.height));
    const auto area = gestureArea(guide, photoClicks(clicks, frame, size));
    if (!area)
        throw std::invalid_argument("empty gesture");
    // Mask and anchors, best alternative: the least regressions of the beta model on the 32
    // development gestures (docs/validation/raw/b5-gesture-prompt-choice-v001-*.json).
    auto prompt = gesturePrompt(image, guide, *area, GesturePromptKind::Mask);
    prompt.answer = GestureAnswer::BestAlternative;
    const auto analysis = segmenter->analyse(prompt.view, stopped);
    if (analysis.status == SegmentationStatus::Cancelled || stopped())
        return {};
    if (!analysis)
        throw std::runtime_error(analysis.error);
    prompt.view = {};   // only the analysis needed it
    return std::make_shared<const ModelSession>(
        ModelSession{segmenter, analysis.embedding, std::move(prompt), std::move(guide), frame});
}

// The model's mask for the gesture and the clicks, as a correction of the guide; throws with
// the reason when the model cannot answer.
Proposal modelProposal(const std::shared_ptr<const ModelSession> &session, const Clicks &clicks)
{
    using namespace ipr::neural;
    const ipr::Size size = photoSize(*session);
    auto prompt = session->prompt;
    addClicks(prompt, photoClicks(clicks, session->frame, size), session->guide.width, session->guide.height);
    const auto answered = session->segmenter->segment(*session->embedding, prompt.request);
    if (!answered)
        throw std::runtime_error(answered.error);
    auto refined = gestureMask(answered, prompt, session->guide).values;
    for (auto &value : refined) value = value ? 1 : 0;
    if (refined == session->guide.values)
        return failure(QCoreApplication::translate("MaskRefinement", "Aucune correction proposée par le modèle de détection."));
    auto correction = MaskRaster::difference(size, session->guide.values, refined);
    if (!MaskRaster::valid(correction))
        return failure(QCoreApplication::translate("MaskRefinement", "La correction calculée dépasse la taille prise en charge."));
    return {std::move(correction), {}, true, session};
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

bool covers(const ModelSession &session, const Clicks &clicks)
{
    const auto area = ipr::neural::gestureArea(session.guide, photoClicks(clicks, session.frame, photoSize(session)));
    const auto &seen = session.prompt.area;
    return area && area->left >= seen.left && area->top >= seen.top && area->right <= seen.right &&
           area->bottom <= seen.bottom;
}

Proposal answer(const std::shared_ptr<const ModelSession> &session, const Clicks &clicks)
{
    if (!session || !session->segmenter || !session->embedding)
        return {};
    try {
        return modelProposal(session, clicks);
    } catch (const std::exception &reason) {
        qWarning() << "Detection model: no answer to the clicks:" << reason.what();
        return failure(QCoreApplication::translate("MaskRefinement", "Le modèle de détection n’a pas répondu à ce clic."));
    }
}

Proposal propose(const ColorPipeline::WorkingImage &source, const LocalAdjustments::Mask &mask,
                 const std::function<bool()> &cancelled, const SegmenterProvider &segmenter, const Clicks &clicks)
{
    const auto stopped = [&] { return cancelled && cancelled(); };
    if (source.isNull() || !eligible(mask) || stopped())
        return {};
    const auto size = source.linearRgba.size();
    std::vector<std::uint8_t> guide(size_t(size.width) * size.height);
    {
        const auto coverage = LocalAdjustments::canvasCoverage(mask, {}, size);
        if (coverage.empty() || coverage.size() != size)
            return failure(QCoreApplication::translate("MaskRefinement", "Impossible de préparer la zone à affiner."));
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
            return failure(QCoreApplication::translate("MaskRefinement", "Tracez une zone qui couvre une partie de l’image."));
    }
    std::vector<std::uint8_t> rgb(guide.size() * 3);
    {
        const auto image = ColorPipeline::toSrgb(source, ColorPipeline::OutputFormat::Preview8Bit)
                               .convertToFormat(QImage::Format_RGB888);
        if (image.isNull() || image.width() != size.width || image.height() != size.height)
            return failure(QCoreApplication::translate("MaskRefinement", "Impossible de préparer les couleurs de l’image pour l’affinage."));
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
        try {
            const auto session = analyse(model, image, {width, height, guide}, mask.frame, clicks, stopped);
            if (!session || stopped())
                return {};
            return modelProposal(session, clicks);
        } catch (const std::exception &reason) {
            qWarning() << "Detection model unavailable for this gesture, edge refinement used:" << reason.what();
        }
        rgb = std::move(image.values);   // back to the edge refinement
        if (stopped())
            return {};
    }
    auto result = GuideRefinement::refine(
        {rgb.data(), rgb.size(), guide.data(), guide.size(), size.width, size.height}, stopped);
    if (stopped() || result.status == GuideRefinement::Status::Cancelled)
        return {};
    if (result.status != GuideRefinement::Status::Completed)
        return failure(QCoreApplication::translate("MaskRefinement", "Impossible de calculer l’affinage."));
    if (guide == result.mask)
        return failure(QCoreApplication::translate("MaskRefinement", "Aucune correction de contour proposée."));
    auto correction = MaskRaster::difference(size, guide, result.mask);
    if (!MaskRaster::valid(correction))
        return failure(QCoreApplication::translate("MaskRefinement", "La correction calculée dépasse la taille prise en charge."));
    return {std::move(correction), {}, false, {}};
}

} // namespace MaskRefinement
