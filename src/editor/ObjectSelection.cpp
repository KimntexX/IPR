#include "ObjectSelection.h"

#include <QCoreApplication>
#include <QImage>

#include <algorithm>
#include <cmath>

namespace ObjectSelection {
ipr::neural::RgbImage canvasView(const ColorPipeline::WorkingImage &source, const Geometry::Settings &frame,
                                 int longSide, const std::function<bool()> &cancelled)
{
    const auto stopped = [&] { return cancelled && cancelled(); };
    if (source.isNull() || longSide <= 0 || stopped())
        return {};
    const ipr::Size size = source.linearRgba.size();
    const ipr::Size canvas = Geometry::canvasSize(frame, size);
    if (canvas.empty())
        return {};
    QImage srgb = ColorPipeline::toSrgb(source, ColorPipeline::OutputFormat::Preview8Bit)
                      .convertToFormat(QImage::Format_RGB888);
    if (srgb.isNull() || srgb.width() != size.width || srgb.height() != size.height || stopped())
        return {};
    // Reduced before it is placed on the canvas: the placement samples without filtering.
    const double scale = std::min(1.0, double(longSide) / double(std::max(canvas.width, canvas.height)));
    if (scale < 1.0)
        srgb = srgb.scaled(std::max(1, int(std::lround(size.width * scale))),
                           std::max(1, int(std::lround(size.height * scale))),
                           Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    const ipr::Size reduced(srgb.width(), srgb.height());
    ipr::Image rgb = ipr::Image::create(reduced, ipr::Depth::F32, 3);
    for (int y = 0; y < reduced.height; ++y) {
        const uchar *in = srgb.constScanLine(y);
        auto *out = rgb.mutableRow<ipr::Vec3f>(y);
        for (int x = 0; x < reduced.width; ++x)
            out[x] = ipr::Vec3f(in[3 * x] / 255.0f, in[3 * x + 1] / 255.0f, in[3 * x + 2] / 255.0f);
    }
    if (stopped())
        return {};
    const ipr::Image view = Geometry::reframe(rgb, Geometry::Settings{}, frame, reduced);
    if (view.empty() || stopped())
        return {};
    ipr::neural::RgbImage out;
    out.width = std::size_t(view.width());
    out.height = std::size_t(view.height());
    out.values.resize(out.width * out.height * 3);
    for (int y = 0; y < view.height(); ++y) {
        const auto *in = view.row<ipr::Vec3f>(y);
        float *row = out.values.data() + std::size_t(y) * out.width * 3;
        for (int x = 0; x < view.width(); ++x)
            for (int c = 0; c < 3; ++c)
                row[3 * x + c] = std::clamp(in[x][c], 0.0f, 1.0f);
    }
    return out;
}

Analysis analyse(const ColorPipeline::WorkingImage &source, const Geometry::Settings &frame,
                 const std::shared_ptr<ipr::neural::ObjectSegmenter> &segmenter,
                 const std::function<bool()> &cancelled)
{
    const auto stopped = [&] { return cancelled && cancelled(); };
    if (!segmenter)
        return {nullptr, nullptr, QCoreApplication::translate("ObjectSelection", "Le modèle de détection n'est pas disponible.")};
    const auto view = canvasView(source, frame, ViewLongSide, cancelled);
    if (stopped())
        return {};
    if (view.values.empty())
        return {nullptr, nullptr, QCoreApplication::translate("ObjectSelection", "Impossible de préparer l'image pour la détection.")};
    const auto result = segmenter->analyse(view, stopped);
    if (result.status == ipr::neural::SegmentationStatus::Cancelled || stopped())
        return {};
    if (!result)
        return {nullptr, nullptr, QCoreApplication::translate("ObjectSelection", "Le modèle de détection n'a pas pu analyser l'image : %1")
                                      .arg(QString::fromStdString(result.error))};
    return {segmenter, result.embedding, {}};
}

bool agrees(const std::vector<std::uint8_t> &mask, std::size_t width, std::size_t height,
            const std::vector<LocalAdjustments::ObjectClick> &clicks)
{
    if (width == 0 || height == 0 || mask.size() != width * height ||
        std::none_of(mask.cbegin(), mask.cend(), [](std::uint8_t value) { return value != 0; }))
        return false;
    for (const auto &click : clicks) {
        if (!std::isfinite(click.point.x) || !std::isfinite(click.point.y))
            return false;
        // The pixel the click falls in.
        const auto x = std::size_t(std::clamp(std::floor(double(click.point.x) * double(width)), 0.0, double(width - 1)));
        const auto y = std::size_t(std::clamp(std::floor(double(click.point.y) * double(height)), 0.0, double(height - 1)));
        if ((mask[y * width + x] != 0) != click.positive)
            return false;
    }
    return true;
}

std::optional<std::size_t> admissibleChoice(std::size_t chosen, const std::vector<float> &scores,
                                            const std::function<bool(std::size_t)> &agreeing)
{
    if (!agreeing)
        return std::nullopt;
    if (chosen < scores.size() && agreeing(chosen))
        return chosen;
    std::optional<std::size_t> best;
    for (std::size_t i = 0; i < scores.size(); ++i) {
        if (i == chosen || !std::isfinite(scores[i]) || (best && scores[i] <= scores[*best]))
            continue;
        if (agreeing(i))
            best = i;
    }
    return best;
}

std::shared_ptr<const ipr::Image> select(ipr::neural::ObjectSegmenter &segmenter,
                                         const ipr::neural::ImageEmbedding &embedding,
                                         const std::vector<LocalAdjustments::ObjectClick> &clicks,
                                         QString *error)
{
    const auto fail = [&](const QString &reason) {
        if (error)
            *error = reason;
        return std::shared_ptr<const ipr::Image>();
    };
    if (clicks.empty() || embedding.width == 0 || embedding.height == 0)
        return fail(QCoreApplication::translate("ObjectSelection", "Cliquez sur l'objet à choisir."));
    ipr::neural::SegmentationRequest request;
    for (const auto &click : clicks) {
        if (!std::isfinite(click.point.x) || !std::isfinite(click.point.y))
            return fail(QCoreApplication::translate("ObjectSelection", "Clic hors de l'image."));
        request.clicks.push_back({std::clamp(click.point.x, 0.0f, 1.0f), std::clamp(click.point.y, 0.0f, 1.0f),
                                  click.positive});
    }
    const auto answer = segmenter.segment(embedding, request);
    if (!answer || answer.chosen >= answer.candidates.size())
        return fail(QCoreApplication::translate("ObjectSelection", "Le modèle de détection n'a pas répondu : %1").arg(QString::fromStdString(answer.error)));
    // The answers' masks, each made once and only when it is looked at.
    std::vector<std::vector<std::uint8_t>> masks(answer.candidates.size());
    const auto maskOf = [&](std::size_t i) -> const std::vector<std::uint8_t> & {
        if (masks[i].empty())
            masks[i] = ipr::neural::maskFromLogits(answer.candidates[i].logits, embedding.width, embedding.height);
        return masks[i];
    };
    std::vector<float> scores;
    for (const auto &candidate : answer.candidates)
        scores.push_back(candidate.predictedIoU);
    const auto kept = admissibleChoice(answer.chosen, scores, [&](std::size_t i) {
        return agrees(maskOf(i), embedding.width, embedding.height, clicks);
    });
    if (!kept)
        return fail(QCoreApplication::translate("ObjectSelection", "Aucune proposition ne respecte tous vos clics : déplacez ou retirez un clic, ou peignez la zone."));
    const auto &values = maskOf(*kept);
    auto mask = ipr::Image::create(ipr::Size(int(embedding.width), int(embedding.height)), ipr::Depth::U8, 1);
    for (std::size_t y = 0; y < embedding.height; ++y)
        std::copy_n(values.data() + y * embedding.width, embedding.width, mask.mutableRow<std::uint8_t>(int(y)));
    if (error)
        error->clear();
    return std::make_shared<const ipr::Image>(std::move(mask));
}

} // namespace ObjectSelection
