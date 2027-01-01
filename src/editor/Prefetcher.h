#ifndef IPR_EDITOR_PREFETCHER_H
#define IPR_EDITOR_PREFETCHER_H

#include "ImageCacheController.h"
#include "ImageLoading.h"

#include <QFuture>
#include <QFutureWatcher>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QTimer>

#include <functional>
#include <memory>

// The neighbours of the open photo, developed one at a time in the background for the decoded
// image cache (palier E7 of plan-imageeditor-orchestrateur). A new plan, a cancellation or memory
// pressure drops what was planned; a result that arrives after a cancellation is discarded. An
// opening of the photo being prefetched takes its development over instead of decoding it twice.
class Prefetcher final : public QObject
{
    Q_OBJECT

public:
    using Result = ImageLoading::Result;
    // Starts the development of a file in a task; the transfer receives what an opening may take.
    using Submit = std::function<QFuture<Result>(const QString &file, const ImageCacheController::CancelToken &cancel,
                                                 const std::shared_ptr<Result> &transfer)>;

    // `idle` tells when the editor has nothing more urgent to do.
    Prefetcher(ImageCacheController &cache, Submit submit, std::function<bool()> idle, QObject *parent = nullptr);

    // Plans the photos around `current` in `files`, after a short rest, except a photo kept online
    // by a synced folder: first the one in the direction of travel (after it when `direction` is
    // positive), then the other.
    void plan(const QStringList &files, const QString &current, int direction = 1);
    // Drops the plan and stops the development under way; its result will not be kept.
    void cancel();
    // Memory pressure: cancels and waits for resume(), which says whether it was suspended.
    void suspend();
    bool resume();
    bool suspended() const { return m_suspended; }

    // What an opening of `fileName` takes over: the development under way and its transfer when it
    // is that photo (the plan is dropped, the result kept for it), else nothing (all is cancelled).
    struct Handover
    {
        QFuture<Result> future;
        std::shared_ptr<Result> transfer;
    };
    Handover handOver(const QString &fileName);
    // The development under way, finished or not; empty when none started.
    QFuture<Result> future() const { return m_watcher.future(); }
    // Whether a development runs, of which photo, and whether more are planned.
    bool developing() const { return m_active; }
    QString developedFile() const { return m_file; }
    bool planned() const { return m_timer.isActive() || !m_queue.isEmpty(); }

    // Starts the next planned development when the editor is idle and the cache has room.
    void start();

private:
    void finished();

    ImageCacheController &m_cache;
    Submit m_submit;
    std::function<bool()> m_idle;
    QTimer m_timer;
    QFutureWatcher<Result> m_watcher;
    QStringList m_queue;
    QString m_file;                            // the photo being developed
    bool m_active = false;
    std::shared_ptr<Result> m_transfer;
    bool m_suspended = false;
    quint64 m_generation = 0, m_activeGeneration = 0;
    ImageCacheController::CancelToken m_cancelToken;
};

#endif // IPR_EDITOR_PREFETCHER_H
