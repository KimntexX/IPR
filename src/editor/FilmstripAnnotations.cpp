#include "FilmstripAnnotations.h"

#include "Sidecar.h"

namespace {
const QString Channel = QStringLiteral("filmstrip-annotations");
}

FilmstripAnnotations::FilmstripAnnotations(ImageListModel &model, Tasks::TaskRunner &tasks, QObject *parent)
    : QObject(parent)
    , m_model(model)
    , m_tasks(tasks)
{
    connect(&m_model, &ImageListModel::annotationsNeeded, this, &FilmstripAnnotations::start);
    connect(&m_watcher, &QFutureWatcherBase::finished, this, &FilmstripAnnotations::finished);
}

FilmstripAnnotations::~FilmstripAnnotations()
{
    // The reading holds copies only, never this reader: stopping it is enough, no wait.
    m_tasks.cancel(Channel);
}

QHash<QString, ImageListModel::Annotation> FilmstripAnnotations::read(const QStringList &files,
                                                                     const std::function<bool()> &cancelled)
{
    QHash<QString, ImageListModel::Annotation> annotations;
    for (const QString &file : files) {
        if (cancelled && cancelled())
            break;
        ImageListModel::Annotation annotation;
        if (const std::optional<EditRecipe::UserImageMetadata> metadata = Sidecar::readMetadata(file)) {
            // A value never given in IPR comes from the file itself, read only when the photo opens.
            annotation.rating = metadata->ratingSet ? metadata->rating : 0;
            annotation.colorLabel = metadata->colorLabelSet ? metadata->colorLabel : QString();
            annotation.flagged = metadata->flagged;
        }
        annotations.insert(file, annotation);
    }
    return annotations;
}

void FilmstripAnnotations::start()
{
    const QStringList files = m_model.unannotatedFiles();
    if (files.isEmpty())
        return;
    m_ticket = m_tasks.submit<Batch>(Channel, Tasks::Priority::Background,
        [folder = m_model.folderPath(), files](Tasks::Context &context) {
            return Batch{folder, read(files, [&context] { return context.cancelled(); })};
        });
    m_watcher.setFuture(m_ticket.future);
}

void FilmstripAnnotations::finished()
{
    if (!m_ticket.isCurrent())
        return;
    try {
        const Batch batch = Tasks::takeResult(m_watcher.future());
        m_model.addAnnotations(batch.folder, batch.annotations);
    } catch (...) {
        // An unreadable sidecar leaves its photo without stars in the strip; it opens as before.
    }
}
