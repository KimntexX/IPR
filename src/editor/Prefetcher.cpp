#include "Prefetcher.h"

#include "StorageLocation.h"
#include "TaskRunner.h"

#include <atomic>

Prefetcher::Prefetcher(ImageCacheController &cache, Submit submit, std::function<bool()> idle, QObject *parent)
    : QObject(parent)
    , m_cache(cache)
    , m_submit(std::move(submit))
    , m_idle(std::move(idle))
{
    m_timer.setSingleShot(true);
    m_timer.setInterval(250);
    connect(&m_timer, &QTimer::timeout, this, &Prefetcher::start);
    connect(&m_watcher, &QFutureWatcher<Result>::finished, this, &Prefetcher::finished);
}

void Prefetcher::plan(const QStringList &files, const QString &current, int direction)
{
    const int index = int(files.indexOf(current));
    if (index < 0) return;
    m_queue.clear();
    // A neighbour kept online in a synced folder is not downloaded before the user opens it.
    const auto plan = [this](const QString &file) {
        if (!StorageLocation::keptOnline(file)) m_queue.append(file);
    };
    const int ahead = direction < 0 ? -1 : 1;
    for (const int step : {ahead, -ahead})
        if (index + step >= 0 && index + step < files.size()) plan(files[index + step]);
    if (!m_queue.isEmpty()) m_timer.start();
}

void Prefetcher::cancel()
{
    ++m_generation;
    if (m_cancelToken) m_cancelToken->store(true);
    m_timer.stop();
    m_queue.clear();
}

void Prefetcher::suspend()
{
    cancel();
    m_suspended = true;
}

bool Prefetcher::resume()
{
    const bool was = m_suspended;
    m_suspended = false;
    return was;
}

Prefetcher::Handover Prefetcher::handOver(const QString &fileName)
{
    if (m_active && m_file == fileName && m_cancelToken && !m_cancelToken->load()) {
        ++m_generation;   // the result goes to the opening, not to the cache
        m_queue.clear();
        m_timer.stop();
        return {m_watcher.future(), m_transfer};
    }
    cancel();
    return {m_watcher.future(), nullptr};
}

void Prefetcher::start()
{
    if (!m_submit || (m_idle && !m_idle()) || m_active || m_queue.isEmpty() || m_cache.statistics().pressure) return;
    m_file = m_queue.takeFirst();
    m_active = true;
    m_activeGeneration = m_generation;
    m_cancelToken = std::make_shared<std::atomic_bool>(false);
    m_transfer = std::make_shared<Result>();
    m_watcher.setFuture(m_submit(m_file, m_cancelToken, m_transfer));
}

void Prefetcher::finished()
{
    Result loaded;
    try { loaded = Tasks::takeResult(m_watcher.future()); } catch (...) { /* speculative result discarded */ }
    m_active = false;
    m_transfer.reset();
    if (m_activeGeneration == m_generation && m_cancelToken && !m_cancelToken->load() && !loaded.image.isNull()) {
        const QSize fullSize = loaded.proxyOnly ? loaded.fullSize
            : QSize(loaded.image.linearRgba.width(), loaded.image.linearRgba.height());
        m_cache.insert(loaded.cacheKey, ImageLoading::retainedEntry(loaded.image, loaded.editProxy, loaded.metadata,
                                                                    loaded.dcpSource, fullSize, loaded.proxyOnly));
    }
    if (!m_queue.isEmpty() && (!m_idle || m_idle())) m_timer.start();
}
