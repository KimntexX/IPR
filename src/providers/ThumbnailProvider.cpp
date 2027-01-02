#include "ThumbnailProvider.h"

#include "DisplayColor.h"
#include "RawDecoder.h"
#include "StorageLocation.h"

#include <QCoreApplication>
#include <QFileInfo>
#include <QImageReader>
#include <QMutexLocker>
#include <QQuickTextureFactory>
#include <QRunnable>
#include <QThread>
#include <QUrl>

#include <algorithm>
#include <atomic>

namespace {

constexpr QSize DefaultThumbnailSize(96, 64);
std::atomic_int liveResponseCount{0};

QByteArray displayIdentity(const std::shared_ptr<const DisplayColor::Profile> &display)
{
    return display ? display->identity() : QByteArray();
}

QImage placeholder(const QSize &requestedSize)
{
    const QSize size = requestedSize.isValid() ? requestedSize : DefaultThumbnailSize;
    QImage image(size, QImage::Format_RGBA8888);
    image.fill(QColor(QStringLiteral("#26303c")));
    return image;
}

}

// Qt deletes a response after finished(); the pool never auto-deletes it.
class ThumbnailProvider::Response final : public QQuickImageResponse, public QRunnable
{
public:
    Response(ThumbnailProvider *provider, QString fileName, QSize size)
        : m_provider(provider), m_fileName(std::move(fileName)), m_size(size)
    {
        setAutoDelete(false);
        liveResponseCount.fetch_add(1);
    }
    ~Response() override { liveResponseCount.fetch_sub(1); }

    void run() override
    {
        // A delegate scrolled out of view: skip the decode, still finish.
        try {
            if (!m_canceled.load() && !m_provider->m_stopping.load())
                m_image = m_provider->produce(m_fileName, m_size);
        } catch (...) {
            // No exception may escape a Qt worker. Keep completion as the
            // final action, including when decoding or allocation fails.
            m_error = QCoreApplication::translate("ThumbnailProvider", "Impossible de charger la vignette.");
        }
        emit finished();
    }
    void finishWith(QImage image)
    {
        m_image = std::move(image);
        emit finished();
    }
    void cancel() override { m_canceled.store(true); }
    QString errorString() const override { return m_error; }
    QQuickTextureFactory *textureFactory() const override
    {
        return QQuickTextureFactory::textureFactoryForImage(m_image);
    }

private:
    ThumbnailProvider *m_provider;
    QString m_fileName;
    QSize m_size;
    QImage m_image;
    QString m_error;
    std::atomic_bool m_canceled{false};
};

ThumbnailProvider::ThumbnailProvider(Loader loader, int maxThreads)
    : m_loader(loader ? std::move(loader) : Loader(&ThumbnailProvider::loadThumbnail))
{
    // Thumbnails decode in parallel, but leave most cores and CPU priority to
    // the full-resolution decode of the image the user is opening.
    m_pool.setMaxThreadCount(maxThreads > 0 ? maxThreads
        : std::clamp(QThread::idealThreadCount() / 4, 2, 4));
    m_pool.setThreadPriority(QThread::LowPriority);
    m_pool.setObjectName(QStringLiteral("IPR thumbnails"));
}

ThumbnailProvider::~ThumbnailProvider()
{
    // Do not clear(): responses are owned by QML and must all emit finished().
    // Drain queued responses without decoding; the provider remains alive
    // until the active workers and these cancellation completions return.
    m_stopping.store(true);
    m_pool.waitForDone();
}

int ThumbnailProvider::liveResponses()
{
    return liveResponseCount.load();
}

void ThumbnailProvider::setDisplayProfile(std::shared_ptr<const DisplayColor::Profile> profile)
{
    QMutexLocker locker(&m_mutex);
    if (displayIdentity(profile) != displayIdentity(m_display))
        m_cache.clear();
    m_display = std::move(profile);
}

void ThumbnailProvider::setActiveFiles(const QStringList &fileNames)
{
    QSet<QString> activeFiles;
    for (const QString &fileName : fileNames)
        activeFiles.insert(QFileInfo(fileName).absoluteFilePath());

    QMutexLocker locker(&m_mutex);
    m_activeFiles = std::move(activeFiles);
    for (auto iterator = m_cache.begin(); iterator != m_cache.end();) {
        if (!m_activeFiles.contains(iterator->fileName))
            iterator = m_cache.erase(iterator);
        else
            ++iterator;
    }
}

QQuickImageResponse *ThumbnailProvider::requestImageResponse(const QString &id,
                                                             const QSize &requestedSize)
{
    // The path is percent-encoded: a '?' starts the display revision.
    const QString fileName = QFileInfo(
        QUrl::fromPercentEncoding(id.section(QLatin1Char('?'), 0, 0).toUtf8())).absoluteFilePath();
    const QSize targetSize = requestedSize.isValid() ? requestedSize : DefaultThumbnailSize;
    auto *response = new Response(this, fileName, targetSize);
    {
        QMutexLocker locker(&m_mutex);
        const auto cached = m_cache.constFind(cacheKey(fileName, targetSize));
        if (cached != m_cache.cend() && cached->display == displayIdentity(m_display)) {
            const QImage image = cached->image;
            locker.unlock();
            // Queued: the engine connects to finished() after this returns.
            QMetaObject::invokeMethod(response, [response, image] { response->finishWith(image); },
                                      Qt::QueuedConnection);
            return response;
        }
    }
    m_pool.start(response);
    return response;
}

QImage ThumbnailProvider::produce(const QString &fileName, const QSize &size)
{
    std::shared_ptr<const DisplayColor::Profile> display;
    {
        QMutexLocker locker(&m_mutex);
        display = m_display;
    }
    QImage image = m_loader(fileName, size);
    if (image.isNull())
        image = placeholder(size);
    else
        image = DisplayColor::forDisplay(image, display.get());

    QMutexLocker locker(&m_mutex);
    // A queued request can complete after the ListView moved on. Do not
    // repopulate the cache for an item that has already left its window,
    // nor with a thumbnail converted for a former monitor.
    if (m_activeFiles.contains(fileName) && display == m_display)
        m_cache.insert(cacheKey(fileName, size), {fileName, image, displayIdentity(display)});
    return image;
}

QImage ThumbnailProvider::loadThumbnail(const QString &fileName, const QSize &size)
{
    // A file kept online by a drive's client is not downloaded to draw its thumbnail.
    if (StorageLocation::keptOnline(fileName))
        return {};
    const QString extension = QFileInfo(fileName).suffix().toLower();
    QImage thumbnail;
    if (RawDecoder::supportedExtensions().contains(extension)) {
        thumbnail = RawDecoder::decodeEmbeddedThumbnail(fileName, size);
        // Many DNG carry no preview: the ribbon must still show them.
        if (thumbnail.isNull())
            thumbnail = RawDecoder::developThumbnail(fileName, size);
    } else {
        QImageReader reader(fileName);
        reader.setAutoTransform(true);
        const QSize sourceSize = reader.size();
        if (sourceSize.isValid() && size.isValid())
            reader.setScaledSize(sourceSize.scaled(size, Qt::KeepAspectRatio));
        thumbnail = reader.read();
    }

    return thumbnail;
}

QString ThumbnailProvider::cacheKey(const QString &fileName, const QSize &size)
{
    return fileName + QLatin1Char('|') + QString::number(size.width()) +
           QLatin1Char('x') + QString::number(size.height());
}
