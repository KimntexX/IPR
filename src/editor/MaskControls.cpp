#include "MaskControls.h"

#include <algorithm>

MaskControls::MaskControls(PanelHost &host, QObject *parent)
    : QObject(parent)
    , m_host(host)
{
}

bool MaskControls::valid(int mask) const
{
    return mask >= 0 && mask < int(m_host.recipe().localMasks.size());
}

bool MaskControls::valid(int mask, int shape) const
{
    return valid(mask) && shape >= 0 && shape < int(m_host.recipe().localMasks[size_t(mask)].shapes.size());
}

QVariantList MaskControls::items() const
{
    return LocalAdjustments::describeOnCanvas(m_host.recipe().localMasks, m_host.recipe().geometry,
                                              m_host.sourceSize());
}

void MaskControls::setOverlay(int mask)
{
    if (mask == m_overlay)
        return;
    m_overlay = mask;
    emit overlayChanged();
    m_host.overlayChanged();
}

namespace {

bool taken(const LocalAdjustments::Masks &masks, const QString &name)
{
    return std::any_of(masks.begin(), masks.end(), [&](const LocalAdjustments::Mask &mask) { return mask.name == name; });
}

} // namespace

// After the count, skipping the names in use: a removal frees no number still shown.
QString MaskControls::freshName(const LocalAdjustments::Masks &masks)
{
    int number = int(masks.size()) + 1;
    while (taken(masks, tr("Masque %1").arg(number)))
        ++number;
    return tr("Masque %1").arg(number);
}

int MaskControls::add(const QString &kind)
{
    LocalAdjustments::Shape shape;
    if (!LocalAdjustments::kindNamed(kind, shape.kind) || shape.kind == LocalAdjustments::Kind::RasterCorrection ||
        shape.kind == LocalAdjustments::Kind::Object)
        return -1;
    if (shape.kind == LocalAdjustments::Kind::Triangle || shape.kind == LocalAdjustments::Kind::Trapezoid)
        shape.diffusion = 0.7f;
    LocalAdjustments::Masks next = m_host.recipe().localMasks;
    LocalAdjustments::Mask mask;
    mask.frame = m_host.recipe().geometry;
    mask.name = freshName(next);
    mask.shapes.push_back(shape);
    next.push_back(std::move(mask));
    const int index = int(next.size()) - 1;
    return m_host.commitLocalMasks(std::move(next)) ? index : -1;
}

void MaskControls::remove(int mask)
{
    if (!valid(mask))
        return;
    LocalAdjustments::Masks next = m_host.recipe().localMasks;
    next.erase(next.begin() + mask);
    m_host.commitLocalMasks(std::move(next));
}

bool MaskControls::move(int from, int to)
{
    const int count = int(m_host.recipe().localMasks.size());
    if (from < 0 || to < 0 || from >= count || to >= count)
        return false;
    if (from == to)
        return true;
    LocalAdjustments::Masks next = m_host.recipe().localMasks;
    if (from < to)
        std::rotate(next.begin() + from, next.begin() + from + 1, next.begin() + to + 1);
    else
        std::rotate(next.begin() + to, next.begin() + from, next.begin() + from + 1);
    return m_host.commitLocalMasks(std::move(next));
}

int MaskControls::duplicate(int mask)
{
    if (!valid(mask))
        return -1;
    LocalAdjustments::Masks next = m_host.recipe().localMasks;
    LocalAdjustments::Mask copy = next[size_t(mask)];
    copy.name = tr("%1 (copie)").arg(next[size_t(mask)].name);
    for (int number = 2; taken(next, copy.name); ++number)
        copy.name = tr("%1 (copie %2)").arg(next[size_t(mask)].name).arg(number);
    next.insert(next.begin() + mask + 1, std::move(copy));
    return m_host.commitLocalMasks(std::move(next)) ? mask + 1 : -1;
}

void MaskControls::setName(int mask, const QString &name)
{
    if (!valid(mask))
        return;
    LocalAdjustments::Masks next = m_host.recipe().localMasks;
    next[size_t(mask)].name = name;
    m_host.commitLocalMasks(std::move(next));
}

void MaskControls::setVisible(int mask, bool visible)
{
    if (!valid(mask))
        return;
    LocalAdjustments::Masks next = m_host.recipe().localMasks;
    next[size_t(mask)].visible = visible;
    m_host.commitLocalMasks(std::move(next));
}

void MaskControls::setOpacity(int mask, double opacity)
{
    if (!valid(mask))
        return;
    LocalAdjustments::Masks next = m_host.recipe().localMasks;
    next[size_t(mask)].opacity = float(opacity);
    m_host.commitLocalMasks(std::move(next));
}

void MaskControls::setValue(int mask, const QString &parameter, double value)
{
    const int index = LocalAdjustments::parameterNamed(parameter);
    if (!valid(mask) || index < 0)
        return;
    LocalAdjustments::Masks next = m_host.recipe().localMasks;
    next[size_t(mask)].values[size_t(index)] = float(value);
    m_host.commitLocalMasks(std::move(next));
}

int MaskControls::addShape(int mask, const QString &kind, const QString &combine)
{
    LocalAdjustments::Shape shape;
    if (!valid(mask) || !LocalAdjustments::kindNamed(kind, shape.kind) ||
        shape.kind == LocalAdjustments::Kind::RasterCorrection || shape.kind == LocalAdjustments::Kind::Object ||
        !LocalAdjustments::combineNamed(combine, shape.combine))
        return -1;
    if (shape.kind == LocalAdjustments::Kind::Triangle || shape.kind == LocalAdjustments::Kind::Trapezoid)
        shape.diffusion = 0.7f;
    LocalAdjustments::Masks next = m_host.recipe().localMasks;
    next[size_t(mask)].shapes.push_back(shape);
    const int index = int(next[size_t(mask)].shapes.size()) - 1;
    return m_host.commitLocalMasks(std::move(next)) ? index : -1;
}

void MaskControls::removeShape(int mask, int shape)
{
    if (!valid(mask, shape))
        return;
    LocalAdjustments::Masks next = m_host.recipe().localMasks;
    next[size_t(mask)].shapes.erase(next[size_t(mask)].shapes.begin() + shape);
    m_host.commitLocalMasks(std::move(next));
}

void MaskControls::setShape(int mask, int shape, const QVariantMap &values)
{
    if (!valid(mask, shape) ||
        m_host.recipe().localMasks[size_t(mask)].shapes[size_t(shape)].kind == LocalAdjustments::Kind::RasterCorrection)
        return;
    LocalAdjustments::Masks next = m_host.recipe().localMasks;
    if (LocalAdjustments::setShapeFields(next[size_t(mask)].shapes[size_t(shape)], values))
        m_host.commitLocalMasks(std::move(next));
}

void MaskControls::addStroke(int mask, int shape, const QVariantList &points, double size, double feather, double flow)
{
    if (!valid(mask, shape) || points.isEmpty() || points.size() % 2 != 0)
        return;
    LocalAdjustments::BrushStroke stroke;
    stroke.size = float(size);
    stroke.feather = float(feather);
    stroke.flow = float(flow);
    for (qsizetype i = 0; i + 1 < points.size(); i += 2)
        stroke.points.emplace_back(points.at(i).toFloat(), points.at(i + 1).toFloat());
    LocalAdjustments::Masks next = m_host.recipe().localMasks;
    LocalAdjustments::Shape &target = next[size_t(mask)].shapes[size_t(shape)];
    if (target.kind != LocalAdjustments::Kind::Brush)
        return;
    target.strokes.push_back(std::move(stroke));
    m_host.commitLocalMasks(std::move(next));
}

void MaskControls::setContour(int mask, int shape, const QVariantList &points)
{
    if (!valid(mask, shape) || points.size() < 6 || points.size() % 2 || points.size() > 2 * 65536)
        return;
    LocalAdjustments::Masks next = m_host.recipe().localMasks;
    LocalAdjustments::Shape &target = next[size_t(mask)].shapes[size_t(shape)];
    if (target.kind != LocalAdjustments::Kind::Polygon)
        return;
    target.polygon.clear();
    for (qsizetype i = 0; i < points.size(); i += 2) {
        bool xOk = false, yOk = false;
        const auto x = points.at(i).toFloat(&xOk), y = points.at(i + 1).toFloat(&yOk);
        if (!xOk || !yOk)
            return;
        target.polygon.emplace_back(x, y);
    }
    m_host.commitLocalMasks(std::move(next));
}
