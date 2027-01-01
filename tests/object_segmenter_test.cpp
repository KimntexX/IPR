// Contract of the click segmentation helpers, without a model.
#include "ObjectSegmenter.h"

#include <cmath>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
using namespace ipr::neural;

int failures = 0;

void check(bool condition, const std::string& label)
{
    if (!condition) {
        ++failures;
        std::cerr << "FAILED: " << label << '\n';
    }
}

template <typename F>
bool throwsInvalid(F function)
{
    try {
        function();
    } catch (const std::invalid_argument&) {
        return true;
    }
    return false;
}

RgbImage uniform(std::size_t width, std::size_t height, float r, float g, float b)
{
    RgbImage image{width, height, {}};
    for (std::size_t i = 0; i < width * height; ++i) image.values.insert(image.values.end(), {r, g, b});
    return image;
}

std::shared_ptr<ImageEmbedding> embedding(std::size_t marker)
{
    auto value = std::make_shared<ImageEmbedding>();
    value->width = marker;
    value->height = 1;
    value->embed.assign(256 * 64 * 64, 0.0f);
    value->highRes0.assign(32 * 256 * 256, 0.0f);
    value->highRes1.assign(64 * 128 * 128, 0.0f);
    return value;
}

MaskCandidate candidate(float iou, float stability)
{
    return {std::vector<float>(kSegmentationMaskSide * kSegmentationMaskSide, 1.0f), iou, stability};
}

void inputTests()
{
    for (auto [w, h] : {std::pair<std::size_t, std::size_t>{3000, 2000}, {640, 480}, {1, 1}}) {
        const auto planar = segmentationInput(uniform(w, h, 0.485f, 0.456f + 0.224f, 0.406f - 0.225f));
        check(planar.size() == 3 * 1024 * 1024, "planar 1024 x 1024 input");
        const std::size_t plane = 1024 * 1024;
        check(std::abs(planar[17]) < 1e-5f && std::abs(planar[plane + 900] - 1.0f) < 1e-5f
                  && std::abs(planar[2 * plane + plane - 1] + 1.0f) < 1e-5f,
              "a uniform image keeps its normalized value after resize, " + std::to_string(w));
    }
    // A left/right split stays a split at the same relative place.
    RgbImage split = uniform(400, 300, 0, 0, 0);
    for (std::size_t y = 0; y < 300; ++y)
        for (std::size_t x = 200; x < 400; ++x) split.values[(y * 400 + x) * 3] = 1.0f;
    const auto planar = segmentationInput(split);
    const float dark = (0.0f - 0.485f) / 0.229f, bright = (1.0f - 0.485f) / 0.229f;
    check(std::abs(planar[500 * 1024 + 400] - dark) < 1e-4f && std::abs(planar[500 * 1024 + 620] - bright) < 1e-4f,
          "a reduced split stays sharp away from its edge");
    check(throwsInvalid([] { segmentationInput(RgbImage{2, 2, std::vector<float>(5)}); }), "size mismatch refused");
    check(throwsInvalid([] { segmentationInput(uniform(2, 2, NAN, 0, 0)); }), "non-finite value refused");
    check(throwsInvalid([] { segmentationInput(RgbImage{}); }), "empty image refused");
}

void choiceTests()
{
    std::vector<float> logits(100, 1.0f);
    check(maskStability(logits) == 1.0f, "a confident mask is stable");
    logits[0] = 0.0f;  // between the thresholds
    check(std::abs(maskStability(logits) - 0.99f) < 1e-6f, "a hesitant pixel lowers the stability");
    check(maskStability(std::vector<float>(10, -5.0f)) == 1.0f, "an empty mask is stable");

    const std::vector<MaskCandidate> stable{candidate(0.5f, 0.99f), candidate(0.6f, 1), candidate(0.9f, 1), candidate(0.7f, 1)};
    check(chooseCandidate(stable, 1) == 2, "one click: best alternative");
    check(chooseCandidate(stable, 2) == 0, "several clicks: stable single mask");
    const std::vector<MaskCandidate> unstable{candidate(0.95f, 0.5f), candidate(0.6f, 1), candidate(0.4f, 1), candidate(0.7f, 1)};
    check(chooseCandidate(unstable, 3) == 3, "several clicks: unstable single mask replaced");
    check(throwsInvalid([&] { chooseCandidate(stable, 0); }), "no click refused");
    check(throwsInvalid([] { chooseCandidate({}, 1); }), "missing candidates refused");
}

void maskTests()
{
    const std::size_t side = kSegmentationMaskSide;
    std::vector<float> logits(side * side, -4.0f);
    for (std::size_t y = 0; y < side; ++y)
        for (std::size_t x = side / 2; x < side; ++x) logits[y * side + x] = 4.0f;
    const auto mask = maskFromLogits(logits, 1000, 10);
    check(mask.size() == 10000, "full-size mask");
    check(mask[5 * 1000 + 498] == 0 && mask[5 * 1000 + 501] == 255, "the edge lands in the middle");
    check(mask[0] == 0 && mask[999] == 255, "borders follow the nearest logits");
    check(maskFromLogits(std::vector<float>(side * side, 2.0f), 3, 3) == std::vector<std::uint8_t>(9, 255),
          "a full mask stays full");
    check(throwsInvalid([] { maskFromLogits(std::vector<float>(10), 4, 4); }), "wrong logit size refused");
    check(throwsInvalid([&] { maskFromLogits(logits, 0, 4); }), "empty size refused");
}

void cacheTests()
{
    const auto unit = embedding(1)->bytes();
    EmbeddingCache cache(2 * unit);
    cache.insert("a", embedding(1));
    cache.insert("b", embedding(2));
    check(cache.size() == 2 && cache.bytes() == 2 * unit, "two analyses within the budget");
    check(cache.find("a") && cache.find("a")->width == 1, "found by its key");
    cache.insert("c", embedding(3));  // drops b, the least recently used
    check(!cache.find("b") && cache.find("a") && cache.find("c"), "least recently used dropped");
    cache.insert("c", embedding(4));
    check(cache.size() == 2 && cache.find("c")->width == 4 && cache.bytes() == 2 * unit, "replacement keeps the count");
    EmbeddingCache small(unit - 1);
    small.insert("x", embedding(1));
    check(small.size() == 0 && small.bytes() == 0, "an analysis larger than the budget is not kept");
    cache.insert("n", nullptr);
    check(!cache.find("n"), "null analysis ignored");
    cache.clear();
    check(cache.size() == 0 && cache.bytes() == 0 && !cache.find("a"), "cleared");
}

void segmenterInputTests()
{
    ObjectSegmenter segmenter({"missing-encoder.onnx", "missing-decoder.onnx", false, 1});
    check(segmenter.analyse(RgbImage{}).status == SegmentationStatus::InvalidInput, "empty image refused by analyse");
    bool asked = false;
    const auto cancelled = segmenter.analyse(uniform(4, 4, 0, 0, 0), [&] { return asked = true; });
    check(cancelled.status == SegmentationStatus::Cancelled && asked, "cancelled before loading the model");
    const auto missing = segmenter.analyse(uniform(4, 4, 0, 0, 0));
    check(missing.status != SegmentationStatus::Success && !missing.error.empty(), "missing model reported");
    const auto analysis = embedding(10);
    SegmentationRequest request;
    check(segmenter.segment(*analysis, request).status == SegmentationStatus::InvalidInput, "no click refused");
    request.clicks = {{1.5f, 0.5f, true}};
    check(segmenter.segment(*analysis, request).status == SegmentationStatus::InvalidInput, "click outside refused");
    request.clicks = {{0.5f, 0.5f, true}};
    request.previousLogits = {1.0f};
    check(segmenter.segment(*analysis, request).status == SegmentationStatus::InvalidInput, "bad previous mask refused");
    request.previousLogits.clear();
    check(segmenter.segment(ImageEmbedding{}, request).status == SegmentationStatus::InvalidInput, "empty analysis refused");
}
} // namespace

int main()
{
    inputTests();
    choiceTests();
    maskTests();
    cacheTests();
    segmenterInputTests();
    if (failures) return 1;
    std::cout << "object segmenter contract passed\n";
    return 0;
}
