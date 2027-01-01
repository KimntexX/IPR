#include "FilmstripAnnotations.h"
#include "ImageFilterModel.h"
#include "ImageListModel.h"
#include "Sidecar.h"
#include "TaskRunner.h"

#include <QCoreApplication>
#include <QDeadlineTimer>
#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QThread>
#include <QUrl>

#include <iostream>

namespace {
bool check(bool condition, const char *message)
{
    if (!condition)
        std::cerr << "FAILED: " << message << '\n';
    return condition;
}

bool writeBytes(const QString &path, const QByteArray &bytes)
{
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size();
}

// A photo of the folder, with its stars, label and flag saved in its sidecar when given.
bool addPhoto(const QDir &folder, const QString &name, int rating = -1, const QString &label = {}, bool flagged = false)
{
    const QString file = folder.filePath(name);
    if (!writeBytes(file, name.toUtf8()))
        return false;
    if (rating < 0)
        return true;
    Sidecar::Document document;
    document.metadata.rating = rating;
    document.metadata.ratingSet = true;
    document.metadata.colorLabel = label;
    document.metadata.colorLabelSet = !label.isEmpty();
    document.metadata.flagged = flagged;
    return Sidecar::write(file, document);
}

QStringList shown(const ImageFilterModel &filter)
{
    QStringList names;
    for (int row = 0; row < filter.rowCount(); ++row)
        names.append(filter.index(row, 0).data(ImageListModel::FileNameRole).toString());
    return names;
}

// Runs the event loop until `done` holds, five seconds at most.
template <typename Condition>
bool waitFor(Condition done)
{
    QDeadlineTimer deadline(5000);
    while (!done() && !deadline.hasExpired()) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
        QThread::msleep(5);
    }
    return done();
}
}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    QTemporaryDir directory;
    const QDir folder(directory.path());
    if (!check(directory.isValid() &&
               addPhoto(folder, "a.jpg", 5, "red", true) && addPhoto(folder, "b.jpg", 3, "green") &&
               addPhoto(folder, "c.jpg", 4, "red") && addPhoto(folder, "d.jpg") && addPhoto(folder, "e.jpg", 0, {}, true),
               "photos and sidecars written")) return 1;

    // The criteria alone, on annotations the editor gives.
    {
        ImageListModel model;
        ImageFilterModel filter;
        filter.setSourceModel(&model);
        int needed = 0;
        QObject::connect(&model, &ImageListModel::annotationsNeeded, [&needed] { ++needed; });
        model.setFolder(QUrl::fromLocalFile(folder.path()));
        if (!check(needed == 1 && model.unannotatedFiles().size() == 5 && filter.count() == 5 &&
                   filter.totalCount() == 5 && !filter.active(),
                   "a folder opens unfiltered and asks for its annotations")) return 1;
        model.setAnnotation(folder.filePath("a.jpg"), {5, "red", true});
        model.setAnnotation(folder.filePath("b.jpg"), {3, "green", false});
        model.setAnnotation(folder.filePath("c.jpg"), {4, "red", false});
        if (!check(model.unannotatedFiles() == QStringList({folder.filePath("d.jpg"), folder.filePath("e.jpg")}),
                   "only the photos still unknown are left to read")) return 1;

        int counted = 0;
        QObject::connect(&filter, &ImageFilterModel::countChanged, [&counted] { ++counted; });
        filter.setMinimumRating(4);
        if (!check(filter.active() && shown(filter) == QStringList({"a.jpg", "c.jpg"}) && filter.count() == 2 &&
                   filter.totalCount() == 5 && counted > 0,
                   "at least four stars")) return 1;
        filter.setColorLabels({"green", "red", "red", "orange"});
        if (!check(filter.colorLabels() == QStringList({"red", "green"}) && shown(filter) == QStringList({"a.jpg", "c.jpg"}),
                   "the labels are ordered, repeats and unknown keys dropped, and all criteria hold together")) return 1;
        filter.setMinimumRating(0);
        if (!check(shown(filter) == QStringList({"a.jpg", "b.jpg", "c.jpg"}), "one of the chosen labels")) return 1;
        filter.toggleColorLabel("green");
        filter.setFlaggedOnly(true);
        if (!check(filter.colorLabels() == QStringList({"red"}) && shown(filter) == QStringList({"a.jpg"}),
                   "a label toggled off, and the flag")) return 1;
        if (!check(filter.localFiles(-3, 9) == QStringList({folder.filePath("a.jpg")}) && filter.localFiles(1, 0).isEmpty(),
                   "the files of the shown rows, bounded")) return 1;

        // The open photo stays while it is open, even when it no longer matches.
        filter.setPinnedFile(folder.filePath("b.jpg"));
        if (!check(shown(filter) == QStringList({"a.jpg", "b.jpg"}), "the open photo is shown whatever the filter")) return 1;
        model.setAnnotation(folder.filePath("a.jpg"), {5, "red", false});
        if (!check(shown(filter) == QStringList({"b.jpg"}), "a photo whose flag is taken leaves the strip at once")) return 1;
        filter.setPinnedFile(QString());
        if (!check(filter.count() == 0 && filter.totalCount() == 5, "unpinned, the photo leaves the strip")) return 1;
        filter.clear();
        if (!check(!filter.active() && filter.count() == 5 && filter.minimumRating() == 0 &&
                   filter.colorLabels().isEmpty() && !filter.flaggedOnly(),
                   "clearing shows every photo again")) return 1;
        filter.setMinimumRating(9);
        if (!check(filter.minimumRating() == 5, "the stars are bounded")) return 1;

        // A reading of the sidecars never overrides what the editor gave, nor reaches another folder.
        model.addAnnotations(folder.path(), {{folder.filePath("a.jpg"), {1, {}, false}},
                                             {folder.filePath("d.jpg"), {5, {}, false}}});
        model.addAnnotations(QStringLiteral("elsewhere"), {{folder.filePath("e.jpg"), {5, {}, false}}});
        if (!check(shown(filter) == QStringList({"a.jpg", "d.jpg"}) &&
                   model.unannotatedFiles() == QStringList({folder.filePath("e.jpg")}),
                   "a reading adds only what is still unknown, for its folder")) return 1;
    }

    // The sidecars read in the background, again for the images added later.
    {
        Tasks::TaskRunner tasks(2, 5000);
        ImageListModel model;
        ImageFilterModel filter;
        filter.setSourceModel(&model);
        FilmstripAnnotations annotations(model, tasks);
        filter.setFlaggedOnly(true);
        model.setFolder(QUrl::fromLocalFile(folder.path()));
        if (!check(waitFor([&] { return model.unannotatedFiles().isEmpty(); }) &&
                   shown(filter) == QStringList({"a.jpg", "e.jpg"}),
                   "the flags are read from the sidecars")) return 1;
        filter.setFlaggedOnly(false);
        filter.setMinimumRating(3);
        filter.setColorLabels({"red"});
        if (!check(shown(filter) == QStringList({"a.jpg", "c.jpg"}), "the stars and labels too")) return 1;
        // Copied in with its sidecar: the sidecar lands first, as a copy of both may list the photo at once.
        QTemporaryDir staging;
        const QDir elsewhere(staging.path());
        if (!check(staging.isValid() && addPhoto(elsewhere, "f.jpg", 5, "Rouge") &&
                   QFile::rename(elsewhere.filePath("f.jpg.ipr"), folder.filePath("f.jpg.ipr")) &&
                   QFile::rename(elsewhere.filePath("f.jpg"), folder.filePath("f.jpg")) &&
                   waitFor([&] { return shown(filter) == QStringList({"a.jpg", "c.jpg", "f.jpg"}); }),
                   "an image added outside IPR is read, its former label name as its key")) return 1;
    }

    // Stopped early, the reading returns what it read.
    {
        int calls = 0;
        const auto read = FilmstripAnnotations::read({folder.filePath("a.jpg"), folder.filePath("b.jpg")},
                                                     [&calls] { return ++calls > 1; });
        const auto all = FilmstripAnnotations::read({folder.filePath("d.jpg"), folder.filePath("missing.jpg")}, {});
        if (!check(read.size() == 1 && read.value(folder.filePath("a.jpg")).rating == 5 &&
                   all.size() == 2 && all.value(folder.filePath("d.jpg")) == ImageListModel::Annotation{},
                   "a cancelled reading stops; a photo without a sidecar has no stars")) return 1;
    }

    std::cout << "image filter: ok\n";
    return 0;
}
