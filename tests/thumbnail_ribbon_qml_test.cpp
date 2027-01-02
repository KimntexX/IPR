#include "ImageFilterModel.h"
#include "ThumbnailProvider.h"
#include "controlled_memory.h"
#include "imageeditor.h"
#include "imageprovider.h"
#include "Sidecar.h"

#include <QDeadlineTimer>
#include <QDir>
#include <QFileInfo>
#include <QGuiApplication>
#include <QImage>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QScopedPointer>
#include <QTemporaryDir>
#include <QThread>
#include <QUrl>

#include <iostream>

// The ribbon loads the thumbnails of the photos on screen, wherever it is scrolled and
// whatever its filter removes or brings back.
namespace {
constexpr int PhotoCount = 120;

bool check(bool condition, const char *message)
{
    if (!condition)
        std::cerr << "FAILED: " << message << '\n';
    return condition;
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

// Every photo on screen has its thumbnail, and there is at least one.
bool thumbnailsShown(const QQuickItem *list)
{
    int onScreen = 0;
    for (const QQuickItem *delegate : list->property("contentItem").value<QQuickItem *>()->childItems()) {
        if (!delegate->objectName().startsWith(QStringLiteral("thumbnail_")) || !delegate->isVisible())
            continue;
        const double left = delegate->x() - list->property("contentX").toDouble();
        if (left + delegate->width() <= 0 || left >= list->width())
            continue;
        const auto *image = delegate->findChild<QQuickItem *>(QStringLiteral("thumbnailImage"));
        constexpr int Ready = 1; // Image.Ready
        if (!image || image->property("status").toInt() != Ready)
            return false;
        ++onScreen;
    }
    return onScreen > 0;
}
}

int main(int argc, char **argv)
{
    QGuiApplication app(argc, argv);
    QTemporaryDir directory;
    const QDir folder(directory.path());
    QImage photo(48, 32, QImage::Format_RGB32);
    photo.fill(Qt::darkCyan);
    for (int index = 0; index < PhotoCount; ++index) {
        const QString file = folder.filePath(QStringLiteral("%1.png").arg(index, 3, 10, QLatin1Char('0')));
        Sidecar::Document document;
        document.metadata.rating = index % 5 == 0 ? 5 : 1;
        document.metadata.ratingSet = true;
        if (!check(directory.isValid() && photo.save(file) && Sidecar::write(file, document), "the folder is ready"))
            return 1;
    }

    ImageProvider provider;
    QQmlEngine engine;
    auto *thumbnails = new ThumbnailProvider; // owned by the engine
    engine.addImageProvider(QStringLiteral("thumbnail"), thumbnails);
    ImageEditor editor(&provider, thumbnails, nullptr, controlledMemory);
    editor.openImage(QUrl::fromLocalFile(QFileInfo(folder.filePath(QStringLiteral("060.png"))).canonicalFilePath()));
    ImageFilterModel *filter = editor.imageFilter();
    if (!check(waitFor([&] { return filter->count() == PhotoCount && editor.hasImage(); }), "the folder is listed"))
        return 1;

    QQmlComponent component(&engine, QUrl::fromLocalFile(QStringLiteral(IPR_QML_DIRECTORY "/ThumbnailRibbon.qml")));
    QScopedPointer<QObject> root(component.createWithInitialProperties(
        {{QStringLiteral("editor"), QVariant::fromValue(&editor)}}));
    auto *ribbon = qobject_cast<QQuickItem *>(root.data());
    if (!ribbon)
        std::cerr << component.errorString().toStdString();
    auto *list = ribbon ? ribbon->findChild<QQuickItem *>(QStringLiteral("thumbnailList")) : nullptr;
    if (!check(list != nullptr, "the ribbon loads"))
        return 1;
    QQuickWindow window;
    window.resize(900, 150);
    ribbon->setParentItem(window.contentItem());
    ribbon->setSize(QSizeF(900, 150));
    window.show();

    const auto shown = [&] { return thumbnailsShown(list); };
    const auto scrollTo = [&](int index) {
        constexpr int Center = 1; // ListView.Center
        QMetaObject::invokeMethod(list, "positionViewAtIndex", Q_ARG(int, index), Q_ARG(int, Center));
    };
    if (!check(waitFor(shown), "the thumbnails show at the start of the folder"))
        return 1;
    for (const int start : {40, 80, PhotoCount - 1}) {
        scrollTo(start);
        if (!check(waitFor(shown), "the thumbnails show once scrolled"))
            return 1;
        filter->setMinimumRating(5);
        if (!check(waitFor([&] { return filter->count() == PhotoCount / 5; }), "the filter keeps its photos") ||
            !check(waitFor(shown), "the thumbnails show after filtering a scrolled ribbon"))
            return 1;
        filter->clear();
        if (!check(waitFor([&] { return filter->count() == PhotoCount; }), "the folder is whole again") ||
            !check(waitFor(shown), "the thumbnails show after the filter is cleared"))
            return 1;
        scrollTo(0);
        if (!check(waitFor(shown), "the thumbnails show back at the start"))
            return 1;
    }
    // Without its delegates, every request still finishes and QML deletes its
    // response, before the engine and its image reader thread go.
    root.reset();
    if (!check(waitFor([] { return ThumbnailProvider::liveResponses() == 0; }),
               "QML deletes every thumbnail response before the engine is destroyed"))
        return 1;
    return 0;
}
