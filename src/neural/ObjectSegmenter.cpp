#include "ObjectSegmenter.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <limits>
#include <stdexcept>
#include <thread>
#include <utility>

#ifdef IPR_HAS_ONNX_RUNTIME
#include <onnxruntime_cxx_api.h>
#ifdef IPR_HAS_DIRECTML
#include <dml_provider_factory.h>
#endif
#endif

namespace ipr::neural {
namespace {
constexpr std::size_t kMaskValues = kSegmentationMaskSide * kSegmentationMaskSide;
constexpr std::size_t kEmbedValues = 256 * 64 * 64;
constexpr std::size_t kHighRes0Values = 32 * 256 * 256;
constexpr std::size_t kHighRes1Values = 64 * 128 * 128;
constexpr float kLogitLimit = 32.0f;
constexpr float kStabilityDelta = 0.05f;
constexpr float kStabilityThreshold = 0.98f;

bool valid(const RgbImage& image)
{
    constexpr auto limit = static_cast<std::size_t>(std::numeric_limits<int>::max());
    if (!image.width || !image.height || image.width > limit || image.height > limit
        || image.width > std::numeric_limits<std::size_t>::max() / image.height / 3)
        return false;
    return image.values.size() == image.width * image.height * 3
        && std::all_of(image.values.begin(), image.values.end(), [](float x) { return std::isfinite(x); });
}

bool valid(const ImageEmbedding& embedding)
{
    return embedding.width && embedding.height && embedding.embed.size() == kEmbedValues
        && embedding.highRes0.size() == kHighRes0Values && embedding.highRes1.size() == kHighRes1Values;
}

bool valid(const SegmentationRequest& request)
{
    if (request.clicks.empty() || request.clicks.size() > 64) return false;
    for (const auto& click : request.clicks)
        if (!std::isfinite(click.x) || !std::isfinite(click.y) || click.x < 0 || click.x > 1
            || click.y < 0 || click.y > 1)
            return false;
    return request.previousLogits.empty()
        || (request.previousLogits.size() == kMaskValues
            && std::all_of(request.previousLogits.begin(), request.previousLogits.end(),
                           [](float x) { return std::isfinite(x); }));
}

// Weights of one output sample along one axis (torchvision/PIL antialiased bilinear).
struct Taps {
    std::size_t first = 0;
    std::vector<float> weights;
};

std::vector<Taps> resampling(std::size_t input, std::size_t output)
{
    const double scale = static_cast<double>(input) / static_cast<double>(output);
    const double support = std::max(1.0, scale);
    std::vector<Taps> taps(output);
    for (std::size_t i = 0; i < output; ++i) {
        const double centre = (static_cast<double>(i) + 0.5) * scale;
        const auto low = static_cast<std::int64_t>(std::max(0.0, std::floor(centre - support + 0.5)));
        const auto high = static_cast<std::int64_t>(
            std::min(static_cast<double>(input), std::floor(centre + support + 0.5)));
        double total = 0;
        auto& tap = taps[i];
        tap.first = static_cast<std::size_t>(low);
        for (auto j = low; j < high; ++j) {
            const double w = std::max(0.0, 1.0 - std::abs((static_cast<double>(j) - centre + 0.5) / support));
            tap.weights.push_back(static_cast<float>(w));
            total += w;
        }
        if (total > 0)
            for (auto& w : tap.weights) w = static_cast<float>(w / total);
    }
    return taps;
}

std::vector<float> clampedLogits(const float* values)
{
    std::vector<float> logits(values, values + kMaskValues);
    for (auto& v : logits) v = std::clamp(v, -kLogitLimit, kLogitLimit);
    return logits;
}
} // namespace

std::size_t ImageEmbedding::bytes() const noexcept
{
    return (embed.size() + highRes0.size() + highRes1.size()) * sizeof(float);
}

std::vector<float> segmentationInput(const RgbImage& image)
{
    if (!valid(image)) throw std::invalid_argument("Invalid RGB image");
    constexpr std::size_t side = kSegmentationInputSide;
    constexpr std::array<float, 3> mean{0.485f, 0.456f, 0.406f};
    constexpr std::array<float, 3> deviation{0.229f, 0.224f, 0.225f};
    const auto columns = resampling(image.width, side);
    const auto rows = resampling(image.height, side);
    // Horizontal pass on every source row, then vertical pass.
    std::vector<float> horizontal(image.height * side * 3);
    for (std::size_t y = 0; y < image.height; ++y) {
        const float* source = image.values.data() + y * image.width * 3;
        for (std::size_t x = 0; x < side; ++x) {
            std::array<float, 3> sum{};
            const auto& tap = columns[x];
            for (std::size_t k = 0; k < tap.weights.size(); ++k) {
                const float* pixel = source + (tap.first + k) * 3;
                for (std::size_t c = 0; c < 3; ++c) sum[c] += tap.weights[k] * pixel[c];
            }
            for (std::size_t c = 0; c < 3; ++c) horizontal[(y * side + x) * 3 + c] = sum[c];
        }
    }
    std::vector<float> planar(3 * side * side);
    for (std::size_t y = 0; y < side; ++y) {
        const auto& tap = rows[y];
        for (std::size_t x = 0; x < side; ++x) {
            std::array<float, 3> sum{};
            for (std::size_t k = 0; k < tap.weights.size(); ++k) {
                const float* pixel = horizontal.data() + ((tap.first + k) * side + x) * 3;
                for (std::size_t c = 0; c < 3; ++c) sum[c] += tap.weights[k] * pixel[c];
            }
            for (std::size_t c = 0; c < 3; ++c)
                planar[c * side * side + y * side + x] = (sum[c] - mean[c]) / deviation[c];
        }
    }
    return planar;
}

float maskStability(const std::vector<float>& logits)
{
    std::size_t inner = 0, outer = 0;
    for (float v : logits) {
        inner += v > kStabilityDelta;
        outer += v > -kStabilityDelta;
    }
    return outer ? static_cast<float>(inner) / static_cast<float>(outer) : 1.0f;
}

std::size_t chooseCandidate(const std::vector<MaskCandidate>& candidates, std::size_t clickCount)
{
    if (candidates.size() != kSegmentationCandidates || !clickCount)
        throw std::invalid_argument("Four candidates and at least one click are required");
    std::size_t best = 1;
    for (std::size_t i = 2; i < candidates.size(); ++i)
        if (candidates[i].predictedIoU > candidates[best].predictedIoU) best = i;
    if (clickCount == 1) return best;
    return candidates[0].stability >= kStabilityThreshold ? 0 : best;
}

std::vector<std::uint8_t> maskFromLogits(const std::vector<float>& logits, std::size_t width,
                                         std::size_t height)
{
    if (logits.size() != kMaskValues || !width || !height)
        throw std::invalid_argument("A 256 x 256 logit map and a positive size are required");
    // Same sampling as torch bilinear interpolation without corner alignment.
    auto axis = [](std::size_t output, std::vector<std::size_t>& low, std::vector<float>& fraction) {
        low.resize(output);
        fraction.resize(output);
        const double scale = static_cast<double>(kSegmentationMaskSide) / static_cast<double>(output);
        for (std::size_t i = 0; i < output; ++i) {
            const double s = std::max(0.0, (static_cast<double>(i) + 0.5) * scale - 0.5);
            low[i] = std::min(static_cast<std::size_t>(s), kSegmentationMaskSide - 1);
            fraction[i] = static_cast<float>(s - static_cast<double>(low[i]));
        }
    };
    std::vector<std::size_t> x0, y0;
    std::vector<float> fx, fy;
    axis(width, x0, fx);
    axis(height, y0, fy);
    std::vector<std::uint8_t> mask(width * height);
    for (std::size_t y = 0; y < height; ++y) {
        const auto y1 = std::min(y0[y] + 1, kSegmentationMaskSide - 1);
        const float* top = logits.data() + y0[y] * kSegmentationMaskSide;
        const float* bottom = logits.data() + y1 * kSegmentationMaskSide;
        for (std::size_t x = 0; x < width; ++x) {
            const auto x1 = std::min(x0[x] + 1, kSegmentationMaskSide - 1);
            const float upper = top[x0[x]] + fx[x] * (top[x1] - top[x0[x]]);
            const float lower = bottom[x0[x]] + fx[x] * (bottom[x1] - bottom[x0[x]]);
            mask[y * width + x] = upper + fy[y] * (lower - upper) > 0.0f ? 255 : 0;
        }
    }
    return mask;
}

EmbeddingCache::EmbeddingCache(std::size_t budgetBytes) : budget_(budgetBytes) {}

std::shared_ptr<const ImageEmbedding> EmbeddingCache::find(const std::string& key)
{
    std::lock_guard<std::mutex> lock(mutex_);
    const auto found = index_.find(key);
    if (found == index_.end()) return {};
    order_.splice(order_.begin(), order_, found->second);
    return found->second->second;
}

void EmbeddingCache::insert(const std::string& key, std::shared_ptr<const ImageEmbedding> embedding)
{
    if (!embedding) return;
    std::lock_guard<std::mutex> lock(mutex_);
    if (const auto found = index_.find(key); found != index_.end()) {
        bytes_ -= found->second->second->bytes();
        order_.erase(found->second);
        index_.erase(found);
    }
    const auto size = embedding->bytes();
    if (size > budget_) return;
    order_.emplace_front(key, std::move(embedding));
    index_[key] = order_.begin();
    bytes_ += size;
    while (bytes_ > budget_) {
        bytes_ -= order_.back().second->bytes();
        index_.erase(order_.back().first);
        order_.pop_back();
    }
}

void EmbeddingCache::clear()
{
    std::lock_guard<std::mutex> lock(mutex_);
    order_.clear();
    index_.clear();
    bytes_ = 0;
}

std::size_t EmbeddingCache::bytes() const
{
    std::lock_guard<std::mutex> lock(mutex_);
    return bytes_;
}

std::size_t EmbeddingCache::size() const
{
    std::lock_guard<std::mutex> lock(mutex_);
    return order_.size();
}

struct ObjectSegmenter::Impl {
    explicit Impl(SegmenterOptions value) : options(std::move(value)) {}
    SegmenterOptions options;
    mutable std::mutex mutex;
    std::string provider = "Unavailable";
#ifdef IPR_HAS_ONNX_RUNTIME
    Ort::Env environment{ORT_LOGGING_LEVEL_WARNING, "IPR object segmentation"};
    std::unique_ptr<Ort::Session> encoder;
    std::unique_ptr<Ort::Session> decoder;

    std::unique_ptr<Ort::Session> create(const std::string& file, bool directML)
    {
        Ort::SessionOptions settings;
        settings.SetIntraOpNumThreads(options.cpuThreads);
        settings.SetExecutionMode(ExecutionMode::ORT_SEQUENTIAL);
        settings.DisableMemPattern();
#ifdef IPR_HAS_DIRECTML
        if (directML) Ort::ThrowOnError(OrtSessionOptionsAppendExecutionProvider_DML(settings, 0));
#else
        (void)directML;
#endif
        return std::make_unique<Ort::Session>(environment, std::filesystem::u8path(file).c_str(), settings);
    }

    void initialize()
    {
        if (encoder && decoder) return;
        if (options.encoderPath.empty() || options.decoderPath.empty() || options.cpuThreads < 1)
            throw std::invalid_argument("Encoder and decoder paths and a positive thread count are required");
#ifdef IPR_HAS_DIRECTML
        if (options.preferDirectML) {
            try {
                encoder = create(options.encoderPath, true);
                provider = "DirectML";
            } catch (const Ort::Exception&) {
                encoder.reset();
            }
        }
#endif
        if (!encoder) {
            encoder = create(options.encoderPath, false);
            provider = "CPU";
        }
        // The decoder is small and its point count varies: the CPU answers a click quickly.
        decoder = create(options.decoderPath, false);
        if (encoder->GetInputCount() != 1 || encoder->GetOutputCount() != 3
            || decoder->GetInputCount() != 7 || decoder->GetOutputCount() != 3) {
            encoder.reset();
            decoder.reset();
            provider = "Unavailable";
            throw std::invalid_argument("The segmentation model does not follow the encoder/decoder contract");
        }
    }
#endif
};

ObjectSegmenter::ObjectSegmenter(SegmenterOptions options)
    : impl_(std::make_unique<Impl>(std::move(options))) {}
ObjectSegmenter::~ObjectSegmenter() = default;

std::string ObjectSegmenter::engine() const
{
    std::lock_guard<std::mutex> lock(impl_->mutex);
    return impl_->provider;
}

AnalysisResult ObjectSegmenter::analyse(const RgbImage& image, const std::function<bool()>& cancelled)
{
    auto stop = [&] { return cancelled && cancelled(); };
    if (!valid(image)) return {SegmentationStatus::InvalidInput, {}, "Invalid RGB image"};
    if (stop()) return {SegmentationStatus::Cancelled, {}, {}};
#ifndef IPR_HAS_ONNX_RUNTIME
    return {SegmentationStatus::Unavailable, {}, "ONNX Runtime is not enabled in this build"};
#else
    std::lock_guard<std::mutex> lock(impl_->mutex);
    try {
        impl_->initialize();
        auto input = segmentationInput(image);
        if (stop()) return {SegmentationStatus::Cancelled, {}, {}};
        auto memory = Ort::MemoryInfo::CreateCpu(OrtArenaAllocator, OrtMemTypeDefault);
        const std::array<std::int64_t, 4> shape{1, 3, kSegmentationInputSide, kSegmentationInputSide};
        auto tensor = Ort::Value::CreateTensor<float>(memory, input.data(), input.size(), shape.data(), shape.size());
        const char* inputNames[] = {"image"};
        const char* outputNames[] = {"image_embed", "high_res_0", "high_res_1"};
        Ort::RunOptions run;
        // A watcher turns a cancellation into a runtime termination, then is always joined.
        std::atomic<bool> finished{false};
        std::thread watcher;
        if (cancelled)
            watcher = std::thread([&] {
                while (!finished.load()) {
                    if (cancelled()) {
                        run.SetTerminate();
                        return;
                    }
                    std::this_thread::sleep_for(std::chrono::milliseconds(20));
                }
            });
        struct Join {
            std::atomic<bool>& finished;
            std::thread& thread;
            ~Join()
            {
                finished = true;
                if (thread.joinable()) thread.join();
            }
        } join{finished, watcher};
        std::vector<Ort::Value> outputs;
        try {
            outputs = impl_->encoder->Run(run, inputNames, &tensor, 1, outputNames, 3);
        } catch (const Ort::Exception&) {
            if (stop()) return {SegmentationStatus::Cancelled, {}, {}};
            throw;
        }
        if (stop()) return {SegmentationStatus::Cancelled, {}, {}};
        auto embedding = std::make_shared<ImageEmbedding>();
        embedding->width = image.width;
        embedding->height = image.height;
        const std::array<std::pair<std::vector<float>*, std::size_t>, 3> targets{{
            {&embedding->embed, kEmbedValues}, {&embedding->highRes0, kHighRes0Values},
            {&embedding->highRes1, kHighRes1Values}}};
        for (std::size_t i = 0; i < 3; ++i) {
            if (outputs[i].GetTensorTypeAndShapeInfo().GetElementCount() != targets[i].second)
                throw std::runtime_error("Unexpected encoder output size");
            const float* values = outputs[i].GetTensorData<float>();
            targets[i].first->assign(values, values + targets[i].second);
        }
        return {SegmentationStatus::Success, std::move(embedding), {}};
    } catch (const std::invalid_argument& error) {
        return {SegmentationStatus::Unavailable, {}, error.what()};
    } catch (const std::exception& error) {
        return {SegmentationStatus::Failed, {}, error.what()};
    }
#endif
}

SegmentationResult ObjectSegmenter::segment(const ImageEmbedding& embedding, const SegmentationRequest& request)
{
    if (!valid(embedding) || !valid(request))
        return {SegmentationStatus::InvalidInput, {}, 0, "Invalid analysis or clicks"};
#ifndef IPR_HAS_ONNX_RUNTIME
    return {SegmentationStatus::Unavailable, {}, 0, "ONNX Runtime is not enabled in this build"};
#else
    std::lock_guard<std::mutex> lock(impl_->mutex);
    try {
        impl_->initialize();
        const auto count = request.clicks.size();
        std::vector<float> coordinates(count * 2), labels(count);
        constexpr auto side = static_cast<float>(kSegmentationInputSide);
        for (std::size_t i = 0; i < count; ++i) {
            coordinates[2 * i] = request.clicks[i].x * side;
            coordinates[2 * i + 1] = request.clicks[i].y * side;
            labels[i] = request.clicks[i].positive ? 1.0f : 0.0f;
        }
        // A previous answer comes back clamped, as SAM2ImagePredictor returns its low-resolution copy.
        std::vector<float> previous = request.previousLogits.empty()
            ? std::vector<float>(kMaskValues, 0.0f) : clampedLogits(request.previousLogits.data());
        float hasPrevious = request.previousLogits.empty() ? 0.0f : 1.0f;
        auto memory = Ort::MemoryInfo::CreateCpu(OrtArenaAllocator, OrtMemTypeDefault);
        auto tensor = [&](const float* data, std::size_t size, std::vector<std::int64_t> shape) {
            return Ort::Value::CreateTensor<float>(memory, const_cast<float*>(data), size, shape.data(), shape.size());
        };
        const auto points = static_cast<std::int64_t>(count);
        std::array<Ort::Value, 7> inputs{
            tensor(embedding.embed.data(), embedding.embed.size(), {1, 256, 64, 64}),
            tensor(embedding.highRes0.data(), embedding.highRes0.size(), {1, 32, 256, 256}),
            tensor(embedding.highRes1.data(), embedding.highRes1.size(), {1, 64, 128, 128}),
            tensor(coordinates.data(), coordinates.size(), {1, points, 2}),
            tensor(labels.data(), labels.size(), {1, points}),
            tensor(previous.data(), previous.size(), {1, 1, 256, 256}),
            tensor(&hasPrevious, 1, {1})};
        const char* inputNames[] = {"image_embed", "high_res_0", "high_res_1", "point_coords",
                                    "point_labels", "mask_input", "has_mask_input"};
        const char* outputNames[] = {"masks", "iou", "object_score"};
        auto outputs = impl_->decoder->Run(Ort::RunOptions{}, inputNames, inputs.data(), inputs.size(),
                                           outputNames, 3);
        if (outputs[0].GetTensorTypeAndShapeInfo().GetElementCount() != kSegmentationCandidates * kMaskValues
            || outputs[1].GetTensorTypeAndShapeInfo().GetElementCount() != kSegmentationCandidates)
            throw std::runtime_error("Unexpected decoder output size");
        const float* masks = outputs[0].GetTensorData<float>();
        const float* iou = outputs[1].GetTensorData<float>();
        SegmentationResult result{SegmentationStatus::Success, {}, 0, {}};
        for (std::size_t i = 0; i < kSegmentationCandidates; ++i) {
            MaskCandidate candidate;
            // Raw logits: SAM upsamples them before any clamping (stability is measured on them too).
            candidate.logits.assign(masks + i * kMaskValues, masks + (i + 1) * kMaskValues);
            candidate.stability = maskStability(candidate.logits);
            candidate.predictedIoU = iou[i];
            result.candidates.push_back(std::move(candidate));
        }
        result.chosen = chooseCandidate(result.candidates, count);
        return result;
    } catch (const std::invalid_argument& error) {
        return {SegmentationStatus::Unavailable, {}, 0, error.what()};
    } catch (const std::exception& error) {
        return {SegmentationStatus::Failed, {}, 0, error.what()};
    }
#endif
}

} // namespace ipr::neural
