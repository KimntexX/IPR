// The carousel session as the window drives it (issue #95): a draft from photos, previews
// rendered in the background, undo and redo, the project file, and the export of the pages.
#include "CarouselSession.h"

#include "ImageCacheController.h"
#include "ImageImporter.h"
#include "controlled_memory.h"
#include "patience.h"

#include <QCoreApplication>
#include <QDir>
#include <QEventLoop>
#include <QFileInfo>
#include <QImage>
#include <QImageReader>
#include <QPainter>
#include <QTemporaryDir>
#include <QTimer>
#include <QUrl>

#include <cmath>
#include <functional>
#include <iostream>
#include <memory>

namespace {

int failures = 0;

bool check(bool condition, const char *what)
{
    if (!condition) {
        std::cerr << "FAILED: " << what << '\n';
        ++failures;
    }
    return condition;
}

bool waitFor(const std::function<bool()> &done, int milliseconds = 60000 * Patience)
{
    QEventLoop loop;
    QTimer poll;
    QObject::connect(&poll, &QTimer::timeout, &loop, [&] { if (done()) loop.quit(); });
    QTimer::singleShot(milliseconds, &loop, &QEventLoop::quit);
    poll.start(10);
    if (!done())
        loop.exec();
    return done();
}

QString writePhoto(const QDir &folder, const QString &name, QSize size, QColor colour)
{
    QImage image(size, QImage::Format_RGB32);
    image.fill(colour);
    const QString path = folder.filePath(name);
    return image.save(path, "PNG") ? QFileInfo(path).canonicalFilePath() : QString();
}

CarouselSession::DecoderSource decoders(std::shared_ptr<int> calls)
{
    return [calls] {
        return [calls](const QString &file, const ImageCacheController::CancelToken &) {
            ++*calls;
            ExportService::Decoded decoded;
            auto loaded = ImageImport::load(file);
            decoded.image = std::move(loaded.image);
            decoded.error = loaded.error;
            return decoded;
        };
    };
}

QVariantMap frame(const CarouselSession &session, int index)
{
    return session.frames().value(index).toMap();
}

bool previewsReady(const CarouselSession &session)
{
    for (const QVariant &item : session.frames())
        if (!item.toMap().value(QStringLiteral("ready")).toBool())
            return false;
    return true;
}

} // namespace

int main(int argc, char **argv)
{
    QCoreApplication application(argc, argv);
    QTemporaryDir temporary;
    if (!check(temporary.isValid(), "a temporary folder"))
        return 1;
    const QDir folder(temporary.path());
    const QString portrait = writePhoto(folder, QStringLiteral("portrait.png"), QSize(160, 200), Qt::red);
    const QString panorama = writePhoto(folder, QStringLiteral("panorama.png"), QSize(640, 200), Qt::blue);
    auto memory = std::make_shared<ImageCacheController>(nullptr, controlledMemory);
    auto calls = std::make_shared<int>(0);
    CarouselSession session(decoders(calls), memory);

    // The draft: one page for the portrait, three 4:5 pages for the 3.2:1 panorama.
    session.newCarousel({QUrl::fromLocalFile(portrait).toString(), QUrl::fromLocalFile(panorama).toString()});
    check(session.format() == QLatin1String("portrait"), "a new carousel is 4:5");
    check(session.pages() == 5 && session.frames().size() == 2, "one page for the portrait, four for the panorama");
    check(session.loading() && session.photosToLoad() == 2, "the loading counts the photos to render");
    check(waitFor([&] { return previewsReady(session); }), "the previews are rendered in the background");
    check(waitFor([&] { return !session.loading(); }) && session.photosToLoad() == 0, "the loading ends with the queue");
    const QString preview = QUrl(frame(session, 0).value(QStringLiteral("preview")).toString()).toLocalFile();
    check(QFileInfo::exists(preview), "a preview is a file");
    check(std::floor(frame(session, 1).value(QStringLiteral("x")).toDouble()) == 1.0, "the panorama starts on page 2");

    // Edits are undone and redone.
    const double width = frame(session, 0).value(QStringLiteral("width")).toDouble();
    session.setFrameRect(0, QRectF(0.1, 0.1, 0.5, 0.5));
    check(session.canUndo() && session.modified(), "an edit can be undone");
    session.undo();
    check(frame(session, 0).value(QStringLiteral("width")).toDouble() == width, "undo restores the frame");
    session.redo();
    check(frame(session, 0).value(QStringLiteral("width")).toDouble() == 0.5, "redo applies it again");

    // A photo dropped on page 1 is fitted inside it; moving it away closes no page that was
    // occupied by another photo, but moving the portrait off page 1 does.
    session.addPhotoAt(QUrl::fromLocalFile(portrait).toString(), 0);
    check(session.frames().size() == 3 && frame(session, 2).value(QStringLiteral("x")).toDouble() < 1.0,
          "a dropped photo lands on its page");
    session.addPhotoAt(QUrl::fromLocalFile(portrait).toString(), 99);
    check(session.frames().size() == 4 && session.pages() == 6, "past the last page, it gets a new page");
    session.undo();
    session.undo();
    check(session.frames().size() == 2 && session.pages() == 5, "both drops are undone");
    session.setFrameRect(0, QRectF(4.2, 0.2, 0.5, 0.5));
    check(session.pages() == 4, "moving the last photo off a page removes the page");
    check(std::floor(frame(session, 0).value(QStringLiteral("x")).toDouble()) == 3.0, "the moved photo follows the pages");
    session.undo();
    check(session.pages() == 5, "undo brings the page back");
    // The ribbon's choices: a photo taken out comes back with the others.
    session.hidePhoto(QUrl::fromLocalFile(panorama).toString());
    session.hidePhoto(QUrl::fromLocalFile(panorama).toString());
    check(session.hiddenPhotos().size() == 1, "a photo is taken out of the ribbon once");
    session.showAllPhotos();
    check(session.hiddenPhotos().isEmpty(), "all photos come back");
    session.hidePhoto(QUrl::fromLocalFile(portrait).toString());

    // A landscape background spans several pages.
    session.setBackgroundImage(QUrl::fromLocalFile(panorama));
    check(waitFor([&] { return !session.loading(); }) && session.backgroundSpan() == 4,
          "a 3.2:1 background spans four 4:5 pages");
    session.setBackgroundImage(QUrl());
    session.setFormat(QStringLiteral("square"));
    check(session.pageWidth() == 1080 && session.pageHeight() == 1080, "the square format is 1080 x 1080");

    // The project file round trip.
    const QUrl file = QUrl::fromLocalFile(folder.filePath(QStringLiteral("trip")));
    check(session.saveAs(file) && !session.modified(), "the carousel is saved");
    check(QFileInfo::exists(folder.filePath(QStringLiteral("trip.iprcarousel"))), "with its suffix");
    CarouselSession reopened(decoders(calls), memory);
    reopened.hidePhoto(QUrl::fromLocalFile(portrait).toString());
    check(reopened.open(QUrl::fromLocalFile(folder.filePath(QStringLiteral("trip.iprcarousel")))), "it opens again");
    check(reopened.format() == QLatin1String("square") && reopened.frames().size() == 2, "as it was saved");
    check(reopened.hiddenPhotos().isEmpty(), "another carousel brings the ribbon's photos back");
    reopened.newCarousel({});
    check(reopened.frames().isEmpty() && reopened.pages() == 1 && !reopened.modified(), "a new carousel starts blank");

    // The export: one JPEG per page at the format's size.
    const QDir out(folder.filePath(QStringLiteral("out")));
    check(folder.mkpath(QStringLiteral("out")), "an export folder");
    session.exportPages(QUrl::fromLocalFile(out.path()), QStringLiteral("trip"), 90);
    check(session.exporting(), "the export runs as a task");
    check(waitFor([&] { return !session.exporting(); }), "the export ends");
    check(!session.messageIsError(), "without error");
    const QStringList written = out.entryList({QStringLiteral("*.jpg")}, QDir::Files, QDir::Name);
    check(written.size() == session.pages(), "one file per page");
    check(written.value(0) == QLatin1String("trip_01.jpg"), "numbered from 01");
    check(QImageReader(out.filePath(written.value(0))).size() == QSize(1080, 1080), "at the format's size");

    // Sending prepares the pages in a temporary folder.
    QStringList sent;
    bool readyToSend = false;
    QObject::connect(&session, &CarouselSession::readyToSend, &session, [&](const QStringList &paths) {
        sent = paths;
        readyToSend = true;
    });
    session.preparePagesForSending(85);
    check(waitFor([&] { return readyToSend; }), "the pages are ready to send");
    check(sent.size() == session.pages() && QFileInfo::exists(sent.value(0)), "every page is prepared");

    // A missing photo stops the export with a message, writing nothing.
    QFile::remove(panorama);
    session.refreshPhotos();
    const QDir none(folder.filePath(QStringLiteral("none")));
    folder.mkpath(QStringLiteral("none"));
    session.exportPages(QUrl::fromLocalFile(none.path()), QStringLiteral("trip"), 90);
    check(waitFor([&] { return !session.exporting(); }), "the refused export ends");
    check(session.messageIsError() && none.entryList(QDir::Files).isEmpty(), "a missing photo is told, nothing is written");

    if (failures)
        std::cerr << failures << " check(s) failed\n";
    else
        std::cout << "carousel session tests passed\n";
    return failures ? 1 : 0;
}
