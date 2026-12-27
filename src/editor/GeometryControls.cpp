#include "GeometryControls.h"

#include "Straightening.h"

#include <cmath>

GeometryControls::GeometryControls(PanelHost &host, QObject *parent)
    : QObject(parent)
    , m_host(host)
{
}

QVariantMap GeometryControls::values() const
{
    const Geometry::Settings &g = m_host.recipe().geometry;
    const ipr::Size source = m_host.sourceSize();
    const ipr::Size canvas = Geometry::canvasSize(g, source);
    return {{"quarterTurns", g.quarterTurns}, {"flipHorizontal", g.flipHorizontal}, {"flipVertical", g.flipVertical},
            {"rotation", double(g.rotation)}, {"vertical", g.vertical}, {"horizontal", g.horizontal},
            {"aspect", g.aspect}, {"scale", g.scale}, {"offsetX", g.offsetX}, {"offsetY", g.offsetY},
            {"cropX", g.cropX}, {"cropY", g.cropY}, {"cropWidth", g.cropWidth}, {"cropHeight", g.cropHeight},
            {"cropRatio", g.cropRatio}, {"constrain", g.constrain}, {"canvasWidth", canvas.width},
            {"canvasHeight", canvas.height}, {"hasCrop", Geometry::hasCrop(g)},
            {"identity", Geometry::isIdentity(g)},
            {"emptyZones", !source.empty() && !Geometry::cropInsideImage(g, source)}};
}

void GeometryControls::setValue(const QString &name, double value)
{
    if (!std::isfinite(value))
        return;
    Geometry::Settings next = m_host.recipe().geometry;
    const int rounded = static_cast<int>(std::lround(value));
    if (name == QStringLiteral("rotation")) next.rotation = static_cast<float>(value);
    else if (name == QStringLiteral("vertical")) next.vertical = rounded;
    else if (name == QStringLiteral("horizontal")) next.horizontal = rounded;
    else if (name == QStringLiteral("aspect")) next.aspect = rounded;
    else if (name == QStringLiteral("scale")) next.scale = rounded;
    else if (name == QStringLiteral("offsetX")) next.offsetX = rounded;
    else if (name == QStringLiteral("offsetY")) next.offsetY = rounded;
    else return;
    m_host.commitGeometry(next);
}

void GeometryControls::turn()
{
    const ipr::Size source = m_host.sourceSize();
    if (source.empty()) return;
    Geometry::Settings next = m_host.recipe().geometry;
    Geometry::turn(next, source);
    m_host.commitGeometry(next);
}

void GeometryControls::mirror(bool horizontal)
{
    const ipr::Size source = m_host.sourceSize();
    if (source.empty()) return;
    Geometry::Settings next = m_host.recipe().geometry;
    Geometry::mirror(next, horizontal, source);
    m_host.commitGeometry(next);
}

void GeometryControls::setCrop(double x, double y, double width, double height)
{
    const ipr::Size source = m_host.sourceSize();
    if (source.empty()) return;
    Geometry::Settings next = m_host.recipe().geometry;
    Geometry::setCrop(next, source, x, y, width, height);
    m_host.commitGeometry(next);
}

void GeometryControls::setCropRatio(double ratio)
{
    const ipr::Size source = m_host.sourceSize();
    if (source.empty()) return;
    Geometry::Settings next = m_host.recipe().geometry;
    Geometry::setCropRatio(next, source, ratio);
    m_host.commitGeometry(next);
}

void GeometryControls::setConstrain(bool constrain)
{
    Geometry::Settings next = m_host.recipe().geometry;
    next.constrain = constrain;
    m_host.commitGeometry(next);
}

void GeometryControls::resetCrop()
{
    Geometry::Settings next = m_host.recipe().geometry;
    next.cropX = next.cropY = 0;
    next.cropWidth = next.cropHeight = 1;
    next.cropRatio = 0;
    m_host.commitGeometry(next);
}

void GeometryControls::reset()
{
    m_host.commitGeometry({});
}

void GeometryControls::proposeStraightening(const QString &mode)
{
    Straightening::Mode chosen = Straightening::Mode::Level;
    if (mode == QStringLiteral("vertical")) chosen = Straightening::Mode::Vertical;
    else if (mode == QStringLiteral("full")) chosen = Straightening::Mode::Full;
    else if (mode != QStringLiteral("level")) return;
    const ColorPipeline::WorkingImage &source = m_host.previewSource();
    if (source.isNull()) {
        m_host.reportError(tr("Attendez la fin du chargement avant de demander un redressement."));
        return;
    }
    const Geometry::Settings current = m_host.recipe().geometry;
    const Straightening::Proposal proposal = Straightening::propose(
        Straightening::linesOf(source.linearRgba), source.linearRgba.size(), current, chosen);
    switch (proposal.refusal) {
    case Straightening::Refusal::None:
        break;
    case Straightening::Refusal::NotEnoughEvidence:
        m_host.reportError(tr("Trop peu de lignes pour une correction aussi grande : aucune proposition."));
        return;
    case Straightening::Refusal::NoAgreement:
        m_host.reportError(tr("Les lignes de cette photo ne s'accordent pas : aucune proposition."));
        return;
    case Straightening::Refusal::NotEnoughLines:
    case Straightening::Refusal::InvalidInput:
        m_host.reportError(tr("Pas assez de lignes droites dans cette photo : aucune proposition."));
        return;
    }
    m_host.commitGeometry(Straightening::applied(current, proposal));
    m_host.reportStatus(tr("Redressement calculé à partir de %n ligne(s). Vérifiez les verticales et l’horizon.", nullptr,
                           proposal.supportingLines));
}
