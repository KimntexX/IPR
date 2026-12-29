#include "PreviewAhead.h"

#include "TaskRunner.h"

#include <utility>

PreviewAhead::PreviewAhead(Submit submit, int depth, QObject *parent)
    : QObject(parent), m_submit(std::move(submit)), m_depth(qMax(1, depth))
{
    connect(&m_watcher, &QFutureWatcher<QImage>::finished, this, &PreviewAhead::finished);
}

PreviewAhead::~PreviewAhead()
{
    // The task owns its inputs; its result is simply not collected.
    m_watcher.disconnect(this);
}

void PreviewAhead::plan(const QStringList &files, const QString &current, int direction)
{
    m_wanted = {current};
    m_queue.clear();
    const qsizetype at = files.indexOf(current);
    if (at >= 0) {
        const int step = direction < 0 ? -1 : 1;
        for (qsizetype index = at + step, taken = 0; index >= 0 && index < files.size() && taken < m_depth;
             index += step, ++taken) {
            const QString &file = files.at(index);
            m_wanted.insert(file);
            if (!m_previews.contains(file) && file != m_file)
                m_queue.append(file);
        }
    }
    for (auto it = m_previews.begin(); it != m_previews.end();)
        it = m_wanted.contains(it.key()) ? std::next(it) : m_previews.erase(it);
    startNext();
}

void PreviewAhead::clear()
{
    m_wanted.clear();
    m_queue.clear();
    m_previews.clear();
}

void PreviewAhead::startNext()
{
    if (!m_file.isEmpty() || m_queue.isEmpty() || !m_submit)
        return;
    m_file = m_queue.takeFirst();
    m_watcher.setFuture(m_submit(m_file));
}

void PreviewAhead::finished()
{
    QImage preview;
    try { preview = Tasks::takeResult(m_watcher.future()); } catch (...) { /* a preview is optional */ }
    const QString file = std::exchange(m_file, QString());
    if (!preview.isNull() && m_wanted.contains(file))
        m_previews.insert(file, std::move(preview));
    startNext();
}
