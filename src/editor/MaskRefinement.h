#ifndef IPR_EDITOR_MASKREFINEMENT_H
#define IPR_EDITOR_MASKREFINEMENT_H

#include "ColorPipeline.h"
#include "GesturePrompt.h"
#include "LocalAdjustments.h"
#include "ObjectSegmenter.h"

#include <functional>
#include <memory>
#include <vector>

namespace MaskRefinement {

using Clicks = std::vector<LocalAdjustments::ObjectClick>;

// What the detection model analysed of a gesture, kept so that each click is answered without
// another analysis (a few tens of milliseconds instead of seconds without a graphics card).
struct ModelSession
{
    std::shared_ptr<ipr::neural::ObjectSegmenter> segmenter;
    std::shared_ptr<const ipr::neural::ImageEmbedding> embedding;
    ipr::neural::GesturePrompt prompt;   // without its view, nor the user's clicks
    ipr::neural::BinaryMask guide;       // 0 or 1 per pixel of the photo
    Geometry::Settings frame;            // the canvas of the mask, on which clicks are given
};

struct Proposal
{
    MaskRaster::Correction correction;
    QString error;
    bool model = false;   // proposed by the detection model rather than the edge refinement
    std::shared_ptr<const ModelSession> session;   // set when the model answered
};

// The detection model when the preference allows it and it loads; null otherwise.
using SegmenterProvider = std::function<std::shared_ptr<ipr::neural::ObjectSegmenter>()>;

bool eligible(const LocalAdjustments::Mask &mask);
// The gesture refined by the detection model (SAM guided by the gesture, B5) when one is
// provided, otherwise or if it fails by the edge refinement of the guide (GuideRefinement).
// The clicks, normalized on the mask's canvas, guide the model only: a positive one is inside
// the object, a negative one outside.
Proposal propose(const ColorPipeline::WorkingImage &source, const LocalAdjustments::Mask &mask,
                 const std::function<bool()> &cancelled, const SegmenterProvider &segmenter = {},
                 const Clicks &clicks = {});
// Whether the analysed area shows every click that keeps something; otherwise propose() again.
bool covers(const ModelSession &session, const Clicks &clicks);
// The same gesture answered with other clicks, from the analysis already made.
Proposal answer(const std::shared_ptr<const ModelSession> &session, const Clicks &clicks);

} // namespace MaskRefinement
#endif // IPR_EDITOR_MASKREFINEMENT_H
