#include "RetouchControls.h"

#include "Pixels.h"
#include "RenderChain.h"

#include <cmath>

RetouchControls::RetouchControls(PanelHost &host, QObject *parent)
    : QObject(parent)
    , m_host(host)
{
}

bool RetouchControls::valid(int retouch) const
{
    return retouch >= 0 && retouch < int(m_host.recipe().retouches.size());
}

QVariantList RetouchControls::items() const
{
    return Retouch::describeOnCanvas(m_host.recipe().retouches, m_host.recipe().geometry, m_host.sourceSize());
}

void RetouchControls::setOverlay(int retouch)
{
    if (retouch == m_overlay)
        return;
    m_overlay = retouch;
    emit overlayChanged();
    m_host.overlayChanged();
}

int RetouchControls::add(const QString &kind)
{
    Retouch::Operation operation;
    if (!Retouch::kindNamed(kind, operation.kind) || m_host.sourceSize().empty())
        return -1;
    operation.frame = m_host.recipe().geometry;
    Retouch::Operations next = m_host.recipe().retouches;
    next.push_back(operation);
    return m_host.commitRetouches(std::move(next)) ? int(m_host.recipe().retouches.size()) - 1 : -1;
}

void RetouchControls::remove(int retouch)
{
    if (!valid(retouch))
        return;
    Retouch::Operations next = m_host.recipe().retouches;
    next.erase(next.begin() + retouch);
    if (m_overlay >= int(next.size()))
        setOverlay(-1);
    m_host.commitRetouches(std::move(next));
}

void RetouchControls::setVisible(int retouch, bool visible)
{
    if (!valid(retouch))
        return;
    Retouch::Operations next = m_host.recipe().retouches;
    next[size_t(retouch)].visible = visible;
    m_host.commitRetouches(std::move(next));
}

void RetouchControls::setOpacity(int retouch, double opacity)
{
    if (!valid(retouch) || !std::isfinite(opacity))
        return;
    Retouch::Operations next = m_host.recipe().retouches;
    next[size_t(retouch)].opacity = float(opacity);
    m_host.commitRetouches(std::move(next));
}

void RetouchControls::setSource(int retouch, double shiftX, double shiftY)
{
    if (!valid(retouch) || !std::isfinite(shiftX) || !std::isfinite(shiftY))
        return;
    Retouch::Operations next = m_host.recipe().retouches;
    next[size_t(retouch)].source = ipr::Point2f(float(shiftX), float(shiftY));
    m_host.commitRetouches(std::move(next));
}

void RetouchControls::addStroke(int retouch, const QVariantList &points, double size, double feather)
{
    if (!valid(retouch) || points.isEmpty() || points.size() % 2 != 0)
        return;
    LocalAdjustments::BrushStroke stroke;
    stroke.size = float(size);
    stroke.feather = float(feather);
    for (qsizetype i = 0; i + 1 < points.size(); i += 2)
        stroke.points.emplace_back(points.at(i).toFloat(), points.at(i + 1).toFloat());
    const EditRecipe::Settings &recipe = m_host.recipe();
    Retouch::Operations next = recipe.retouches;
    Retouch::Operation &target = next[size_t(retouch)];
    const bool first = target.strokes.empty();
    target.strokes.push_back(std::move(stroke));
    // A first stroke of a heal or a clone comes with a source; the user can move it.
    if (first && target.kind != Retouch::Kind::Remove) {
        const ColorPipeline::WorkingImage &source = m_host.previewSource();
        if (!source.isNull()) {
            const ipr::Image rgb = Geometry::warpRgb(ipr::withoutAlpha(source.linearRgba), recipe.geometry,
                                                     RenderChain::geometryQuality(m_host.previewPixelScale()));
            target.source = Retouch::suggestSourceOnCanvas(
                rgb, target, recipe.geometry, source.linearRgba.size(),
                RenderChain::photoPresence(source, recipe.geometry, m_host.previewPixelScale()));
        }
    }
    m_host.commitRetouches(std::move(next));
}

void RetouchControls::setObjectMargin(int retouch, double margin)
{
    if (!valid(retouch) || !std::isfinite(margin))
        return;
    Retouch::Operations next = m_host.recipe().retouches;
    next[size_t(retouch)].objectMargin = float(margin);
    m_host.commitRetouches(std::move(next));
}
