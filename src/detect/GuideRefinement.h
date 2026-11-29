#ifndef IPR_DETECT_GUIDEREFINEMENT_H
#define IPR_DETECT_GUIDEREFINEMENT_H

#include <cstddef>
#include <cstdint>
#include <functional>
#include <vector>

namespace GuideRefinement {

struct Input
{
    const std::uint8_t *rgb = nullptr; // tightly packed RGB8, source orientation
    std::size_t rgbBytes = 0;
    const std::uint8_t *guide = nullptr; // tightly packed mask with labels 0 and 1
    std::size_t guideBytes = 0;
    int width = 0;
    int height = 0;
};

enum class Status { Completed, InvalidInput, Cancelled };

struct Result
{
    Status status = Status::InvalidInput;
    std::vector<std::uint8_t> mask;
};

// The frozen candidate changes the guide only within 12 source pixels of its
// boundary. Input buffers must remain valid until this synchronous call returns.
// Cancellation returns an empty mask, even when a previous pass had completed.
Result refine(const Input &input, const std::function<bool()> &cancelled = {});

} // namespace GuideRefinement

#endif // IPR_DETECT_GUIDEREFINEMENT_H
