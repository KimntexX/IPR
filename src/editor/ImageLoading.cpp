#include "ImageLoading.h"

#include "CameraProfileEngine.h"
#include "NeuralDevelopment.h"
#include "RawSelection.h"
#include "RenderChain.h"
#include "SystemMemory.h"
#include "ToneRecovery.h"

#include <QCoreApplication>
#include <QFileInfo>
#include <QImageReader>
#include <QScopeGuard>

namespace ImageLoading {
namespace {

// Statistics of the neutral rendering (the proxy as loaded), measured once;
// the master shares them, so preview and export apply the same tone weights.
void attachToneStatistics(ColorPipeline::WorkingImage &image, ColorPipeline::WorkingImage &proxy)
{
    if (proxy.isNull()) return;
    const auto statistics = ToneRecovery::measure(proxy.linearRgba);
    proxy.toneStatistics = statistics;
    image.toneStatistics = statistics;
}

} // namespace

Result sharedCopy(const Result &loaded)
{
    Result copy;
    copy.image = ColorPipeline::sharedCopy(loaded.image);
    copy.metadata = loaded.metadata;
    copy.dcpSource = loaded.dcpSource;
    copy.provenance = loaded.provenance;
    copy.capabilities = loaded.capabilities;
    copy.warnings = loaded.warnings;
    copy.error = loaded.error;
    copy.neuralApplied = loaded.neuralApplied;
    copy.neuralReason = loaded.neuralReason;
    copy.editProxy = ColorPipeline::sharedCopy(loaded.editProxy);
    copy.cacheKey = loaded.cacheKey;
    copy.memoryPressure = loaded.memoryPressure;
    copy.fullSize = loaded.fullSize;
    copy.proxyOnly = loaded.proxyOnly;
    return copy;
}

Result fromDisk(const QString &fileName, bool automaticWhiteBalance, const RawDecoder::Options &rawOptions)
{
    auto options = rawOptions;
    options.automaticWhiteBalance = automaticWhiteBalance;
    NeuralDevelopment::bindCancellation(options);
    Result result;
    if (options.cfaStageFactory && automaticWhiteBalance) {
        result.error = QCoreApplication::translate("ImageLoading", "Choisissez la balance des blancs du boîtier pour utiliser le débruitage IA.");
        return result;
    }
    static_cast<ImageImport::Result &>(result) = ImageImport::load(fileName, options);
    if (const auto *factory = options.cfaStageFactory.target<NeuralDevelopment::Factory>()) {
        result.neuralApplied = factory->report && factory->report->called && factory->report->applied;
        result.neuralReason = factory->report ? factory->report->reason : QString();
        if (!result.neuralApplied && result.neuralReason.isEmpty())
            result.neuralReason = QCoreApplication::translate("ImageLoading", "Le débruitage IA n’a pas été appliqué à cette photo. Le journal indique la cause.");
    }
    if (!result.image.isNull()) {
        result.editProxy = RenderChain::editProxy(result.image);
        attachToneStatistics(result.image, result.editProxy);
    }
    return result;
}

bool cacheAssetsUnchanged(const DecodedImageCache::Entry &entry)
{
    return (!entry.image.dcpContext || RawSelection::digest(entry.image.dcpContext->profilePath) == entry.profileDigest) &&
        (entry.metadata.lcpPath.isEmpty() || RawSelection::digest(entry.metadata.lcpPath) == entry.metadata.lcpSha256);
}

// Leaving an image keeps only what editing needs: the 2048 px proxy with its
// own camera signal (about 78 MB for 32 MP instead of about 940 MB). Export
// rebuilds the full master; a DCP change redecodes. Small images keep all.
DecodedImageCache::Entry retainedEntry(const ColorPipeline::WorkingImage &image, const ColorPipeline::WorkingImage &proxy,
                                       const ImageMetadata &metadata, std::shared_ptr<RawDecoder::DcpSource> dcpSource,
                                       QSize fullSize, bool imageIsProxy)
{
    const QString digest = image.dcpContext ? RawSelection::digest(image.dcpContext->profilePath) : QString();
    const bool proxyIsMaster = proxy.linearRgba.block() == image.linearRgba.block();
    if (proxyIsMaster && !imageIsProxy)
        return {ColorPipeline::sharedCopy(image), ColorPipeline::sharedCopy(proxy), metadata, std::move(dcpSource), digest,
                fullSize, false};
    return {ColorPipeline::sharedCopy(proxy), ColorPipeline::sharedCopy(proxy), metadata, nullptr, digest, fullSize, true};
}

Result load(Request request, ImageCacheController &controller)
{
    const auto &cancel = request.cancel;
    if (request.transfer && request.prefetch.isStarted()) {
        request.prefetch.waitForFinished();
        auto ready = sharedCopy(*request.transfer);
        if (!cancel->load() && !ready.image.isNull() && ready.cacheKey == request.cacheKey) return ready;
    }
    const auto peak = SystemMemory::estimateDecodePeak(request.fileName);
    auto admission = controller.acquire(request.cacheKey, peak, false, cancel).takeResult();
    if (admission.cached) {
        auto &cached = *admission.cached;
        const auto *neural = request.options.cfaStageFactory.target<NeuralDevelopment::Factory>();
        if (cacheAssetsUnchanged(cached) && (!neural || neural->service)) {
            Result result;
            result.image = std::move(cached.image); result.editProxy = std::move(cached.editProxy);
            result.metadata = std::move(cached.metadata); result.dcpSource = std::move(cached.dcpSource);
            result.fullSize = cached.fullSize; result.proxyOnly = cached.proxyOnly;
            result.neuralApplied = bool(request.options.cfaStageFactory);
            ImageImport::complete(result);
            return result;
        }
        admission.cached.reset();
        admission = controller.acquire({}, peak, false, cancel).takeResult();
    }
    if (!admission.reservation || cancel->load()) {
        controller.release(admission.reservation);
        Result result;
        result.error = admission.error.isEmpty() ? QCoreApplication::translate("ImageLoading", "Ouverture annulée.") : admission.error;
        return result;
    }
    const auto release = qScopeGuard([&] { controller.release(admission.reservation); });
    Result loaded;
    if (const auto &source = request.profileSource) {
        loaded.dcpSource = source;
        loaded.image = RawDecoder::applyProfile(*source, request.options.dcpProfileOverride, &loaded.metadata, &loaded.error);
        ImageImport::complete(loaded);
        if (!loaded.image.isNull()) {
            loaded.editProxy = RenderChain::editProxy(loaded.image);
            attachToneStatistics(loaded.image, loaded.editProxy);
        }
    } else {
        loaded = fromDisk(request.fileName, request.automaticWhiteBalance, request.options);
    }
    loaded.memoryPressure = admission.underPressure;
    return loaded;
}

Result prefetch(const QString &file, const ImageCacheController::CancelToken &cancel,
                ImageCacheController &controller, const std::shared_ptr<Result> &transfer)
{
    Result result;
    bool automaticWB = false;
    QString key;
    auto options = RawSelection::optionsForFile(file, &automaticWB, &key);
    if (cancel->load() || key.isEmpty()) return result;
    const auto peak = SystemMemory::estimateDecodePeak(file);
    // Do not spend CPU on an image unlikely to fit the retention cap.
    if (peak / 2 > controller.budgetBytes()) return result;
    auto admission = controller.acquire(key, peak, true).takeResult();
    if (admission.cached && !cacheAssetsUnchanged(*admission.cached)) {
        admission.cached.reset();
        admission = controller.acquire({}, peak, true).takeResult();
    }
    if (admission.cached) {
        auto &entry = *admission.cached;
        result.image = std::move(entry.image); result.editProxy = std::move(entry.editProxy);
        result.metadata = std::move(entry.metadata); result.dcpSource = std::move(entry.dcpSource);
        result.fullSize = entry.fullSize; result.proxyOnly = entry.proxyOnly;
        result.cacheKey = key;
        *transfer = sharedCopy(result);
        return result;
    }
    if (!admission.reservation) return result;
    const auto release = qScopeGuard([&] { controller.release(admission.reservation); });
    if (cancel->load()) return result;
    options.cancellationRequested = [cancel] { return cancel->load(); };
    options.retainedDcpSource = std::make_shared<RawDecoder::DcpSource>();
    result = fromDisk(file, automaticWB, options);
    if (cancel->load()) return Result{};
    result.cacheKey = key;
    *transfer = sharedCopy(result);
    return result;
}

Result withoutNetwork(const QString &fileName, bool automaticWhiteBalance, const RawDecoder::Options &options,
                      const QString &cacheKey, const ImageCacheController::CancelToken &cancel,
                      ImageCacheController &controller)
{
    const quint64 peak = SystemMemory::estimateDecodePeak(fileName);
    auto admission = controller.acquire(cacheKey, peak, false, cancel).takeResult();
    Result before;
    before.cacheKey = cacheKey;
    if (admission.cached && cacheAssetsUnchanged(*admission.cached)) {
        const DecodedImageCache::Entry &cached = *admission.cached;
        before.editProxy = ColorPipeline::sharedCopy(cached.editProxy.isNull() ? cached.image : cached.editProxy);
        controller.insert(cacheKey, std::move(*admission.cached));   // only looked at
        return before;
    }
    if (admission.cached) {
        admission.cached.reset();
        admission = controller.acquire({}, peak, false, cancel).takeResult();
    }
    const auto release = qScopeGuard([&] { controller.release(admission.reservation); });
    if (!admission.reservation || cancel->load()) {
        before.error = admission.error;
        return before;
    }
    Result loaded = fromDisk(fileName, automaticWhiteBalance, options);
    before.error = loaded.error;
    // Only the proxy is kept: the full master is released here.
    before.editProxy = loaded.editProxy.isNull() ? std::move(loaded.image) : std::move(loaded.editProxy);
    return before;
}

QImage quickPreview(const QString &fileName, const QSize &bound)
{
    if (RawDecoder::supportedExtensions().contains(QFileInfo(fileName).suffix().toLower()))
        return RawDecoder::decodeEmbeddedThumbnail(fileName, bound);
    QImageReader reader(fileName);
    reader.setAutoTransform(true);
    const QSize size = reader.size();
    if (bound.isValid() && size.isValid() && (size.width() > bound.width() || size.height() > bound.height())) {
        // The stored orientation: a quarter turn swaps the bound it must fit.
        const bool turned = reader.transformation().testFlag(QImageIOHandler::TransformationRotate90);
        reader.setScaledSize(size.scaled(turned ? bound.transposed() : bound, Qt::KeepAspectRatio));
    }
    return reader.read();
}

} // namespace ImageLoading
