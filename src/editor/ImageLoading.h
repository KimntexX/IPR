#ifndef IPR_EDITOR_IMAGELOADING_H
#define IPR_EDITOR_IMAGELOADING_H

#include "ColorPipeline.h"
#include "DecodedImageCache.h"
#include "ImageCacheController.h"
#include "ImageImporter.h"
#include "RawDecoder.h"

#include <QFuture>
#include <QSize>
#include <QString>

#include <memory>

// The work of opening a photo (palier E7 of plan-imageeditor-orchestrateur): decoding it, going
// through the decoded image cache and developing a neighbour in advance. Stateless functions run
// in the editor's tasks and by the offline tools; the editor keeps the tasks, their watchers,
// the revisions and the prefetch queue.
namespace ImageLoading {

// A photo developed for editing. Moved, not copied: sharedCopy shares its images read only.
struct Result : ImageImport::Result
{
    ColorPipeline::WorkingImage editProxy;
    QString cacheKey;
    bool memoryPressure = false;
    QSize fullSize;          // true source size, also when image is a proxy
    bool proxyOnly = false;  // image is the edit proxy restored from the cache
    bool neuralApplied = false;
    QString neuralReason;
};
Result sharedCopy(const Result &loaded);

// Decodes the file: the image, its edit proxy, and the tone statistics both share so that preview
// and export weigh tones alike. A neural stage reports whether it ran, and why not.
Result fromDisk(const QString &fileName, bool automaticWhiteBalance, const RawDecoder::Options &options = {});

// Whether the profiles a cached development used still have the bytes it recorded.
bool cacheAssetsUnchanged(const DecodedImageCache::Entry &entry);

// What a photo leaves in the cache when the editor moves on: the edit proxy with its own camera
// signal, or the whole image when it is small enough to be its own proxy.
DecodedImageCache::Entry retainedEntry(const ColorPipeline::WorkingImage &image, const ColorPipeline::WorkingImage &proxy,
                                       const ImageMetadata &metadata, std::shared_ptr<RawDecoder::DcpSource> dcpSource,
                                       QSize fullSize, bool imageIsProxy);

// The development of the open photo, as the editor asks for it.
struct Request
{
    QString fileName;
    bool automaticWhiteBalance = false;
    RawDecoder::Options options;                           // with its cancellation
    std::shared_ptr<RawDecoder::DcpSource> profileSource;  // set: only the profile changes, on this signal
    QString cacheKey;
    ImageCacheController::CancelToken cancel;
    QFuture<Result> prefetch;                              // the neighbour being developed
    std::shared_ptr<Result> transfer;                      // what it hands over, when it is this photo
};
// The prefetched development when it is this one, else the cache's, else a new development under
// a memory reservation: the profile alone on the retained signal, or the whole file.
Result load(Request request, ImageCacheController &controller);

// A neighbour developed in the background for the cache, with its saved recipe; nothing when it
// would not fit, when a pinned resource changed, or when cancelled. `transfer` receives a shared
// copy for an opening that catches up with it.
Result prefetch(const QString &fileName, const ImageCacheController::CancelToken &cancel,
                ImageCacheController &controller, const std::shared_ptr<Result> &transfer);

// The same photo developed without the neural stage, for the before/after comparison: the
// cache's development when it holds one (looked at, then kept), else a decoding under a memory
// reservation. Only the edit proxy is kept; `error` says why there is none.
Result withoutNetwork(const QString &fileName, bool automaticWhiteBalance, const RawDecoder::Options &options,
                      const QString &cacheKey, const ImageCacheController::CancelToken &cancel,
                      ImageCacheController &controller);

// What to show of a photo before its development, within `bound`: a RAW's embedded preview, or
// another image decoded at reduced scale and upright. An invalid bound asks for the full size: the
// RAW's largest preview, the whole image of another file. Null when the file gives none.
QImage quickPreview(const QString &fileName, const QSize &bound);

} // namespace ImageLoading

#endif // IPR_EDITOR_IMAGELOADING_H
