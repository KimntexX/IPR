#include "NeuralCfa.h"
#include "UserMessage.h"

#include "NeuralRawDenoiser.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDebug>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>

#include <algorithm>
#include <cmath>

namespace NeuralCfa {
namespace {

// What the user reads when the network does not denoise.
QString userMessage(ipr::neural::DenoiseStatus status)
{
    switch (status) {
    case ipr::neural::DenoiseStatus::Cancelled:
        return QCoreApplication::translate("NeuralCfa", "Débruitage IA annulé.");
    case ipr::neural::DenoiseStatus::InvalidInput:
        return QCoreApplication::translate("NeuralCfa", "Débruitage IA impossible : cette image ou sa loi de bruit n'est pas prise en charge.");
    case ipr::neural::DenoiseStatus::Unavailable:
        return QCoreApplication::translate("NeuralCfa", "Débruitage IA indisponible : le modèle n'a pas pu être chargé.");
    default:
        return QCoreApplication::translate("NeuralCfa", "Le débruitage IA a échoué. Le détail est dans le journal (Aide > Ouvrir le dossier du journal).");
    }
}


bool fail(QString *reason, const QString &message)
{
    if (reason)
        *reason = message;
    return false;
}

std::optional<int> colourOf(const QString &name)
{
    if (name == QLatin1String("R")) return RawInput::Red;
    if (name == QLatin1String("G1")) return RawInput::Green;
    if (name == QLatin1String("G2")) return RawInput::Green2;
    if (name == QLatin1String("B")) return RawInput::Blue;
    return std::nullopt;
}

QString fileSha256(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return {};
    QCryptographicHash hash(QCryptographicHash::Sha256);
    if (!hash.addData(&file))
        return {};
    return QString::fromLatin1(hash.result().toHex());
}

} // namespace

std::optional<ModelManifest> parseManifest(const QByteArray &json, QString *reason)
{
    QJsonParseError error{};
    const QJsonDocument document = QJsonDocument::fromJson(json, &error);
    if (error.error != QJsonParseError::NoError || !document.isObject()) {
        fail(reason, UserMessage::logged(QCoreApplication::translate("NeuralCfa", "Le modèle de débruitage est illisible ou incompatible. Vérifiez son installation."), "neural model manifest is not a JSON object"));
        return std::nullopt;
    }
    const QJsonObject root = document.object();
    ModelManifest manifest;
    manifest.modelId = root.value(QStringLiteral("model_id")).toString();
    manifest.sha256 = root.value(QStringLiteral("sha256")).toString();
    manifest.inputDivisor = root.value(QStringLiteral("input_divisor")).toDouble(0.0);
    static const QRegularExpression hex(QStringLiteral("^[0-9a-f]{64}$"));
    if (manifest.modelId.isEmpty() || !hex.match(manifest.sha256).hasMatch()
        || !std::isfinite(manifest.inputDivisor) || manifest.inputDivisor <= 0.0) {
        fail(reason, UserMessage::logged(QCoreApplication::translate("NeuralCfa", "Le modèle de débruitage est illisible ou incompatible. Vérifiez son installation."), "neural model manifest lacks a model id, SHA-256 or input divisor"));
        return std::nullopt;
    }
    const QJsonArray rows = root.value(QStringLiteral("noise_law_pattern")).toArray();
    if (rows.size() != 2) {
        fail(reason, UserMessage::logged(QCoreApplication::translate("NeuralCfa", "Le modèle de débruitage est illisible ou incompatible. Vérifiez son installation."), "neural model manifest lacks the 2x2 pattern of its noise laws"));
        return std::nullopt;
    }
    for (int y = 0; y < 2; ++y) {
        const QJsonArray row = rows.at(y).toArray();
        for (int x = 0; x < 2; ++x) {
            const auto colour = row.size() == 2 ? colourOf(row.at(x).toString()) : std::nullopt;
            if (!colour) {
                fail(reason, UserMessage::logged(QCoreApplication::translate("NeuralCfa", "Le modèle de débruitage est illisible ou incompatible. Vérifiez son installation."), "neural model manifest has an unknown CFA colour"));
                return std::nullopt;
            }
            manifest.measuredPattern[size_t(y)][size_t(x)] = *colour;
        }
    }
    if (!CfaNoiseStage::planeOfSite(manifest.measuredPattern)) {
        fail(reason, UserMessage::logged(QCoreApplication::translate("NeuralCfa", "Le modèle de débruitage est illisible ou incompatible. Vérifiez son installation."), "neural model manifest pattern is not a Bayer cell"));
        return std::nullopt;
    }
    return manifest;
}

std::unique_ptr<Service> Service::create(const QString &modelPath, const ModelManifest &manifest,
                                         NoiseLaw::Catalog catalog, QString *reason)
{
    // A build without the AI ships no model: say so, rather than call an absent file unreadable.
    if (!QFileInfo(modelPath).isFile()) {
        fail(reason, QCoreApplication::translate("NeuralCfa",
            "Cette version d’IPR ne contient pas le modèle de débruitage IA (fichier attendu : %1).")
                         .arg(QDir::toNativeSeparators(modelPath)));
        return nullptr;
    }
    const QString digest = fileSha256(modelPath);
    if (digest.isEmpty()) {
        fail(reason, QCoreApplication::translate("NeuralCfa", "Modèle de débruitage IA illisible : %1").arg(QDir::toNativeSeparators(modelPath)));
        return nullptr;
    }
    if (digest != manifest.sha256) {
        fail(reason, QCoreApplication::translate("NeuralCfa",
            "Le modèle de débruitage IA %1 ne correspond pas à son manifeste : fichier abîmé ou d’une autre version.")
                         .arg(modelPath));
        return nullptr;
    }
    ipr::neural::SessionOptions options;
    // UTF-8, as NeuralRawDenoiser reads it (std::filesystem::u8path): the local 8-bit code
    // page cannot hold every folder name and gave "No mapping for the Unicode character"
    // on an accented installation folder (beta-1, 15 November 2026).
    options.modelPath = modelPath.toStdString();
    auto denoiser = std::make_shared<ipr::neural::NeuralRawDenoiser>(options);
    return std::unique_ptr<Service>(new Service(std::move(denoiser), manifest, std::move(catalog)));
}

Service::Service(std::shared_ptr<ipr::neural::NeuralRawDenoiser> denoiser, ModelManifest manifest, NoiseLaw::Catalog catalog)
    : m_denoiser(std::move(denoiser)), m_manifest(std::move(manifest)), m_catalog(std::move(catalog))
{
}

Service::~Service() = default;

bool Service::available(const QString &make, const QString &model, double iso, QString *reason,
                        const QString &mode) const
{
    QString why;
    if (NoiseLaw::resolve(m_catalog, make, model, int(std::lround(iso)), &why, mode) || m_estimateUnqualified)
        return true;
    // A camera of the catalogue answers for some ISO: the photo's ISO is outside its laws.
    const bool knownCamera = NoiseLaw::resolve(m_catalog, make, model, 6400, nullptr, mode).has_value()
        || NoiseLaw::resolve(m_catalog, make, model, 3200, nullptr, mode).has_value();
    fail(reason, knownCamera ? QCoreApplication::translate("NeuralCfa", "Le débruitage IA est indisponible à ISO %1 sur ce boîtier.").arg(int(std::lround(iso)))
                             : QCoreApplication::translate("NeuralCfa", "Ce boîtier est incompatible avec le débruitage IA. Les réglages classiques restent accessibles."));
    return false;
}

bool Service::estimated(const QString &make, const QString &model, double iso, const QString &mode) const
{
    return m_estimateUnqualified && !NoiseLaw::resolve(m_catalog, make, model, int(std::lround(iso)), nullptr, mode);
}

RawDevelopment::CfaStage Service::stageFor(const RawInput::Input &input, float strength,
                                           std::function<bool()> cancelled, QString *reason,
                                           std::function<void(bool applied, const QString &why)> report) const
{
    if (!std::isfinite(strength) || strength <= 0.f || strength > 1.f) {
        fail(reason, UserMessage::logged(QCoreApplication::translate("NeuralCfa", "Le modèle de débruitage est illisible ou incompatible. Vérifiez son installation."), "neural strength outside (0, 1]"));
        return {};
    }
    CfaNoiseStage::Settings settings;
    settings.catalog = &m_catalog;
    settings.measuredPattern = m_manifest.measuredPattern;
    settings.networkDivisor = m_manifest.inputDivisor;
    settings.estimateUnqualified = m_estimateUnqualified;
    settings.report = std::move(report);
    const std::shared_ptr<ipr::neural::NeuralRawDenoiser> denoiser = m_denoiser;
    settings.denoiser = [denoiser, strength, cancelled](const CfaNoiseStage::Planes &planes,
                                                        const CfaNoiseStage::NormalizedLaw &law, QString *error) {
        ipr::neural::BayerPlanes input;
        input.width = planes.width;
        input.height = planes.height;
        input.values = planes.values;
        ipr::neural::NoiseLaw networkLaw;
        networkLaw.a = law.a;
        networkLaw.b = law.b;
        ipr::neural::DenoiseOptions options;
        options.strength = strength;
        options.cancelled = cancelled;
        ipr::neural::DenoiseResult result = denoiser->denoise(input, networkLaw, options);
        if (!result) {
            // The user reads a sentence in their language; the technical detail goes to the log.
            qWarning().noquote() << "IPR neural denoising |" << QString::fromStdString(result.error);
            if (error)
                *error = userMessage(result.status);
            return std::optional<CfaNoiseStage::Planes>();
        }
        CfaNoiseStage::Planes output;
        output.width = result.image.width;
        output.height = result.image.height;
        output.values = std::move(result.image.values);
        return std::optional<CfaNoiseStage::Planes>(std::move(output));
    };
    return CfaNoiseStage::makeStage(input, settings, reason);
}

QString Service::engine() const
{
    return QString::fromStdString(m_denoiser->engine());
}

} // namespace NeuralCfa
