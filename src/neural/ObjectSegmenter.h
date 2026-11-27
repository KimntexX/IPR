#ifndef IPR_NEURAL_OBJECTSEGMENTER_H
#define IPR_NEURAL_OBJECTSEGMENTER_H

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <list>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

// Click segmentation (B5 D3): an image encoder analyses a photo once, a light
// decoder answers each click. The model is a pair of ONNX files with the
// contract of tests/detection/export_sam21_onnx.py; it is replaceable.
namespace ipr::neural {

constexpr std::size_t kSegmentationInputSide = 1024;
constexpr std::size_t kSegmentationMaskSide = 256;
constexpr std::size_t kSegmentationCandidates = 4;

// Display-referred RGB of the analysed image, interleaved, values in [0, 1].
struct RgbImage {
    std::size_t width = 0;
    std::size_t height = 0;
    std::vector<float> values;
};

// Encoder output for one image. It depends on the source only, never on edits.
struct ImageEmbedding {
    std::size_t width = 0;  // analysed image size, for the coordinate contract
    std::size_t height = 0;
    std::vector<float> embed;     // 1 x 256 x 64 x 64
    std::vector<float> highRes0;  // 1 x 32 x 256 x 256
    std::vector<float> highRes1;  // 1 x 64 x 128 x 128
    std::size_t bytes() const noexcept;
};

// Normalized coordinates of the analysed image: (0, 0) top-left corner,
// (1, 1) bottom-right corner. A negative click excludes the region.
struct Click {
    float x = 0.0f;
    float y = 0.0f;
    bool positive = true;
};

struct SegmentationRequest {
    std::vector<Click> clicks;
    // Logits of a previous answer (256 x 256) to refine it, or empty.
    std::vector<float> previousLogits;
};

struct MaskCandidate {
    std::vector<float> logits;  // 256 x 256, raw; clamped to [-32, 32] only when fed back as previousLogits
    float predictedIoU = 0.0f;
    float stability = 0.0f;
};

enum class SegmentationStatus { Success, Cancelled, InvalidInput, Unavailable, Failed };

struct AnalysisResult {
    SegmentationStatus status = SegmentationStatus::Failed;
    std::shared_ptr<const ImageEmbedding> embedding;
    std::string error;
    explicit operator bool() const noexcept { return status == SegmentationStatus::Success; }
};

struct SegmentationResult {
    SegmentationStatus status = SegmentationStatus::Failed;
    std::vector<MaskCandidate> candidates;  // token 0 (single mask), then the three alternatives
    std::size_t chosen = 0;
    std::string error;
    explicit operator bool() const noexcept { return status == SegmentationStatus::Success; }
};

struct SegmenterOptions {
    std::string encoderPath;
    std::string decoderPath;
    bool preferDirectML = true;
    int cpuThreads = 8;
};

// Owns the two runtime sessions; calls are serialized. The analysis can be
// cancelled while the encoder runs; the decoder is short and is not.
class ObjectSegmenter {
public:
    explicit ObjectSegmenter(SegmenterOptions options);
    ~ObjectSegmenter();
    ObjectSegmenter(const ObjectSegmenter&) = delete;
    ObjectSegmenter& operator=(const ObjectSegmenter&) = delete;

    AnalysisResult analyse(const RgbImage& image, const std::function<bool()>& cancelled = {});
    SegmentationResult segment(const ImageEmbedding& embedding, const SegmentationRequest& request);
    std::string engine() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

// Encoder input: 1024 x 1024 resize (triangle filter widened when reducing,
// as torchvision with antialiasing), ImageNet normalization, planar RGB.
std::vector<float> segmentationInput(const RgbImage& image);

// Share of pixels kept between the logit thresholds -0.05 and +0.05.
float maskStability(const std::vector<float>& logits);

// Same choice as SAM2ImagePredictor: best alternative for one click; for
// several, the single mask unless it is unstable (below 0.98).
std::size_t chooseCandidate(const std::vector<MaskCandidate>& candidates, std::size_t clickCount);

// Bilinear upsampling of 256 x 256 logits to the analysed image, threshold at
// zero: 255 inside the object, 0 outside.
std::vector<std::uint8_t> maskFromLogits(const std::vector<float>& logits, std::size_t width,
                                         std::size_t height);

// Analyses kept by source fingerprint, least recently used dropped first.
// Losing an entry costs only a new analysis.
class EmbeddingCache {
public:
    explicit EmbeddingCache(std::size_t budgetBytes);
    std::shared_ptr<const ImageEmbedding> find(const std::string& key);
    void insert(const std::string& key, std::shared_ptr<const ImageEmbedding> embedding);
    void clear();
    std::size_t bytes() const;
    std::size_t size() const;

private:
    using Entry = std::pair<std::string, std::shared_ptr<const ImageEmbedding>>;
    mutable std::mutex mutex_;
    std::size_t budget_;
    std::size_t bytes_ = 0;
    std::list<Entry> order_;
    std::unordered_map<std::string, std::list<Entry>::iterator> index_;
};

} // namespace ipr::neural

#endif // IPR_NEURAL_OBJECTSEGMENTER_H
