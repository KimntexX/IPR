#ifndef IPR_EDITOR_BEFOREDEVELOPMENT_H
#define IPR_EDITOR_BEFOREDEVELOPMENT_H

#include "ColorPipeline.h"
#include "ImageCacheController.h"
#include "ImageLoading.h"

#include <QFuture>
#include <QFutureWatcher>
#include <QObject>
#include <QString>

#include <functional>

// The "before" of the comparison when the neural denoising is applied: the same development without
// the network (palier E8 of plan-imageeditor-orchestrateur), in a task, never the denoised source. One
// development at a time: a newer wish waits for the running one to end, and a result that is no
// longer wanted is dropped.
class BeforeDevelopment final : public QObject
{
    Q_OBJECT

public:
    using Result = ImageLoading::Result;
    // Starts the development without the network under the cache identity `key`.
    using Submit = std::function<QFuture<Result>(const QString &key, const ImageCacheController::CancelToken &cancel)>;

    explicit BeforeDevelopment(Submit submit, QObject *parent = nullptr);

    // The development under `key` is wanted: kept when it is ready, else started.
    void want(const QString &key);
    // A development already at hand serves as the before view under `key`, without decoding.
    void keep(ColorPipeline::WorkingImage proxy, const QString &key);
    // No longer wanted: the development under way is cancelled and its result dropped.
    void drop();
    // The before view, null while none is ready.
    const ColorPipeline::WorkingImage &proxy() const { return m_proxy; }
    bool developing() const { return m_watcher.isRunning(); }

signals:
    void ready();
    void failed(const QString &error);

private:
    void start();
    void finished();

    Submit m_submit;
    QFutureWatcher<Result> m_watcher;
    ImageCacheController::CancelToken m_cancel;
    QString m_wanted;   // the identity wanted, empty when none
    bool m_pending = false;
    ColorPipeline::WorkingImage m_proxy;
    QString m_key;      // the identity of m_proxy
};

#endif // IPR_EDITOR_BEFOREDEVELOPMENT_H
