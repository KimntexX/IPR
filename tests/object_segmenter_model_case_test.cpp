// The click segmentation with the real exported model on a real photo, against the
// PyTorch reference written by tests/detection/make_segmentation_reference.py.
// Arguments: encoder.onnx decoder.onnx reference-case-folder
#include "ObjectSegmenter.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

namespace {
using namespace ipr::neural;
using Clock = std::chrono::steady_clock;

template <typename T>
std::vector<T> readValues(const std::string& path, std::size_t count)
{
    std::vector<T> values(count);
    std::ifstream stream(path, std::ios::binary);
    if (!stream.read(reinterpret_cast<char*>(values.data()), std::streamsize(count * sizeof(T)))) return {};
    return values;
}

double milliseconds(Clock::time_point start)
{
    return std::chrono::duration<double, std::milli>(Clock::now() - start).count();
}

double overlap(const std::vector<std::uint8_t>& a, const std::vector<std::uint8_t>& b)
{
    std::size_t both = 0, either = 0;
    for (std::size_t i = 0; i < a.size(); ++i) {
        both += a[i] && b[i];
        either += a[i] || b[i];
    }
    return either ? static_cast<double>(both) / static_cast<double>(either) : 1.0;
}

std::vector<std::uint8_t> positive(const float* logits, std::size_t count)
{
    std::vector<std::uint8_t> mask(count);
    for (std::size_t i = 0; i < count; ++i) mask[i] = logits[i] > 0;
    return mask;
}

bool run(const std::string& encoder, const std::string& decoder, const std::string& folder, bool directML)
{
    std::ifstream description(folder + "/case.txt");
    std::size_t width = 0, height = 0, cases = 0;
    if (!(description >> width >> height >> cases)) return false;
    RgbImage image{width, height, readValues<float>(folder + "/image.bin", width * height * 3)};
    const auto expectedInput = readValues<float>(folder + "/input.bin", 3 * 1024 * 1024);
    if (image.values.empty() || expectedInput.empty()) return false;
    bool passed = true;

    const auto input = segmentationInput(image);
    float worstInput = 0;
    for (std::size_t i = 0; i < input.size(); ++i) worstInput = std::max(worstInput, std::abs(input[i] - expectedInput[i]));
    std::cout << "input largest difference " << worstInput << '\n';
    passed &= worstInput < 2e-3f;

    ObjectSegmenter segmenter({encoder, decoder, directML, 8});
    auto start = Clock::now();
    const auto analysis = segmenter.analyse(image);
    const double analysisTime = milliseconds(start);
    if (!analysis) {
        std::cerr << "FAILED: analysis " << analysis.error << '\n';
        return false;
    }
    start = Clock::now();
    const auto again = segmenter.analyse(image);
    const double warmTime = milliseconds(start);
    std::cout << "engine " << segmenter.engine() << ", first analysis (with loading) " << analysisTime
              << " ms, next analysis " << warmTime << " ms, " << analysis.embedding->bytes() / 1048576.0 << " MiB\n";
    passed &= again && again.embedding->embed == analysis.embedding->embed;
    constexpr std::size_t lowCount = kSegmentationMaskSide * kSegmentationMaskSide;
    for (std::size_t k = 0; k < cases; ++k) {
        std::size_t count = 0;
        description >> count;
        SegmentationRequest request;
        for (std::size_t i = 0; i < count; ++i) {
            Click click;
            int label = 0;
            description >> click.x >> click.y >> label;
            click.positive = label == 1;
            request.clicks.push_back(click);
        }
        std::size_t chosen = 0;
        std::vector<float> iou(4);
        description >> chosen >> iou[0] >> iou[1] >> iou[2] >> iou[3];
        const auto logits = readValues<float>(folder + "/logits-" + std::to_string(k) + ".bin", 4 * lowCount);
        const auto mask = readValues<std::uint8_t>(folder + "/mask-" + std::to_string(k) + ".bin", width * height);
        if (logits.empty() || mask.empty()) return false;
        start = Clock::now();
        const auto result = segmenter.segment(*analysis.embedding, request);
        const double clickTime = milliseconds(start);
        if (!result) {
            std::cerr << "FAILED: click " << k << ' ' << result.error << '\n';
            return false;
        }
        const auto& ours = result.candidates[result.chosen].logits;
        const double lowIoU = overlap(positive(ours.data(), lowCount), positive(logits.data() + chosen * lowCount, lowCount));
        start = Clock::now();
        const auto full = maskFromLogits(ours, width, height);
        const double upsampleTime = milliseconds(start);
        const double fullIoU = overlap(full, mask);
        const float iouError = std::abs(result.candidates[result.chosen].predictedIoU - iou[chosen]);
        std::cout << "case " << k << ": chosen " << result.chosen << "/" << chosen << ", low-res IoU " << lowIoU
                  << ", full IoU " << fullIoU << ", predicted IoU error " << iouError << ", click " << clickTime
                  << " ms, upsampling " << upsampleTime << " ms\n";
        passed &= result.chosen == chosen && lowIoU > 0.98 && fullIoU > 0.98 && iouError < 0.02f;
    }

    // A cancellation during the encoder ends the analysis early.
    std::atomic<bool> cancel{false};
    start = Clock::now();
    const auto watchdog = Clock::now();
    const auto cancelled = segmenter.analyse(image, [&] {
        return cancel = cancel || std::chrono::duration<double, std::milli>(Clock::now() - watchdog).count() > 50;
    });
    const double cancelTime = milliseconds(start);
    std::cout << "cancelled analysis after " << cancelTime << " ms, status "
              << static_cast<int>(cancelled.status) << '\n';
    passed &= cancelled.status == SegmentationStatus::Cancelled && cancelTime < warmTime + 500;
    return passed;
}
} // namespace

int main(int argc, char** argv)
{
    if (argc != 4) {
        std::cerr << "usage: objectSegmenterModelCaseTests <encoder.onnx> <decoder.onnx> <reference folder>\n";
        return 2;
    }
    bool passed = run(argv[1], argv[2], argv[3], false);
    passed &= run(argv[1], argv[2], argv[3], true);
    std::cout << (passed ? "object segmenter model case passed\n" : "FAILED: object segmenter model case\n");
    return passed ? 0 : 1;
}
