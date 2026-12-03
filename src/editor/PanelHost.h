#ifndef IPR_EDITOR_PANELHOST_H
#define IPR_EDITOR_PANELHOST_H

#include "ColorPipeline.h"
#include "EditRecipe.h"

#include <QString>

// What the controls of a panel reach in the editor (palier E5 of plan-imageeditor-orchestrateur):
// the recipe they edit, the photo it frames, and the commits. The editor keeps the history,
// the saving and the rendering behind these commits.
class PanelHost
{
public:
    virtual ~PanelHost() = default;

    virtual const EditRecipe::Settings &recipe() const = 0;
    // The size of the open photo, empty without one.
    virtual ipr::Size sourceSize() const = 0;
    // The image the preview renders from (null while none is ready) and its pixel scale.
    virtual const ColorPipeline::WorkingImage &previewSource() const = 0;
    virtual double previewPixelScale() const = 0;

    // Each commit refuses a value out of bounds, and does nothing without an open photo.
    virtual void commitGeometry(Geometry::Settings next) = 0;
    virtual bool commitLocalMasks(LocalAdjustments::Masks next) = 0;
    virtual bool commitRetouches(Retouch::Operations next) = 0;
    // The overlay shown over the photo changed: render it again.
    virtual void overlayChanged() = 0;
    virtual void reportStatus(const QString &message) = 0;
    virtual void reportError(const QString &message) = 0;
};

#endif // IPR_EDITOR_PANELHOST_H
