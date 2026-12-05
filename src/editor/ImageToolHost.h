#ifndef IPR_EDITOR_IMAGETOOLHOST_H
#define IPR_EDITOR_IMAGETOOLHOST_H

#include "ColorPipeline.h"
#include "EditRecipe.h"

#include <QString>
#include <QtGlobal>

class QObject;

// What the tools that propose a zone before it is applied reach in the editor (palier E8 of
// plan-imageeditor-orchestrateur): the object chosen by clicks and the refinement of a mask. The
// editor keeps the history, the saving and the rendering behind the commits.
class ImageToolHost
{
public:
    virtual ~ImageToolHost() = default;

    virtual const EditRecipe::Settings &recipe() const = 0;
    // The image the preview renders from (null while none is ready) and its pixel scale.
    virtual const ColorPipeline::WorkingImage &previewSource() const = 0;
    virtual double previewPixelScale() const = 0;
    // The photo at full resolution, null without one, and whether it is only a proxy restored from the cache.
    virtual const ColorPipeline::WorkingImage &fullResolution() const = 0;
    virtual bool fullResolutionIsProxy() const = 0;
    // The open photo is the one displayed, and no opening runs: a tool may start.
    virtual bool photoSettled() const = 0;
    // Changes with each decoded source: a result computed on a former one is dropped.
    virtual quint64 sourceGeneration() const = 0;
    virtual QString photoPath() const = 0;

    // Each commit refuses a value out of bounds, and does nothing without an open photo.
    virtual bool commitLocalMasks(LocalAdjustments::Masks next) = 0;
    virtual bool commitRetouches(Retouch::Operations next) = 0;
    // A tool's proposal appeared or went: the preview renders again.
    virtual void proposalChanged() = 0;
    // A tool starts its work: the work in the background gives way.
    virtual void toolStarting(const QObject *tool) = 0;
};

#endif // IPR_EDITOR_IMAGETOOLHOST_H
