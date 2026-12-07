#include "ImageLoading.h"

#include "RawSelection.h"
#include "controlled_memory.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QTemporaryDir>
#include <QFuture>

#include <atomic>
#include <iostream>
#include <memory>

namespace {

bool check(bool condition, const char *message)
{
    if (condition)
        return true;
    std::cerr << "FAILED: " << message << '\n';
    return false;
}

QString writePng(const QString &directory, const QString &name, int shade)
{
    QImage image(64, 40, QImage::Format_RGBA8888);
    image.fill(QColor(shade, 110, 255 - shade, 255));
    const QString path = QDir(directory).filePath(name);
    return image.save(path, "PNG") ? QFileInfo(path).canonicalFilePath() : QString();
}

ImageCacheController::CancelToken token(bool cancelled = false)
{
    return std::make_shared<std::atomic_bool>(cancelled);
}

} // namespace

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    QTemporaryDir directory;
    if (!check(directory.isValid(), "temporary directory")) return 1;
    const QString photo = writePng(directory.path(), QStringLiteral("photo.png"), 60);
    const QString other = writePng(directory.path(), QStringLiteral("other.png"), 190);
    if (!check(!photo.isEmpty() && !other.isEmpty(), "inputs written")) return 1;
    ImageCacheController controller(nullptr, controlledMemory);

    // Decoding: the image with its edit proxy and their shared tone statistics.
    const auto decoded = ImageLoading::fromDisk(photo, false);
    if (!check(!decoded.image.isNull() && !decoded.editProxy.isNull() && decoded.error.isEmpty(),
               "a file decodes with its edit proxy")) return 1;
    {
        RawDecoder::Options neural;
        neural.cfaStageFactory = [](const RawInput::Input &) { return RawDevelopment::CfaStage{}; };
        const auto refused = ImageLoading::fromDisk(photo, true, neural);
        if (!check(refused.image.isNull() && !refused.error.isEmpty(),
                   "a neural stage needs the camera white balance")) return 1;
    }
    {
        // A shared copy shares the pixels read only and keeps every field.
        auto source = ImageLoading::fromDisk(photo, false);
        source.cacheKey = QStringLiteral("key");
        source.fullSize = QSize(64, 40);
        const auto copy = ImageLoading::sharedCopy(source);
        if (!check(copy.image.linearRgba.block() == source.image.linearRgba.block() && copy.cacheKey == source.cacheKey &&
                       copy.fullSize == source.fullSize,
                   "a shared copy shares the pixels")) return 1;
    }

    // Prefetch: the neighbour with its saved recipe, handed over through the transfer.
    QString key;
    {
        auto transfer = std::make_shared<ImageLoading::Result>();
        const auto cancelled = ImageLoading::prefetch(other, token(true), controller, transfer);
        if (!check(cancelled.image.isNull() && transfer->image.isNull(), "a cancelled prefetch develops nothing"))
            return 1;
        const auto prefetched = ImageLoading::prefetch(other, token(), controller, transfer);
        bool automatic = false;
        RawSelection::optionsForFile(other, &automatic, &key);
        if (!check(!prefetched.image.isNull() && prefetched.cacheKey == key && !key.isEmpty() &&
                       transfer->cacheKey == key && transfer->image.linearRgba.block() == prefetched.image.linearRgba.block(),
                   "a prefetch develops the neighbour and hands it over")) return 1;

        // An opening that catches up with the prefetch takes its result.
        ImageLoading::Request request{other, false, {}, nullptr, key, token(),
                                      QtFuture::makeReadyValueFuture(ImageLoading::sharedCopy(prefetched)), transfer};
        const auto taken = ImageLoading::load(request, controller);
        if (!check(taken.image.linearRgba.block() == transfer->image.linearRgba.block(),
                   "an opening takes the prefetched development")) return 1;
        // Another photo's prefetch is not taken.
        request.cacheKey = QStringLiteral("another photo");
        const auto own = ImageLoading::load(request, controller);
        if (!check(!own.image.isNull() && own.image.linearRgba.block() != transfer->image.linearRgba.block(),
                   "a prefetch of another photo is not taken")) return 1;
    }
    {
        // From the cache when the profiles are unchanged, else developed again.
        auto retained = ImageLoading::retainedEntry(decoded.image, decoded.editProxy, decoded.metadata, nullptr,
                                                    QSize(64, 40), false);
        const auto *retainedBlock = retained.image.linearRgba.block();
        controller.insert(QStringLiteral("cached"), std::move(retained));
        const ImageLoading::Request cachedRequest{photo, false, {}, nullptr, QStringLiteral("cached"), token(), {}, nullptr};
        const auto cached = ImageLoading::load(cachedRequest, controller);
        if (!check(!cached.image.isNull() && cached.image.linearRgba.block() == retainedBlock,
                   "an unchanged cached development is reused")) return 1;
        const ImageLoading::Request fresh{photo, false, {}, nullptr, QStringLiteral("absent"), token(), {}, nullptr};
        const auto developed = ImageLoading::load(fresh, controller);
        if (!check(!developed.image.isNull() && developed.error.isEmpty() && !developed.memoryPressure,
                   "an absent development is decoded")) return 1;
        const ImageLoading::Request cancelled{photo, false, {}, nullptr, QStringLiteral("absent"), token(true), {}, nullptr};
        const auto stopped = ImageLoading::load(cancelled, controller);
        if (!check(stopped.image.isNull() && !stopped.error.isEmpty(), "a cancelled opening says why")) return 1;
    }
    {
        // Without the network: the cache's development is looked at and kept, else decoded; the proxy only.
        auto entry = ImageLoading::retainedEntry(decoded.image, decoded.editProxy, decoded.metadata, nullptr,
                                                 QSize(64, 40), false);
        const auto *proxyBlock = entry.editProxy.linearRgba.block();
        controller.insert(QStringLiteral("before"), std::move(entry));
        const auto fromCache = ImageLoading::withoutNetwork(photo, false, {}, QStringLiteral("before"), token(), controller);
        // Insertions are queued: only a second look, behind the first in that queue, says that it was kept.
        const auto again = ImageLoading::withoutNetwork(photo, false, {}, QStringLiteral("before"), token(), controller);
        if (!check(fromCache.editProxy.linearRgba.block() == proxyBlock && fromCache.image.isNull() &&
                       again.editProxy.linearRgba.block() == proxyBlock,
                   "the cached development is looked at and kept")) return 1;
        const auto fromFile = ImageLoading::withoutNetwork(photo, false, {}, QStringLiteral("not cached"), token(), controller);
        if (!check(!fromFile.editProxy.isNull() && fromFile.image.isNull() && fromFile.error.isEmpty() &&
                       fromFile.cacheKey == QStringLiteral("not cached"),
                   "an absent development is decoded, its proxy kept")) return 1;
        const auto stopped = ImageLoading::withoutNetwork(photo, false, {}, QStringLiteral("not cached"), token(true),
                                                          controller);
        if (!check(stopped.editProxy.isNull(), "a cancelled comparison develops nothing")) return 1;
    }
    {
        // A cached entry whose lens profile changed is not reused.
        const QString lens = QDir(directory.path()).filePath(QStringLiteral("lens.lcp"));
        QFile file(lens);
        if (!check(file.open(QIODevice::WriteOnly) && file.write("lens") == 4, "lens profile written")) return 1;
        file.close();
        DecodedImageCache::Entry entry = ImageLoading::retainedEntry(decoded.image, decoded.editProxy, decoded.metadata,
                                                                     nullptr, QSize(64, 40), false);
        entry.metadata.lcpPath = lens;
        entry.metadata.lcpSha256 = RawSelection::digest(lens);
        const bool unchanged = ImageLoading::cacheAssetsUnchanged(entry);
        entry.metadata.lcpSha256 = QStringLiteral("other bytes");
        if (!check(unchanged && !ImageLoading::cacheAssetsUnchanged(entry), "changed profile bytes invalidate an entry"))
            return 1;
    }
    {
        // Retention: a small image is its own proxy and is kept whole; else the proxy alone.
        const auto whole = ImageLoading::retainedEntry(decoded.image, decoded.image, decoded.metadata, nullptr,
                                                       QSize(64, 40), false);
        ColorPipeline::WorkingImage proxy = ColorPipeline::sharedCopy(decoded.editProxy);
        proxy.linearRgba = proxy.linearRgba.clone();
        const auto proxyOnly = ImageLoading::retainedEntry(decoded.image, proxy, decoded.metadata, nullptr,
                                                           QSize(4000, 2500), false);
        if (!check(!whole.proxyOnly && proxyOnly.proxyOnly && proxyOnly.fullSize == QSize(4000, 2500) &&
                       proxyOnly.image.linearRgba.block() == proxy.linearRgba.block(),
                   "a large image leaves its proxy, a small one itself")) return 1;
    }
    std::cout << "image loading tests passed\n";
    return 0;
}
