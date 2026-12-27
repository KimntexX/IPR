#include "BeforeDevelopment.h"

#include "TaskRunner.h"

#include <atomic>
#include <memory>
#include <utility>

BeforeDevelopment::BeforeDevelopment(Submit submit, QObject *parent)
    : QObject(parent), m_submit(std::move(submit))
{
    connect(&m_watcher, &QFutureWatcher<Result>::finished, this, &BeforeDevelopment::finished);
}

void BeforeDevelopment::want(const QString &key)
{
    if (!m_proxy.isNull() && m_key == key)
        return;
    m_proxy = {};
    m_key.clear();
    m_wanted = key;
    if (m_watcher.isRunning()) {   // never replace a running watcher's future
        if (m_cancel)
            m_cancel->store(true);
        m_pending = true;
        return;
    }
    start();
}

void BeforeDevelopment::keep(ColorPipeline::WorkingImage proxy, const QString &key)
{
    m_proxy = std::move(proxy);
    m_key = key;
}

void BeforeDevelopment::drop()
{
    if (m_cancel)
        m_cancel->store(true);
    m_pending = false;
    m_wanted.clear();
    m_proxy = {};
    m_key.clear();
}

void BeforeDevelopment::start()
{
    m_pending = false;
    if (!m_submit || m_wanted.isEmpty())
        return;
    m_cancel = std::make_shared<std::atomic_bool>(false);
    m_watcher.setFuture(m_submit(m_wanted, m_cancel));
}

void BeforeDevelopment::finished()
{
    Result result;
    try { result = Tasks::takeResult(m_watcher.future()); } catch (...) { /* the comparison only */ }
    if (m_pending) {
        start();
        return;
    }
    const bool cancelled = m_cancel && m_cancel->load();
    if (cancelled || m_wanted.isEmpty() || result.cacheKey != m_wanted)
        return;
    if (result.editProxy.isNull()) {
        emit failed(result.error);
        return;
    }
    m_proxy = std::move(result.editProxy);
    m_key = result.cacheKey;
    emit ready();
}
