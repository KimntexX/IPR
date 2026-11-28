#ifndef IPR_EDITOR_MASKREFINEMENT_H
#define IPR_EDITOR_MASKREFINEMENT_H

#include "ColorPipeline.h"
#include "LocalAdjustments.h"

namespace MaskRefinement {

struct Proposal
{
    MaskRaster::Correction correction;
    QString error;
};

bool eligible(const LocalAdjustments::Mask &mask);
Proposal propose(const ColorPipeline::WorkingImage &source, const LocalAdjustments::Mask &mask,
                 const std::function<bool()> &cancelled);

} // namespace MaskRefinement
#endif // IPR_EDITOR_MASKREFINEMENT_H
