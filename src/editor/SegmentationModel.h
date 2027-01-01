#ifndef IPR_EDITOR_SEGMENTATIONMODEL_H
#define IPR_EDITOR_SEGMENTATIONMODEL_H

#include "ObjectSegmenter.h"

#include <QByteArray>
#include <QObject>
#include <QString>

#include <memory>
#include <mutex>
#include <optional>

// Optional object segmentation model (B5), off by default like the neural
// denoiser: the preference only authorises it, nothing is analysed until a
// tool asks. The shipped model is described by packaging/segmentation-model.json
// and checked by SHA-256; a development folder (encoder.onnx, decoder.onnx),
// given by the preference segmentation/modelDir or IPR_SEGMENTATION_MODEL_DIR,
// is used as is and announced as unchecked.
namespace SegmentationModel {

struct Manifest {
    QString modelId;        // empty while no model is shipped
    QString encoderSha256;
    QString decoderSha256;
    bool shipped() const { return !modelId.isEmpty(); }
};

// Reads the manifest; a model id requires both SHA-256 and a valid contract.
std::optional<Manifest> parseManifest(const QByteArray &json, QString *reason);

struct Location {
    QString encoder;
    QString decoder;
    bool development = false;
};

// Files to load: the development folder first, else the shipped model under
// <appDir>/models/<modelId>-encoder.onnx and -decoder.onnx.
std::optional<Location> locate(const Manifest &manifest, const QString &developmentDir,
                               const QString &appDir, QString *reason);

// A shipped model must match its manifest; a development folder is not checked.
bool verify(const Manifest &manifest, const Location &location, QString *reason);

// Inference threads: the 8-thread baseline, one thread left to the interface.
int inferenceThreads(int hostThreads);

} // namespace SegmentationModel

// Owns the segmenter and the analysis cache for the application; safe to call
// from worker threads. Exposed to QML for the preferences.
class SegmentationService final : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool enabled READ enabled NOTIFY changed)
    Q_PROPERTY(bool available READ available NOTIFY changed)
    Q_PROPERTY(bool development READ development NOTIFY changed)
    Q_PROPERTY(QString reason READ reason NOTIFY changed)
    Q_PROPERTY(QString engine READ engine NOTIFY changed)

public:
    // Analyses kept for four photos (16 MiB each).
    static constexpr std::size_t CacheBudget = 64u << 20;

    explicit SegmentationService(QObject *parent = nullptr);
    // Manifest and application folder given for tests; defaults read the resource and the executable folder.
    SegmentationService(const QByteArray &manifest, const QString &appDir, QObject *parent = nullptr);

    // From the preferences segmentation/enabled and segmentation/modelDir.
    void configure(bool enabled, const QString &developmentDir);

    bool enabled() const;
    bool available() const;
    bool development() const;
    QString reason() const;
    QString engine() const;

    // The segmenter, created and checked on first request; null with the reason
    // when the preference is off or the model is missing, damaged or unloadable.
    std::shared_ptr<ipr::neural::ObjectSegmenter> segmenter(QString *reason = nullptr);
    ipr::neural::EmbeddingCache &cache() { return m_cache; }
    // Called after an analysis so that the preferences show the engine in use.
    void refreshEngine();

signals:
    void changed();

private:
    void update();
    void notify();

    mutable std::mutex m_mutex;
    std::mutex m_loadMutex;
    quint64 m_generation = 0;
    std::optional<SegmentationModel::Manifest> m_manifest;
    QString m_manifestError;
    QString m_appDir;
    bool m_enabled = false;
    QString m_developmentDir;
    std::optional<SegmentationModel::Location> m_location;
    QString m_reason;
    bool m_checked = false;
    std::shared_ptr<ipr::neural::ObjectSegmenter> m_segmenter;
    QString m_engine;
    ipr::neural::EmbeddingCache m_cache{CacheBudget};
};

#endif // IPR_EDITOR_SEGMENTATIONMODEL_H
