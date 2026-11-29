#include "ObjectSelection.h"

#include <QCoreApplication>
#include <QImage>

#include <algorithm>
#include <cmath>

namespace ObjectSelection {
namespace {

QString text(const char *message)
{
    return QCoreApplication::translate("ObjectSelection", message);
}

} // namespace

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
        return {nullptr, nullptr, text("Le modèle de détection n'est pas disponible.")};
    const auto view = canvasView(source, frame, ViewLongSide, cancelled);
    if (stopped())
        return {};
    if (view.values.empty())
        return {nullptr, nullptr, text("Impossible de préparer l'image pour la détection.")};
    const auto result = segmenter->analyse(view, stopped);
    if (result.status == ipr::neural::SegmentationStatus::Cancelled || stopped())
        return {};
    if (!result)
        return {nullptr, nullptr, text("Le modèle de détection n'a pas pu analyser l'image : %1")
                                      .arg(QString::fromStdString(result.error))};
    return {segmenter, result.embedding, {}};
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
        return fail(text("Cliquez sur l'objet à choisir."));
    ipr::neural::SegmentationRequest request;
    for (const auto &click : clicks) {
        if (!std::isfinite(click.point.x) || !std::isfinite(click.point.y))
            return fail(text("Clic hors de l'image."));
        request.clicks.push_back({std::clamp(click.point.x, 0.0f, 1.0f), std::clamp(click.point.y, 0.0f, 1.0f),
                                  click.positive});
    }
    const auto answer = segmenter.segment(embedding, request);
    if (!answer || answer.chosen >= answer.candidates.size())
        return fail(text("Le modèle de détection n'a pas répondu : %1").arg(QString::fromStdString(answer.error)));
    const auto values = ipr::neural::maskFromLogits(answer.candidates[answer.chosen].logits, embedding.width,
                                                     embedding.height);
    if (std::none_of(values.cbegin(), values.cend(), [](std::uint8_t value) { return value != 0; }))
        return fail(text("Aucun objet trouvé à cet endroit."));
    auto mask = ipr::Image::create(ipr::Size(int(embedding.width), int(embedding.height)), ipr::Depth::U8, 1);
    for (std::size_t y = 0; y < embedding.height; ++y)
        std::copy_n(values.data() + y * embedding.width, embedding.width, mask.mutableRow<std::uint8_t>(int(y)));
    if (error)
        error->clear();
    return std::make_shared<const ipr::Image>(std::move(mask));
}

} // namespace ObjectSelection
