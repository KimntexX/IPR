#ifndef IPR_EDITOR_OBJECTSELECTION_H
#define IPR_EDITOR_OBJECTSELECTION_H

#include "ColorPipeline.h"
#include "Geometry.h"
#include "LocalAdjustments.h"
#include "ObjectSegmenter.h"

#include <QString>

#include <functional>
#include <memory>
#include <vector>

// Choosing an object by clicking on it (B6): the detection model analyses the creation canvas
// once, then each set of clicks gives the object's pixels on that canvas. The clicks are
// normalized coordinates of the canvas, (0, 0) its top-left corner and (1, 1) its bottom-right.
namespace ObjectSelection {

// Longest side of the analysed view: the model reads 1024 pixels, the object keeps twice that.
inline constexpr int ViewLongSide = 2048;

// The canvas of frame as the photo looks before any edit, display-referred RGB in [0, 1], at
// most longSide pixels on its long side. Empty when the source is missing or when cancelled.
ipr::neural::RgbImage canvasView(const ColorPipeline::WorkingImage &source, const Geometry::Settings &frame,
                                 int longSide, const std::function<bool()> &cancelled = {});

struct Analysis
{
    std::shared_ptr<ipr::neural::ObjectSegmenter> segmenter;
    std::shared_ptr<const ipr::neural::ImageEmbedding> embedding;
    QString error;   // empty on success and when cancelled
};

// The model's analysis of the canvas, or the reason it is not available.
Analysis analyse(const ColorPipeline::WorkingImage &source, const Geometry::Settings &frame,
                 const std::shared_ptr<ipr::neural::ObjectSegmenter> &segmenter,
                 const std::function<bool()> &cancelled = {});

// The object designated by the clicks: U8 of one channel, 255 inside, at the analysed view's
// size; null with error set when the model does not answer or the object is empty.
std::shared_ptr<const ipr::Image> select(ipr::neural::ObjectSegmenter &segmenter,
                                         const ipr::neural::ImageEmbedding &embedding,
                                         const std::vector<LocalAdjustments::ObjectClick> &clicks,
                                         QString *error = nullptr);

} // namespace ObjectSelection

#endif // IPR_EDITOR_OBJECTSELECTION_H
