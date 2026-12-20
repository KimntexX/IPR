// Gesture prompt of the guided cutout (B5): contract of src/neural/GesturePrompt and,
// given the folder written by tests/detection/make_gesture_prompt_reference.py,
// parity with the reference bench (Codex, patch_detection) and the SAM2 post-processing.
// Arguments: [reference-case-folder]
#include "GesturePrompt.h"

#include <cmath>
#include <fstream>
#include <iostream>
#include <sstream>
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
        std::cerr << "FAIL " << label << '\n';
    }
}

template <class F>
bool throwsInvalid(F f)
{
    try {
        f();
    } catch (const std::invalid_argument&) {
        return true;
    }
    return false;
}

BinaryMask rectangle(std::size_t width, std::size_t height, PixelBox box)
{
    BinaryMask mask{width, height, std::vector<std::uint8_t>(width * height, 0)};
    for (std::size_t y = box.top; y < box.bottom; ++y)
        for (std::size_t x = box.left; x < box.right; ++x) mask.values[y * width + x] = 1;
    return mask;
}

Rgb8Image gradient(std::size_t width, std::size_t height)
{
    Rgb8Image image{width, height, std::vector<std::uint8_t>(width * height * 3)};
    for (std::size_t y = 0; y < height; ++y)
        for (std::size_t x = 0; x < width; ++x)
            for (std::size_t c = 0; c < 3; ++c)
                image.values[(y * width + x) * 3 + c] = static_cast<std::uint8_t>((x * 7 + y * 3 + c * 50) % 256);
    return image;
}

SegmentationResult sameCandidates(const std::vector<float>& logits)
{
    SegmentationResult result{SegmentationStatus::Success, {}, 0, {}};
    for (std::size_t i = 0; i < kSegmentationCandidates; ++i)
        result.candidates.push_back({logits, 0.5f, maskStability(logits)});
    return result;
}

void contract()
{
    // Bounds and area.
    check(!maskBounds(BinaryMask{4, 3, std::vector<std::uint8_t>(12, 0)}), "empty mask has no bounds");
    const auto one = maskBounds(rectangle(10, 8, {3, 2, 4, 3}));
    check(one && one->left == 3 && one->top == 2 && one->right == 4 && one->bottom == 3, "single pixel bounds");
    const auto area = gestureArea(rectangle(1000, 900, {400, 400, 500, 450}));
    check(area && area->left == 272 && area->top == 272 && area->right == 628 && area->bottom == 578,
          "area margin of 128 pixels at least");
    const auto wide = gestureArea(rectangle(3000, 2000, {100, 900, 2100, 1000}));
    check(wide && wide->left == 0 && wide->right == 2460 && wide->top == 540 && wide->bottom == 1360,
          "area margin of 18 % of the longer side, kept within the photo");
    check(throwsInvalid([] { maskBounds(BinaryMask{4, 4, std::vector<std::uint8_t>(3)}); }), "bad mask refused");

    // Pillow box resampling.
    const std::vector<std::uint8_t> block{10, 20, 30, 41};
    check(resizeBox8(block, 2, 2, 1, 2, 2) == block, "same size is a copy");
    // Pillow rounds after each pass: rows give 15 and 36, then 26 (Image.resize says 26 too).
    check(resizeBox8(block, 2, 2, 1, 1, 1) == std::vector<std::uint8_t>{26}, "2 x 2 box average, rounded per pass");
    check(throwsInvalid([] { resizeBox8({1, 2, 3}, 2, 2, 1, 1, 1); }), "wrong sample count refused");

    // Dilation.
    std::vector<std::uint8_t> dot(25, 0);
    dot[12] = 1;
    const auto grown = dilateSquare(dot, 5, 5, 1);
    std::size_t count = 0;
    for (auto v : grown) count += v;
    check(count == 9 && grown[6] && grown[18] && !grown[0], "radius 1 gives a 3 x 3 square");
    check(dilateSquare(dot, 5, 5, 40) == std::vector<std::uint8_t>(25, 1), "radius capped at the size");

    // Anchors: six inside a central square, six in the ring around it.
    std::vector<std::uint8_t> square(256 * 256, 0);
    for (std::size_t y = 100; y < 156; ++y)
        for (std::size_t x = 100; x < 156; ++x) square[y * 256 + x] = 1;
    const auto anchors = anchorPoints(square);
    std::size_t in = 0, out = 0;
    bool placed = true;
    for (const auto& a : anchors) {
        const float cx = (a.x - 1.5f) / 4.0f, cy = (a.y - 1.5f) / 4.0f;
        const bool inner = cx >= 103 && cx < 153 && cy >= 103 && cy < 153;
        const bool ring = (cx < 94 || cx >= 162 || cy < 94 || cy >= 162) && cx >= 78 && cx < 178 && cy >= 78 && cy < 178;
        placed &= a.positive ? inner : ring;
        (a.positive ? in : out) += 1;
    }
    check(in == 6 && out == 6 && placed, "six inside, six in the ring");
    check(throwsInvalid([] { anchorPoints(std::vector<std::uint8_t>(10)); }), "anchor grid size checked");

    // Logit upsampling keeps a constant.
    const auto flat = upsampleLogits(std::vector<float>(256 * 256, 3.5f));
    check(flat.size() == 1024 * 1024 && flat.front() == 3.5f && flat.back() == 3.5f, "constant logits stay constant");

    // Prompt contract.
    const auto image = gradient(400, 300);
    const auto guide = rectangle(400, 300, {120, 80, 260, 220});
    const PixelBox whole{0, 0, 400, 300};
    const auto prompt = gesturePrompt(image, guide, whole, GesturePromptKind::Mask);
    check(prompt.view.width == 1024 && prompt.view.values.size() == 1024 * 1024 * 3, "1024 view");
    check(prompt.placement.left == 0 && prompt.placement.right == 1024 && prompt.placement.top == 128
              && prompt.placement.bottom == 896, "landscape area centred vertically");
    check(prompt.request.previousLogits.size() == 256 * 256 && prompt.answer == GestureAnswer::Dynamic, "mask prompt");
    const auto weak = gesturePrompt(image, guide, whole, GesturePromptKind::WeakMask);
    check(weak.answer == GestureAnswer::FirstAlternative && weak.request.previousLogits[128 * 256 + 128] == 0.25f * prompt.request.previousLogits[128 * 256 + 128],
          "weak prompt at a quarter of the strength");
    check(throwsInvalid([&] { gesturePrompt(gradient(10, 10), guide, whole, GesturePromptKind::Mask); }),
          "sizes must agree");
    check(throwsInvalid([&] { gesturePrompt(image, guide, PixelBox{0, 0, 100, 60}, GesturePromptKind::Mask); }),
          "empty gesture in the area refused");
    check(throwsInvalid([&] { gesturePrompt(image, guide, PixelBox{0, 0, 500, 300}, GesturePromptKind::Mask); }),
          "area outside the photo refused");
    // The view reaches the encoder unchanged.
    const auto input = segmentationInput(prompt.view);
    check(std::abs(input[0] - (prompt.view.values[0] - 0.485f) / 0.229f) < 1e-5f, "a 1024 view is not resampled");

    // Answer back to the photo: outside the area, the gesture is kept.
    const PixelBox part{100, 60, 300, 260};
    const auto local = gesturePrompt(image, guide, part, GesturePromptKind::Mask);
    const auto full = gestureMask(sameCandidates(std::vector<float>(256 * 256, -5.0f)), local, guide);
    check(full.values[0] == 0 && full.values[150 * 400 + 200] == 0, "negative answer empties the area");
    auto outside = guide;
    outside.values[5] = 1;
    const auto kept = gestureMask(sameCandidates(std::vector<float>(256 * 256, -5.0f)), local, outside);
    check(kept.values[5] == 255, "gesture kept outside the area");
    check(throwsInvalid([&] { gestureMask(SegmentationResult{}, local, guide); }), "failed answer refused");

    // Kept answer: the alternative with the highest predicted IoU, or the first one.
    auto answers = sameCandidates(std::vector<float>(256 * 256, -5.0f));
    answers.candidates[2] = {std::vector<float>(256 * 256, 5.0f), 0.9f, 1.0f};
    auto best = local;
    best.answer = GestureAnswer::BestAlternative;
    check(gestureMask(answers, best, guide).values[150 * 400 + 200] == 255, "best alternative kept");
    best.answer = GestureAnswer::FirstAlternative;
    check(gestureMask(answers, best, guide).values[150 * 400 + 200] == 0, "first alternative kept");

    // The user's clicks, after the anchors and in the view's coordinates.
    auto clicked = local;
    const std::size_t before = clicked.request.clicks.size();
    const std::size_t lost = addClicks(clicked, {{0.5f, 0.5f, true}, {0.0f, 0.0f, false}}, 400, 300);
    check(lost == 1 && clicked.request.clicks.size() == before + 1, "a click outside the area is counted, not sent");
    // Pixel (200, 150) of the 200 x 200 area starting at (100, 60): 50 % and 45 % of the view.
    const auto& sent = clicked.request.clicks.back();
    check(sent.positive && std::abs(sent.x - 0.5f) < 1e-6f && std::abs(sent.y - 0.45f) < 1e-6f,
          "a click lands where the view shows it");
    auto letterboxed = prompt;
    addClicks(letterboxed, {{0.25f, 0.0f, false}}, 400, 300);
    check(!letterboxed.request.clicks.back().positive && std::abs(letterboxed.request.clicks.back().x - 0.25f) < 1e-6f
              && std::abs(letterboxed.request.clicks.back().y - 0.125f) < 1e-6f, "the letterbox shifts the click");
    check(throwsInvalid([&] { addClicks(clicked, {}, 200, 100); }), "a prompt of another photo is refused");

    // The area widens for what a click keeps beyond it, not for an exclusion nor a click off the photo.
    const auto small = rectangle(4000, 3000, {1000, 1000, 1100, 1100});
    const auto alone = gestureArea(small);
    const auto same = [&](const std::optional<PixelBox>& box) {
        return box && box->left == alone->left && box->top == alone->top && box->right == alone->right
            && box->bottom == alone->bottom;
    };
    check(same(gestureArea(small, {{0.26f, 0.35f, true}, {0.9f, 0.9f, false}, {1.5f, 0.5f, true}})),
          "clicks that do not widen the area");
    const auto wider = gestureArea(small, {{0.5f, 0.5f, true}});
    check(wider && wider->left == alone->left && wider->top == alone->top && wider->right == 2129
              && wider->bottom == 1629, "a kept part beyond the area is shown with a margin");
    check(!gestureArea(BinaryMask{4, 3, std::vector<std::uint8_t>(12, 0)}, {{0.5f, 0.5f, true}}),
          "a click alone makes no gesture");
}

template <typename T>
std::vector<T> readValues(const std::string& path, std::size_t count)
{
    std::vector<T> values(count);
    std::ifstream stream(path, std::ios::binary);
    if (!stream.read(reinterpret_cast<char*>(values.data()), std::streamsize(count * sizeof(T)))) return {};
    return values;
}

void parity(const std::string& folder)
{
    std::ifstream description(folder + "/case.txt");
    std::string line;
    std::size_t cases = 0;
    std::getline(description, line);
    std::istringstream(line) >> cases;
    check(cases > 0, "reference cases present");
    std::size_t caseIndex = 0;
    while (caseIndex < cases && std::getline(description, line)) {
        if (line.empty() || line[0] == '#') continue;
        const std::size_t k = caseIndex++;
        std::istringstream header(line);
        std::size_t width, height;
        PixelBox area, placement;
        header >> width >> height >> area.left >> area.top >> area.right >> area.bottom >> placement.left
            >> placement.top >> placement.right >> placement.bottom;
        const std::string tag = "case " + std::to_string(k);
        Rgb8Image image{width, height, readValues<std::uint8_t>(folder + "/image-" + std::to_string(k) + ".bin", width * height * 3)};
        BinaryMask guide{width, height, readValues<std::uint8_t>(folder + "/guide-" + std::to_string(k) + ".bin", width * height)};
        const auto view = readValues<std::uint8_t>(folder + "/view-" + std::to_string(k) + ".bin", 1024 * 1024 * 3);
        const auto logits = readValues<float>(folder + "/logits-" + std::to_string(k) + ".bin", 256 * 256);
        const auto expected = readValues<std::uint8_t>(folder + "/expected-" + std::to_string(k) + ".bin", width * height);
        if (image.values.empty() || guide.values.empty() || view.empty() || logits.empty() || expected.empty()) {
            check(false, tag + ": files readable");
            return;
        }
        for (const auto& [name, kind] : {std::pair{std::string("mask"), GesturePromptKind::Mask},
                                         std::pair{std::string("weak"), GesturePromptKind::WeakMask}}) {
            std::getline(description, line);
            std::istringstream variant(line);
            std::string label;
            std::size_t count = 0;
            int multi = 0;
            variant >> label >> count >> multi;
            std::vector<Anchor> anchors(count);
            std::size_t positives = 0;
            for (auto& a : anchors) {
                std::getline(description, line);
                std::istringstream point(line);
                int positive = 0;
                point >> a.x >> a.y >> positive;
                a.positive = positive == 1;
                positives += a.positive;
            }
            const auto input = readValues<float>(folder + "/input-" + std::to_string(k) + "-" + name + ".bin", 256 * 256);
            const std::string where = tag + " " + name;
            check(label == name && !input.empty(), where + ": description");
            if (kind == GesturePromptKind::WeakMask && !positives) {
                check(throwsInvalid([&] { gesturePrompt(image, guide, area, kind); }), where + ": no inside anchor refused");
                continue;
            }
            const auto prompt = gesturePrompt(image, guide, area, kind);
            check(prompt.placement.left == placement.left && prompt.placement.top == placement.top
                      && prompt.placement.right == placement.right && prompt.placement.bottom == placement.bottom,
                  where + ": placement");
            std::size_t viewMismatch = 0;
            for (std::size_t i = 0; i < view.size(); ++i)
                viewMismatch += prompt.view.values[i] != static_cast<float>(view[i]) / 255.0f;
            check(!viewMismatch, where + ": view identical (" + std::to_string(viewMismatch) + " samples differ)");
            check(prompt.request.previousLogits == input, where + ": mask input identical");
            bool same = prompt.request.clicks.size() == anchors.size();
            for (std::size_t i = 0; same && i < anchors.size(); ++i) {
                const auto& c = prompt.request.clicks[i];
                same = c.x * 1024.0f == anchors[i].x && c.y * 1024.0f == anchors[i].y && c.positive == anchors[i].positive;
            }
            check(same, where + ": anchors identical");
            check((prompt.answer == GestureAnswer::FirstAlternative) == (multi == 1), where + ": kept candidate");
            // Post-processing of the same raw logits back to the photo.
            const auto mask = gestureMask(sameCandidates(logits), prompt, guide);
            std::size_t differ = 0;
            for (std::size_t i = 0; i < expected.size(); ++i) differ += mask.values[i] != expected[i];
            const double share = static_cast<double>(differ) / static_cast<double>(expected.size());
            std::cout << where << ": " << differ << " pixels differ from the reference mask (" << share * 100 << " %)\n";
            check(share <= 1e-5, where + ": final mask within 0.001 % of the reference");
        }
    }
    check(caseIndex == cases, "every reference case read");
}
} // namespace

int main(int argc, char** argv)
{
    contract();
    if (argc > 1) parity(argv[1]);
    std::cout << (failures ? "FAILED" : "passed") << " (" << failures << " failure(s))\n";
    return failures ? 1 : 0;
}
