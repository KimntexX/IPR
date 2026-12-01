#include "ExportService.h"

#include "ImageImporter.h"
#include "Pixels.h"
#include "RecipeCodec.h"
#include "RenderChain.h"
#include "Sidecar.h"
#include "SystemMemory.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QScopeGuard>

#include <cmath>
#include <optional>

namespace ExportService {
namespace {

bool hasEmptyZones(const ipr::Image &rgba)
{
    ipr::Image alpha;
    alpha = ipr::channel(rgba, 3);
    return ipr::extremesOf(alpha).smallest < 1;
}

} // namespace

Result writeImage(const ColorPipeline::WorkingImage &source, const Settings &settings, const QString &target,
                  const QString &format, int quality)
{
    if (!ImageExporter::supports(format))
        return {false, QCoreApplication::translate("ExportService", "Format d'export non pris en charge : %1").arg(format)};
    const ColorPipeline::WorkingImage rendered = RenderChain::cropped(RenderChain::workingImage(source, settings), settings.geometry);
    if (rendered.isNull())
        return {false, QCoreApplication::translate("ExportService", "Échec du rendu avant export.")};
    Result result = ImageExporter::write(rendered, target, format, quality);
    if (result.success && format != QStringLiteral("PNG") && format != QStringLiteral("TIFF") &&
        hasEmptyZones(rendered.linearRgba))
        result.message += QCoreApplication::translate("ExportService", " Ce format n'a pas de transparence : les zones vides sont noires.");
    return result;
}

QImage renderSrgb16(const ColorPipeline::WorkingImage &source, const Settings &settings, QString *error)
{
    const ColorPipeline::WorkingImage rendered = RenderChain::cropped(RenderChain::workingImage(source, settings), settings.geometry);
    if (rendered.isNull()) {
        if (error) *error = QCoreApplication::translate("ExportService", "Échec du rendu avant export.");
        return {};
    }
    return ColorPipeline::toSrgb(rendered, ColorPipeline::OutputFormat::HighBitDepth, error);
}

Result exportImage(const ColorPipeline::WorkingImage &source, const Settings &settings, const QString &target,
                   const QString &format, int quality, ImageCacheController *controller, quint64 peak,
                   const Decoder &rebuild, const QString &rebuildFile)
{
    if (!controller)
        return {false, QCoreApplication::translate("ExportService", "Échec du rendu avant export.")};
    const auto admission = controller->acquire({}, peak, false).takeResult();
    if (!admission.reservation) return {false, admission.error};
    const auto release = qScopeGuard([&] { controller->release(admission.reservation); });
    if (!rebuild)
        return writeImage(source, settings, target, format, quality);
    Decoded master = rebuild(rebuildFile, std::make_shared<std::atomic_bool>(false));
    if (master.image.isNull())
        return {false, QCoreApplication::translate("ExportService", "Échec de la reconstruction pleine résolution : %1").arg(master.error)};
    if (settings.neuralDenoiseApplied && !master.neuralApplied)
        return {false, master.neuralReason};
    // Same tone weights as the preview the user validated.
    master.image.toneStatistics = source.toneStatistics;
    return writeImage(master.image, settings, target, format, quality);
}

BatchResult exportFiles(Tasks::Context &context, const QStringList &files, const QString &folder,
                        const QString &format, int quality, ImageCacheController *controller,
                        const ImageCacheController::CancelToken &cancel, const Decoder &decode)
{
    BatchResult result;
    const int total = int(files.size());
    context.progress(0, total);
    if (!controller || !cancel || !decode) {
        result.failed = files;
        return result;
    }
    const QString suffix = ImageExporter::suffix(format);
    for (int index = 0; index < files.size(); ++index) {
        if (cancel->load()) { result.cancelled = true; break; }
        const QString &fileName = files.at(index);
        const QString name = QFileInfo(fileName).fileName();
        const auto admission = controller->acquire({}, SystemMemory::estimateDecodePeak(fileName), false, cancel).takeResult();
        if (!admission.reservation) {
            if (cancel->load()) { result.cancelled = true; break; }
            result.failed.append(QCoreApplication::translate("ExportService", "%1 (%2)").arg(name, admission.error));
            context.progress(index + 1, total);
            continue;
        }
        const auto release = qScopeGuard([&] { controller->release(admission.reservation); });
        Decoded loaded = decode(fileName, cancel);
        if (cancel->load()) { result.cancelled = true; break; }
        Settings settings;
        if (std::optional<Sidecar::Document> saved = Sidecar::read(fileName)) {
            settings = std::move(saved->settings);
            settings.neuralDenoiseApplied = loaded.neuralApplied;
            settings.denoiseBeforeProfile = saved->raw.developmentMode == EditRecipe::SignedDevelopment;
        } else
            settings.temperature = static_cast<int>(std::lround(
                loaded.image.referenceWhiteBalanceKelvin.value_or(5200.0)));
        const QString base = QFileInfo(fileName).completeBaseName().isEmpty()
            ? QStringLiteral("image") : QFileInfo(fileName).completeBaseName();
        const QString target = ImageExporter::availablePath(
            QDir(folder).filePath(base + QStringLiteral("-IPR.") + suffix));
        const Result written = loaded.image.isNull()
            ? Result{false, loaded.error}
            : writeImage(loaded.image, settings, target, format, quality);
        if (written.success) ++result.written;
        else result.failed.append(QCoreApplication::translate("ExportService", "%1 (%2)").arg(name, written.message));
        context.progress(index + 1, total);
    }
    return result;
}

BatchResult applyToFiles(const QStringList &files, const Settings &settings, bool asShot,
                         const QHash<QString, UserImageMetadata> &annotations)
{
    BatchResult result;
    for (const QString &fileName : files) {
        Sidecar::Document target;
        if (std::optional<Sidecar::Document> saved = Sidecar::read(fileName)) {
            target = std::move(*saved);
            if (target.history.isEmpty())
                target.history.reset(RecipeCodec::encodeRecipe(target.settings, target.raw));
        } else {
            target.metadata = annotations.value(fileName);
            // The development the target gets when opened without a sidecar.
            target.raw.normalizationEnabled = true;
        }
        // Retouches can be copied across cameras; RAW profiles cannot.
        Settings copied = settings;
        copied.geometry = target.settings.geometry;   // the framing belongs to each photo
        copied.localMasks = target.settings.localMasks;   // and so do zones drawn on it
        copied.retouches = target.settings.retouches;
        copied.automaticWhiteBalance = target.settings.automaticWhiteBalance;
        if (target.settings.automaticWhiteBalance) {
            copied.temperature = target.settings.temperature;
            copied.tint = target.settings.tint;
        } else if (asShot) {
            copied.temperature = static_cast<int>(std::lround(
                ImageImport::referenceWhiteBalanceKelvin(fileName).value_or(5200.0)));
            copied.tint = 0;
        }
        target.settings = std::move(copied);
        target.history.record(RecipeCodec::encodeRecipe(target.settings, target.raw));
        if (Sidecar::write(fileName, target))
            ++result.written;
        else
            result.failed.append(QFileInfo(fileName).fileName());
    }
    return result;
}

Summary summary(const BatchResult &result, const QString &done)
{
    if (result.failed.isEmpty())
        return {done, false};
    QStringList shown = result.failed.mid(0, 3);
    if (result.failed.size() > 3) shown.append(QStringLiteral("…"));
    return {done + QLatin1Char(' ') +
                QCoreApplication::translate("ExportService", "Échec pour %n image(s) : %1", nullptr, int(result.failed.size()))
                    .arg(shown.join(QStringLiteral(", "))),
            true};
}

} // namespace ExportService
