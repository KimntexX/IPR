#ifndef IPR_PROVIDERS_THUMBNAILPROVIDER_H
#define IPR_PROVIDERS_THUMBNAILPROVIDER_H

#include <QHash>
#include <QImage>
#include <QMutex>
#include <QQuickAsyncImageProvider>
#include <QSet>
#include <QStringList>
#include <QThreadPool>

#include <functional>
#include <atomic>
#include <memory>

namespace DisplayColor { class Profile; }

// The thumbnail cache is intentionally a viewport cache, rather than a
// global LRU: setActiveFiles() evicts each image that leaves the visible
// range plus its small prefetch margin.
//
// Asynchronous provider with its own low-priority pool: synchronous providers
// share QML's single image reader thread, so a queue of RAW thumbnails would
// delay the preview of the image being opened.
class ThumbnailProvider final : public QQuickAsyncImageProvider
{
public:
    using Loader = std::function<QImage(const QString &fileName, const QSize &size)>;

    explicit ThumbnailProvider(Loader loader = {}, int maxThreads = 0);
    ~ThumbnailProvider() override;

    void setActiveFiles(const QStringList &fileNames);
    // The monitor the thumbnails are converted for (null: as decoded). The thumbnails kept for
    // another one are dropped; the address's query (?display=N) makes QML ask again.
    void setDisplayProfile(std::shared_ptr<const DisplayColor::Profile> profile);
    QQuickImageResponse *requestImageResponse(const QString &id,
                                              const QSize &requestedSize) override;
    int maxThreadCount() const { return m_pool.maxThreadCount(); }
    // Responses QML has not destroyed yet, all providers together. QML deletes a
    // response after it finishes, on its image reader thread: an engine destroyed
    // before then leaves it undeleted, so a test waits for none before ending.
    static int liveResponses();

private:
    class Response;
    struct CachedThumbnail
    {
        QString fileName;
        QImage image;
        QByteArray display;   // the identity of the profile it was converted for
    };

    QImage produce(const QString &fileName, const QSize &size);
    static QImage loadThumbnail(const QString &fileName, const QSize &size);
    static QString cacheKey(const QString &fileName, const QSize &size);

    Loader m_loader;
    mutable QMutex m_mutex;
    QSet<QString> m_activeFiles;
    QHash<QString, CachedThumbnail> m_cache;
    std::shared_ptr<const DisplayColor::Profile> m_display;
    std::atomic_bool m_stopping{false};
    QThreadPool m_pool;
};

#endif // IPR_PROVIDERS_THUMBNAILPROVIDER_H
