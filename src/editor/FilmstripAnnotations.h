#ifndef IPR_EDITOR_FILMSTRIPANNOTATIONS_H
#define IPR_EDITOR_FILMSTRIPANNOTATIONS_H

#include "ImageListModel.h"
#include "TaskRunner.h"

#include <QFutureWatcher>
#include <QHash>
#include <QObject>
#include <QString>
#include <QStringList>

#include <functional>

// Reads in the background the stars, colour label and flag of the images of the film strip, from
// their sidecars, whenever the list asks for them (a folder opened, images added). A newer request
// supersedes the one running; what a superseded or cancelled reading found is dropped.
class FilmstripAnnotations final : public QObject
{
public:
    struct Batch
    {
        QString folder;
        QHash<QString, ImageListModel::Annotation> annotations;
    };

    FilmstripAnnotations(ImageListModel &model, Tasks::TaskRunner &tasks, QObject *parent = nullptr);
    ~FilmstripAnnotations() override;

    // The annotations the sidecars of `files` hold, a photo without one has none; stops early,
    // with what it read, once `cancelled` returns true.
    static QHash<QString, ImageListModel::Annotation> read(const QStringList &files,
                                                           const std::function<bool()> &cancelled);

private:
    void start();
    void finished();

    ImageListModel &m_model;
    Tasks::TaskRunner &m_tasks;
    QFutureWatcher<Batch> m_watcher;
    Tasks::Ticket<Batch> m_ticket;
};

#endif // IPR_EDITOR_FILMSTRIPANNOTATIONS_H
