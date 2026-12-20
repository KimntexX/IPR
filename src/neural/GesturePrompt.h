#ifndef IPR_NEURAL_GESTUREPROMPT_H
#define IPR_NEURAL_GESTUREPROMPT_H

#include "ObjectSegmenter.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

// Guided cutout (B5): a zone painted or traced by the user becomes a prompt
// for the segmentation model, a coarse mask and anchor points on a square view
// of the photo. The construction is the one of the reference bench (Codex,
// tests/study_guided_sam_mask.py and study_guided_sam_multi_proposal.py on
// patch_detection), checked pixel for pixel by tests/detection/make_gesture_prompt_reference.py,
// so that the bench measurements hold for IPR.
namespace ipr::neural {

// Row-major binary image, nonzero inside.
struct BinaryMask {
    std::size_t width = 0;
    std::size_t height = 0;
    std::vector<std::uint8_t> values;
};

// Interleaved 8-bit RGB, display-referred.
struct Rgb8Image {
    std::size_t width = 0;
    std::size_t height = 0;
    std::vector<std::uint8_t> values;
};

// Pixel rectangle; right and bottom are excluded.
struct PixelBox {
    std::size_t left = 0;
    std::size_t top = 0;
    std::size_t right = 0;
    std::size_t bottom = 0;
    std::size_t width() const noexcept { return right - left; }
    std::size_t height() const noexcept { return bottom - top; }
};

// Smallest box holding every nonzero pixel; none for an empty mask.
std::optional<PixelBox> maskBounds(const BinaryMask& mask);

// Area given to the model around a gesture: its bounds widened by
// max(128, 18 % of their longer side), kept within the image.
std::optional<PixelBox> gestureArea(const BinaryMask& guide);
// The same area, widened to show the clicks that keep something beyond it (normalized on the photo).
std::optional<PixelBox> gestureArea(const BinaryMask& guide, const std::vector<Click>& clicks);

// Which of the four answers is kept.
enum class GestureAnswer {
    Dynamic,           // the single mask unless unstable, then the best alternative (SAM2 single output)
    FirstAlternative,  // the first alternative (bench rule for the weak mask)
    BestAlternative,   // the alternative with the highest predicted IoU
};

enum class GesturePromptKind {
    // The gesture as mask input and up to six anchors inside and six around
    // it; the single answer, or an alternative when it is unstable.
    Mask,
    // The gesture at a quarter of its strength, the inside anchors and the
    // exclusions around a widened gesture; the first alternative is kept.
    WeakMask,
};

struct GesturePrompt {
    RgbImage view;        // 1024 x 1024, the area letterboxed with edge padding, values in [0, 1]
    PixelBox area;        // part of the photo shown to the model
    PixelBox placement;   // where that part sits in the view
    SegmentationRequest request;  // anchors in view coordinates, gesture as mask input
    // Bench rule of the kind: Dynamic for Mask, FirstAlternative for WeakMask. The editor keeps
    // BestAlternative with the beta model (development gestures, 28 November 2026).
    GestureAnswer answer = GestureAnswer::Dynamic;
};

// Prompt for the gesture over the given area of the photo (the whole photo or
// gestureArea). Throws std::invalid_argument when sizes disagree, the area is
// outside the photo, the gesture is empty in it, or no usable anchor remains.
GesturePrompt gesturePrompt(const Rgb8Image& image, const BinaryMask& guide, const PixelBox& area,
                            GesturePromptKind kind);

// Adds the user's clicks, normalized on the photo, after the anchors of the prompt, as the
// bench did (tests/sam_realistic_probe.cpp on patch_detection, 42 % of net correction against
// 23 % without them). Returns how many lie outside the prompt's area, which cannot show them.
std::size_t addClicks(GesturePrompt& prompt, const std::vector<Click>& clicks, std::size_t width, std::size_t height);

// The kept answer as a mask of the whole photo, 255 inside: logits upsampled to
// the view (torch bilinear), placement cropped and resampled to the area
// (Pillow bilinear), threshold at zero. Outside the area the gesture is kept.
// The decoder logits must be raw, not clamped.
BinaryMask gestureMask(const SegmentationResult& result, const GesturePrompt& prompt, const BinaryMask& guide);

// Building blocks, exposed for the parity tests.
// Pillow box resampling of 8-bit interleaved samples (Image.resize, BOX).
std::vector<std::uint8_t> resizeBox8(const std::vector<std::uint8_t>& values, std::size_t width,
                                     std::size_t height, std::size_t channels, std::size_t outWidth,
                                     std::size_t outHeight);
// Square dilation by radius along each axis (radius capped at the size - 1).
std::vector<std::uint8_t> dilateSquare(const std::vector<std::uint8_t>& mask, std::size_t width,
                                       std::size_t height, std::size_t radius);
// Anchor in pixels of the 1024 x 1024 view.
struct Anchor {
    float x = 0.0f;
    float y = 0.0f;
    bool positive = true;
};
// Up to six farthest-point anchors inside the mask (positive) and six in a ring
// around it; the mask is 256 x 256.
std::vector<Anchor> anchorPoints(const std::vector<std::uint8_t>& mask256);
// torch.nn.functional.interpolate(bilinear, align_corners=False) of 256 x 256 logits to 1024 x 1024.
std::vector<float> upsampleLogits(const std::vector<float>& logits);

} // namespace ipr::neural

#endif // IPR_NEURAL_GESTUREPROMPT_H
