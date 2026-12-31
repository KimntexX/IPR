#include "SegmentationModel.h"

#include "InstalledComponents.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMetaObject>
#include <QRegularExpression>
#include <QThread>

#include <algorithm>

static void initializeSegmentationResources()
{
    Q_INIT_RESOURCE(ipr_ui_defaults);
}

namespace SegmentationModel {
namespace {

void fail(QString *reason, const QString &text)
{
    if (reason) *reason = text;
}

QString fileSha256(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) return {};
    QCryptographicHash hash(QCryptographicHash::Sha256);
    if (!hash.addData(&file)) return {};
    return QString::fromLatin1(hash.result().toHex());
}

bool names(const QJsonObject &contract, const QString &key, const QStringList &expected)
{
    QStringList found;
    for (const auto &value : contract.value(key).toArray()) found << value.toString();
    return found == expected;
}

} // namespace

std::optional<Manifest> parseManifest(const QByteArray &json, QString *reason)
{
    QJsonParseError error{};
    const QJsonDocument document = QJsonDocument::fromJson(json, &error);
    if (error.error != QJsonParseError::NoError || !document.isObject()) {
        fail(reason, QStringLiteral("segmentation model manifest is not valid JSON"));
        return std::nullopt;
    }
    const QJsonObject root = document.object();
    const QJsonObject contract = root.value(QStringLiteral("contract")).toObject();
    // The contract of ObjectSegmenter (tests/detection/export_sam21_onnx.py).
    if (root.value(QStringLiteral("schema_version")).toInt() != 1
        || contract.value(QStringLiteral("input_side")).toInt() != int(ipr::neural::kSegmentationInputSide)
        || contract.value(QStringLiteral("mask_side")).toInt() != int(ipr::neural::kSegmentationMaskSide)
        || contract.value(QStringLiteral("candidates")).toInt() != int(ipr::neural::kSegmentationCandidates)
        || !names(contract, QStringLiteral("encoder_inputs"), {QStringLiteral("image")})
        || !names(contract, QStringLiteral("encoder_outputs"),
                  {QStringLiteral("image_embed"), QStringLiteral("high_res_0"), QStringLiteral("high_res_1")})
        || !names(contract, QStringLiteral("decoder_inputs"),
                  {QStringLiteral("image_embed"), QStringLiteral("high_res_0"), QStringLiteral("high_res_1"),
                   QStringLiteral("point_coords"), QStringLiteral("point_labels"), QStringLiteral("mask_input"),
                   QStringLiteral("has_mask_input")})
        || !names(contract, QStringLiteral("decoder_outputs"),
                  {QStringLiteral("masks"), QStringLiteral("iou"), QStringLiteral("object_score")})) {
        fail(reason, QStringLiteral("segmentation model manifest does not describe the segmenter contract"));
        return std::nullopt;
    }
    Manifest manifest;
    manifest.modelId = root.value(QStringLiteral("model_id")).toString();
    manifest.encoderSha256 = root.value(QStringLiteral("encoder_sha256")).toString();
    manifest.decoderSha256 = root.value(QStringLiteral("decoder_sha256")).toString();
    static const QRegularExpression identifier(QStringLiteral("^[A-Za-z0-9][A-Za-z0-9._-]*$"));
    static const QRegularExpression hex(QStringLiteral("^[0-9a-f]{64}$"));
    if (manifest.shipped()
        && (!identifier.match(manifest.modelId).hasMatch() || !hex.match(manifest.encoderSha256).hasMatch()
            || !hex.match(manifest.decoderSha256).hasMatch())) {
        fail(reason, QStringLiteral("segmentation model manifest lacks a valid identifier or SHA-256"));
        return std::nullopt;
    }
    return manifest;
}

std::optional<Location> locate(const Manifest &manifest, const QString &developmentDir, const QString &appDir,
                               QString *reason)
{
    if (!developmentDir.isEmpty()) {
        const QDir folder(developmentDir);
        Location location{folder.filePath(QStringLiteral("encoder.onnx")),
                          folder.filePath(QStringLiteral("decoder.onnx")), true};
        if (QFileInfo::exists(location.encoder) && QFileInfo::exists(location.decoder)) return location;
        fail(reason, QCoreApplication::translate("SegmentationModel",
                                                 "Dossier de développement sans encoder.onnx et decoder.onnx : %1")
                         .arg(QDir::toNativeSeparators(developmentDir)));
        return std::nullopt;
    }
    if (!manifest.shipped()) {
        fail(reason, QCoreApplication::translate("SegmentationModel",
                                                 "Aucun modèle de détection n’est livré avec cette version."));
        return std::nullopt;
    }
    const QDir models(QDir(appDir).filePath(QStringLiteral("models")));
    Location location{models.filePath(manifest.modelId + QStringLiteral("-encoder.onnx")),
                      models.filePath(manifest.modelId + QStringLiteral("-decoder.onnx")), false};
    if (QFileInfo::exists(location.encoder) && QFileInfo::exists(location.decoder)) return location;
    fail(reason, QCoreApplication::translate("SegmentationModel", "Le modèle de détection %1 n’est pas installé.")
                     .arg(manifest.modelId) + QLatin1Char(' ') + InstalledComponents::addHint(appDir));
    return std::nullopt;
}

bool verify(const Manifest &manifest, const Location &location, QString *reason)
{
    if (location.development) return true;
    for (const auto &[file, expected] : {std::pair{location.encoder, manifest.encoderSha256},
                                         std::pair{location.decoder, manifest.decoderSha256}}) {
        const QString digest = fileSha256(file);
        if (digest.isEmpty()) {
            fail(reason, QCoreApplication::translate("SegmentationModel", "Modèle de détection illisible : %1")
                             .arg(QDir::toNativeSeparators(file)));
            return false;
        }
        if (digest != expected) {
            fail(reason, QCoreApplication::translate("SegmentationModel",
                                                     "Le modèle de détection %1 ne correspond pas à son manifeste : "
                                                     "fichier abîmé ou d’une autre version.")
                             .arg(QDir::toNativeSeparators(file)));
            return false;
        }
    }
    return true;
}

int inferenceThreads(int hostThreads)
{
    return std::clamp(hostThreads - 1, 1, 8);
}

} // namespace SegmentationModel

namespace {
QByteArray shippedManifest()
{
    static const bool ready = [] { initializeSegmentationResources(); return true; }();
    Q_UNUSED(ready);
    QFile resource(QStringLiteral(":/packaging/segmentation-model.json"));
    return resource.open(QIODevice::ReadOnly) ? resource.readAll() : QByteArray{};
}
} // namespace

SegmentationService::SegmentationService(QObject *parent)
    : SegmentationService(shippedManifest(), QCoreApplication::applicationDirPath(), parent)
{
}

SegmentationService::SegmentationService(const QByteArray &manifest, const QString &appDir, QObject *parent)
    : QObject(parent), m_appDir(appDir)
{
    m_manifest = SegmentationModel::parseManifest(manifest, &m_manifestError);
    update();
}

void SegmentationService::configure(bool enabled, const QString &developmentDir)
{
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        const QString folder = developmentDir.isEmpty() ? qEnvironmentVariable("IPR_SEGMENTATION_MODEL_DIR")
                                                        : developmentDir;
        if (enabled == m_enabled && folder == m_developmentDir) return;
        m_enabled = enabled;
        m_developmentDir = folder;
    }
    update();
}

void SegmentationService::update()
{
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        // A new choice drops the loaded model and its analyses.
        ++m_generation;
        m_segmenter.reset();
        m_cache.clear();
        m_checked = false;
        m_engine.clear();
        m_location.reset();
        if (!m_manifest) {
            m_reason = m_manifestError;
        } else if (!m_enabled) {
            m_reason = QCoreApplication::translate("SegmentationModel", "Détection d’objets non autorisée.");
        } else {
            m_reason.clear();
            m_location = SegmentationModel::locate(*m_manifest, m_developmentDir, m_appDir, &m_reason);
            if (m_location && m_location->development)
                m_reason = QCoreApplication::translate("SegmentationModel",
                                                       "Modèle de développement, non vérifié : %1")
                               .arg(QDir::toNativeSeparators(m_developmentDir));
        }
    }
    notify();
}

void SegmentationService::notify()
{
    if (QThread::currentThread() == thread())
        emit changed();
    else
        QMetaObject::invokeMethod(this, &SegmentationService::changed, Qt::QueuedConnection);
}

bool SegmentationService::enabled() const
{
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_enabled;
}

bool SegmentationService::available() const
{
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_enabled && m_location.has_value();
}

bool SegmentationService::development() const
{
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_location && m_location->development;
}

QString SegmentationService::reason() const
{
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_reason;
}

QString SegmentationService::engine() const
{
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_engine;
}

std::shared_ptr<ipr::neural::ObjectSegmenter> SegmentationService::segmenter(QString *reason)
{
    // One load at a time; the SHA-256 of large files is computed outside m_mutex
    // so that the interface keeps reading the properties meanwhile.
    std::lock_guard<std::mutex> loading(m_loadMutex);
    SegmentationModel::Manifest manifest;
    SegmentationModel::Location location;
    quint64 generation = 0;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (m_segmenter || !m_enabled || !m_location || m_checked) {
            if (!m_segmenter && reason) *reason = m_reason;
            return m_segmenter;
        }
        manifest = *m_manifest;
        location = *m_location;
        generation = m_generation;
    }
    QString why;
    const bool valid = SegmentationModel::verify(manifest, location, &why);
    std::shared_ptr<ipr::neural::ObjectSegmenter> result;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (generation != m_generation) {  // the preferences changed meanwhile
            if (reason) *reason = m_reason;
            return nullptr;
        }
        m_checked = true;
        if (valid) {
            ipr::neural::SegmenterOptions options;
            options.encoderPath = QDir::toNativeSeparators(location.encoder).toStdString();
            options.decoderPath = QDir::toNativeSeparators(location.decoder).toStdString();
            options.cpuThreads = SegmentationModel::inferenceThreads(QThread::idealThreadCount());
            m_segmenter = std::make_shared<ipr::neural::ObjectSegmenter>(std::move(options));
            return m_segmenter;
        }
        m_location.reset();
        m_reason = why;
        if (reason) *reason = why;
    }
    notify();
    return result;
}

void SegmentationService::refreshEngine()
{
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (!m_segmenter) return;
        const auto engine = QString::fromStdString(m_segmenter->engine());
        const QString shown = engine == QStringLiteral("Unavailable") ? QString{} : engine;
        if (shown == m_engine) return;
        m_engine = shown;
    }
    notify();
}
