#ifndef IPR_EDITOR_PREVIEWAHEAD_H
#define IPR_EDITOR_PREVIEWAHEAD_H

#include <QFuture>
#include <QFutureWatcher>
#include <QHash>
#include <QImage>
#include <QObject>
#include <QSet>
#include <QString>
#include <QStringList>

#include <functional>

// Culling (#91): the previews of the photos ahead in the direction of travel, decoded one at a time
// in the background, so that moving on shows the next photo without waiting for its file. A new
// plan keeps the previews it still needs and drops the others; a preview that arrives for a photo
// no longer planned is dropped too.
class PreviewAhead final : public QObject
{
public:
    // Starts decoding the preview of a file in a task.
    using Submit = std::function<QFuture<QImage>(const QString &file)>;

    explicit PreviewAhead(Submit submit, int depth = 8, QObject *parent = nullptr);
    ~PreviewAhead() override;

    // Plans the `depth` photos after `current` in `files` when `direction` is positive, before it
    // otherwise. The preview of `current` is kept when already decoded.
    void plan(const QStringList &files, const QString &current, int direction);
    // The decoded preview of `file`; null when it is not ready.
    QImage preview(const QString &file) const { return m_previews.value(file); }
    // Drops the plan and the previews; a decoding under way is ignored when it ends.
    void clear();
    qsizetype decodedCount() const { return m_previews.size(); }
    bool decoding() const { return !m_file.isEmpty(); }

private:
    void startNext();
    void finished();

    Submit m_submit;
    int m_depth;
    QFutureWatcher<QImage> m_watcher;
    QStringList m_queue;       // planned, not decoded yet, the nearest first
    QSet<QString> m_wanted;    // the photos whose previews the plan keeps
    QString m_file;            // the photo being decoded
    QHash<QString, QImage> m_previews;
};

#endif // IPR_EDITOR_PREVIEWAHEAD_H
