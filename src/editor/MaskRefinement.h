#ifndef IPR_EDITOR_MASKREFINEMENT_H
#define IPR_EDITOR_MASKREFINEMENT_H

#include "ColorPipeline.h"
#include "LocalAdjustments.h"
#include "ObjectSegmenter.h"

#include <functional>
#include <memory>

namespace MaskRefinement {

struct Proposal
{
    MaskRaster::Correction correction;
    QString error;
    bool model = false;   // proposed by the detection model rather than the edge refinement
};

// The detection model when the preference allows it and it loads; null otherwise.
using SegmenterProvider = std::function<std::shared_ptr<ipr::neural::ObjectSegmenter>()>;

bool eligible(const LocalAdjustments::Mask &mask);
// The gesture refined by the detection model (SAM guided by the gesture, B5) when one is
// provided, otherwise or if it fails by the edge refinement of the guide (GuideRefinement).
Proposal propose(const ColorPipeline::WorkingImage &source, const LocalAdjustments::Mask &mask,
                 const std::function<bool()> &cancelled, const SegmenterProvider &segmenter = {});

} // namespace MaskRefinement
#endif // IPR_EDITOR_MASKREFINEMENT_H
