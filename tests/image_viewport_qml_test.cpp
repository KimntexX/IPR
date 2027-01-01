#include "patience.h"
#include "UiPreferences.h"

#include <QGuiApplication>
#include <QQmlContext>
#include <QImage>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QScopedPointer>
#include <QTemporaryDir>
#include <QPointer>
#include <QTimer>
#include <QEventLoop>
#include <QWheelEvent>
#include <array>
#include <cmath>
#include <iostream>

// Receives the viewport's point colour picks.
class PickReceiver : public QObject
{
    Q_OBJECT
public:
    double x = -1, y = -1;
    int count = 0;
public slots:
    void picked(double px, double py) { x = px; y = py; ++count; }
    void cancelled() { ++cancellations; }
    void objectClicked(double, double, bool) { ++objectClicks; }
    void viewed(double vx, double vy, double vw, double vh, double fx, double fy)
    {
        view = {vx, vy, vw, vh, fx, fy};
        ++views;
    }
public:
    int cancellations = 0;
    int objectClicks = 0;
    std::array<double, 6> view{};
    int views = 0;
};

namespace {
bool check(bool value, const char *message)
{
    if (!value) std::cerr << "FAILED: " << message << '\n';
    return value;
}
void settle()
{
    QEventLoop loop;
    QTimer::singleShot(60 * Patience, &loop, &QEventLoop::quit);
    loop.exec();
}
bool waitForImage(QObject *viewport)
{
    for (int i = 0; i < 250; ++i) {
        settle();
        if (viewport->property("imageReady").toBool()) return true;
    }
    return false;
}
bool waitForLoaded(QObject *viewport)
{
    const QObject *image = viewport->findChild<QObject *>(QStringLiteral("viewportImage"));
    for (int i = 0; image && i < 250; ++i) {
        settle();
        if (image->property("status").toInt() == 1 && viewport->property("imageReady").toBool()) return true;
    }
    return false;
}
bool waitForComparison(QObject *viewport)
{
    for (int i = 0; i < 250; ++i) {
        settle();
        if (viewport->property("comparisonReady").toBool()) return true;
    }
    return false;
}
double number(QObject *object, const char *name) { return object->property(name).toDouble(); }
bool near(double a, double b) { return std::abs(a-b) < 1e-5; }
QQuickItem *visualItem(QQuickItem *root, const QString &name)
{
    // Repeater delegates follow visual ownership, not necessarily QObject ownership.
    if (root->objectName() == name) return root;
    for (QQuickItem *child : root->childItems())
        if (auto *found = visualItem(child, name)) return found;
    return nullptr;
}
void mouse(QQuickWindow &window, QEvent::Type type, QPointF pos, Qt::MouseButton button,
           Qt::MouseButtons buttons)
{
    QMouseEvent event(type, pos, QPointF(window.mapToGlobal(pos.toPoint())), button, buttons, Qt::NoModifier);
    QCoreApplication::sendEvent(&window, &event);
    QCoreApplication::processEvents();
}
void key(QQuickWindow &window, int code, Qt::KeyboardModifiers modifiers, const QString &text)
{
    QKeyEvent press(QEvent::KeyPress, code, modifiers, text);
    QCoreApplication::sendEvent(&window, &press);
    QKeyEvent release(QEvent::KeyRelease, code, modifiers, text);
    QCoreApplication::sendEvent(&window, &release);
    settle();
}
void click(QQuickWindow &window, QPointF pos)
{
    mouse(window, QEvent::MouseButtonPress, pos, Qt::LeftButton, Qt::LeftButton);
    mouse(window, QEvent::MouseButtonRelease, pos, Qt::LeftButton, Qt::NoButton);
}
}

int main(int argc, char **argv)
{
    QGuiApplication app(argc, argv);
    QTemporaryDir directory;
    QImage image(1600, 1000, QImage::Format_RGBA8888);
    image.fill(QColor("#58718a"));
    const QString first = directory.filePath("first.png");
    const QString updated = directory.filePath("updated.png");
    if (!image.save(first)) return 1;
    image.fill(QColor("#bd7642"));
    if (!image.save(updated)) return 1;
    const QString alphaOriginal = directory.filePath("alpha-original.png");
    const QString alphaCurrent = directory.filePath("alpha-current.png");
    image.fill(QColor(40, 80, 170, 128));
    if (!image.save(alphaOriginal)) return 1;
    image.fill(QColor(180, 90, 30, 128));
    if (!image.save(alphaCurrent)) return 1;
    QQmlEngine engine;
    // The view's shortcuts come from the preferences, as in the application.
    UiPreferences preferences(directory.filePath(QStringLiteral("ipr-ui.ini")));
    engine.rootContext()->setContextProperty(QStringLiteral("uiPreferences"), &preferences);
    // Destroy the scoped QML root before its window/rendering surface, including
    // early assertion returns. Visual parenting alone is not QObject ownership.
    QQuickWindow window;
    QQmlComponent component(&engine, QUrl::fromLocalFile(QStringLiteral(IPR_QML_DIRECTORY "/ImageViewport.qml")));
    QScopedPointer<QObject> object(component.createWithInitialProperties({
        {"width", 800}, {"height", 500}, {"hasImage", true}, {"imageKey", "photo-A"},
        {"source", QUrl::fromLocalFile(first)}, {"originalSource", QUrl::fromLocalFile(first)}}));
    if (!object) { std::cerr << component.errorString().toStdString(); return 1; }
    auto *viewport = qobject_cast<QQuickItem *>(object.data());
    window.setColor(QColor("#20252b"));
    window.resize(800, 500);
    viewport->setParentItem(window.contentItem());
    window.show();
    window.requestActivate();
    if (!check(waitForImage(viewport), "viewport should load the synthetic preview")) return 1;
    auto *canvas = viewport->findChild<QQuickItem *>("viewportImage");
    if (!check(canvas && near(number(viewport, "zoomScale"), .5) && viewport->property("fitMode").toBool()
            && near(canvas->width(), 800) && near(canvas->height(), 500), "initial image should fit")) return 1;
    if (!check(canvas->property("mipmap").toBool() && canvas->property("smooth").toBool(),
               "reduced previews are mipmapped, so the grain does not alias")) return 1;
    auto *fitCanvas = viewport->findChild<QQuickItem *>("fitViewportImage");
    for (int i = 0; i < 50 && fitCanvas && !fitCanvas->isVisible(); ++i) settle();
    if (!check(fitCanvas && fitCanvas->isVisible() && !canvas->isVisible()
            && fitCanvas->property("sourceSize").toSize() == QSize(800, 500)
            && near(fitCanvas->width(), 800) && near(fitCanvas->height(), 500),
               "at fit the preview is reduced to the exact displayed size and replaces the mipmapped one")) return 1;
    // Eyedropper: a click reports its place in the image instead of zooming; Escape cancels.
    PickReceiver receiver;
    QObject::connect(viewport, SIGNAL(pointPicked(double,double)), &receiver, SLOT(picked(double,double)));
    QObject::connect(viewport, SIGNAL(pickingCancelled()), &receiver, SLOT(cancelled()));
    auto *viewportArea = viewport->findChild<QQuickItem *>("viewportMouseArea");
    auto *indicator = viewport->findChild<QQuickItem *>("pickingIndicator");
    viewport->setProperty("picking", true);
    mouse(window, QEvent::MouseMove, QPointF(210, 380), Qt::NoButton, Qt::NoButton);
    if (!check(viewportArea && viewportArea->cursor().shape() == Qt::CrossCursor && indicator && indicator->isVisible(),
               "picking shows a cross cursor and an eyedropper beside the pointer")) return 1;
    click(window, QPointF(200, 375));
    viewport->forceActiveFocus();
    key(window, Qt::Key_Escape, Qt::NoModifier, QString());
    if (!check(receiver.count == 1 && near(receiver.x, .25) && near(receiver.y, .75) &&
               viewport->property("fitMode").toBool() && receiver.cancellations == 1,
               "picking should report the image place without zooming, and Escape should cancel")) return 1;
    viewport->setProperty("picking", false);
    click(window, QPointF(400, 250));
    if (!check(near(number(viewport, "zoomScale"), 1), "click should zoom to actual preview size")) return 1;
    if (!check(!fitCanvas->isVisible() && canvas->isVisible(), "zoomed views use the full preview")) return 1;
    mouse(window, QEvent::MouseButtonPress, QPointF(400, 250), Qt::LeftButton, Qt::LeftButton);
    mouse(window, QEvent::MouseMove, QPointF(490, 310), Qt::NoButton, Qt::LeftButton);
    mouse(window, QEvent::MouseButtonRelease, QPointF(490, 310), Qt::LeftButton, Qt::NoButton);
    if (!check(near(number(viewport, "offsetX"), 90) && near(number(viewport, "offsetY"), 60)
            && near(number(viewport, "zoomScale"), 1), "drag should pan without toggling zoom on release")) return 1;
    // The middle button pans too, even while a mask tool holds the left and right buttons.
    const auto middleDrag = [&](QPointF from, QPointF by) {
        mouse(window, QEvent::MouseButtonPress, from, Qt::MiddleButton, Qt::MiddleButton);
        mouse(window, QEvent::MouseMove, from + by / 2, Qt::NoButton, Qt::MiddleButton);
        mouse(window, QEvent::MouseMove, from + by, Qt::NoButton, Qt::MiddleButton);
        mouse(window, QEvent::MouseButtonRelease, from + by, Qt::MiddleButton, Qt::NoButton);
    };
    middleDrag(QPointF(400, 250), QPointF(30, 20));
    if (!check(near(number(viewport, "offsetX"), 120) && near(number(viewport, "offsetY"), 80)
            && near(number(viewport, "zoomScale"), 1), "a middle-button drag pans the photo")) return 1;
    QObject::connect(viewport, SIGNAL(maskObjectClicked(double,double,bool)), &receiver, SLOT(objectClicked(double,double,bool)));
    viewport->setProperty("maskShape", QVariantMap{{QStringLiteral("kind"), QStringLiteral("objectClick")},
                                                   {QStringLiteral("clicks"), QVariantList{}}});
    settle();
    middleDrag(QPointF(400, 250), QPointF(-50, -30));
    if (!check(near(number(viewport, "offsetX"), 70) && near(number(viewport, "offsetY"), 50) && receiver.objectClicks == 0,
               "while clicks guide a mask, the middle button pans and places no click")) return 1;
    click(window, QPointF(400, 250));
    if (!check(receiver.objectClicks == 1 && near(number(viewport, "offsetX"), 70),
               "the left click still places a click")) return 1;
    viewport->setProperty("maskShape", QVariant::fromValue(nullptr));
    settle();
    const QPointF anchor(300, 200);
    const QPointF imagePoint((anchor.x()-canvas->x())/number(viewport, "zoomScale"),
                             (anchor.y()-canvas->y())/number(viewport, "zoomScale"));
    QWheelEvent wheel(anchor, QPointF(window.mapToGlobal(anchor.toPoint())), QPoint(), QPoint(0, 120),
                      Qt::NoButton, Qt::ControlModifier, Qt::NoScrollPhase, false);
    QCoreApplication::sendEvent(&window, &wheel);
    settle();
    if (!check(near(number(viewport, "zoomScale"), 1.25)
            && near((anchor.x()-canvas->x())/1.25, imagePoint.x())
            && near((anchor.y()-canvas->y())/1.25, imagePoint.y()), "Ctrl wheel should zoom around the mouse")) return 1;
    const double previousOffset = number(viewport, "offsetY");
    QWheelEvent plainWheel(anchor, QPointF(window.mapToGlobal(anchor.toPoint())), QPoint(), QPoint(0, -120),
                           Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
    QCoreApplication::sendEvent(&window, &plainWheel);
    settle();
    if (!check(near(number(viewport, "zoomScale"), 1.25) && number(viewport, "offsetY") < previousOffset,
               "plain wheel should pan, not zoom")) return 1;
    const double preservedX = number(viewport, "offsetX");
    const double preservedY = number(viewport, "offsetY");
    viewport->setProperty("source", QUrl::fromLocalFile(updated));
    // Wait for the refreshed preview itself: the former one keeps the view ready while it loads.
    if (!check(waitForLoaded(viewport) && near(number(viewport, "zoomScale"), 1.25)
            && near(number(viewport, "offsetX"), preservedX) && near(number(viewport, "offsetY"), preservedY),
               "an adjustment preview refresh should preserve zoom and pan")) return 1;
    viewport->setProperty("imageKey", "photo-B");
    if (!check(viewport->property("fitMode").toBool() && near(number(viewport, "zoomScale"), .5)
            && near(number(viewport, "offsetX"), 0) && near(number(viewport, "offsetY"), 0),
               "changing photo should reset to fit")) return 1;
    viewport->forceActiveFocus();
    key(window, Qt::Key_Equal, Qt::ControlModifier, "=");
    if (!check(near(number(viewport, "zoomScale"), .625), "Ctrl = should zoom in")) return 1;
    key(window, Qt::Key_Minus, Qt::ControlModifier, "-");
    if (!check(near(number(viewport, "zoomScale"), .5), "Ctrl - should zoom out")) return 1;
    key(window, Qt::Key_Plus, Qt::ControlModifier | Qt::ShiftModifier, "+");
    if (!check(near(number(viewport, "zoomScale"), .625), "Ctrl Shift + should zoom in without ambiguous shortcuts")) return 1;
    key(window, Qt::Key_1, Qt::ControlModifier, "1");
    if (!check(near(number(viewport, "zoomScale"), 1), "Ctrl 1 should select actual preview size")) return 1;
    key(window, Qt::Key_0, Qt::ControlModifier, "0");
    if (!check(viewport->property("fitMode").toBool(), "Ctrl 0 should return to fit")) return 1;
    // A full resolution twice the preview: 100 % counts the file's pixels, and the
    // enlarged preview asks for its detail, shown in its place once of the right size.
    {
        QImage fine(3200, 2000, QImage::Format_RGBA8888);
        fine.fill(QColor("#7a8f3c"));
        const QString finePath = directory.filePath("detail.png");
        const QString wrongPath = directory.filePath("detail-wrong.png");
        if (!fine.save(finePath) || !image.save(wrongPath)) return 1;
        viewport->setProperty("detailRatio", 2.0);
        if (!check(!viewport->property("wantsDetail").toBool(), "no detail asked at fit")) return 1;
        key(window, Qt::Key_1, Qt::ControlModifier, "1");
        auto *percentage = visualItem(viewport, "zoomPercentage");
        if (!check(near(number(viewport, "zoomScale"), 2) && percentage &&
                   percentage->property("text").toString() == QStringLiteral("100 %"),
                   "100 % is one file pixel per unit")) return 1;
        if (!check(viewport->property("wantsDetail").toBool(), "the enlarged preview asks for its detail")) return 1;
        auto *detail = viewport->findChild<QQuickItem *>("detailViewportImage");
        viewport->setProperty("detailSource", QUrl::fromLocalFile(wrongPath));
        for (int i = 0; i < 20; ++i) settle();
        if (!check(detail && !detail->isVisible() && !viewport->property("showingDetail").toBool(),
                   "a detail of another size is not shown")) return 1;
        viewport->setProperty("detailSource", QUrl::fromLocalFile(finePath));
        for (int i = 0; i < 250 && !detail->isVisible(); ++i) settle();
        if (!check(detail->isVisible() && near(detail->width(), canvas->width()) && near(detail->x(), canvas->x()),
                   "the detail takes the preview's place and size")) return 1;
        key(window, Qt::Key_0, Qt::ControlModifier, "0");
        if (!check(!viewport->property("wantsDetail").toBool() && !detail->isVisible(),
                   "back at fit, the detail is no longer asked")) return 1;
        viewport->setProperty("detailSource", QUrl());
        viewport->setProperty("detailRatio", 1.0);
    }
    // Tiles: zoomed in, the view reports its visible part in pixels of the full resolution, and
    // each tile sits where that part of the preview is.
    {
        QImage tile(512, 512, QImage::Format_RGBA8888);
        tile.fill(QColor("#c03020"));
        const QString tilePath = directory.filePath("tile.png");
        if (!tile.save(tilePath)) return 1;
        QObject::connect(viewport, SIGNAL(detailViewReported(double,double,double,double,double,double)),
                         &receiver, SLOT(viewed(double,double,double,double,double,double)));
        viewport->setProperty("detailRatio", 2.0);
        viewport->setProperty("detailSize", QSizeF(3200, 2000));
        key(window, Qt::Key_1, Qt::ControlModifier, "1");
        for (int i = 0; i < 5; ++i) settle();
        // One file pixel per screen pixel: the visible part is the viewport's size, around the centre.
        const double visibleWidth = std::min(viewport->width(), canvas->width());
        const double visibleHeight = std::min(viewport->height(), canvas->height());
        if (!check(receiver.views > 0 && near(receiver.view[2], visibleWidth) && near(receiver.view[3], visibleHeight),
                   "the visible part in pixels of the full resolution")) return 1;
        if (!check(std::abs(receiver.view[0] + receiver.view[2] / 2 - 1600) < 1 &&
                   std::abs(receiver.view[1] + receiver.view[3] / 2 - 1000) < 1,
                   "centred on the image's centre")) return 1;
        const QUrl tileUrl = QUrl::fromLocalFile(tilePath);
        viewport->setProperty("detailTiles", QVariantList{QVariantMap{{"x", 1536}, {"y", 512}, {"width", 512},
                                                                      {"height", 512}, {"source", tileUrl.toString()}}});
        auto *clip = viewport->findChild<QQuickItem *>("currentClip");
        // Guarded: back at fit the view destroys the tile, as it should.
        QPointer<QQuickItem> shown;
        for (int i = 0; i < 50 && !shown; ++i) {
            settle();
            for (QQuickItem *child : clip ? clip->childItems() : QList<QQuickItem *>())
                if (child->property("tileSource").toString() == tileUrl.toString() && child->isVisible())
                    shown = child;
        }
        if (!check(shown && near(shown->x(), canvas->x() + 1536 * canvas->width() / 3200) &&
                   near(shown->y(), canvas->y() + 512 * canvas->height() / 2000) &&
                   near(shown->width(), 512 * canvas->width() / 3200),
                   "a tile sits on its part of the preview")) return 1;
        // At 100 % the tile is smoothed as before; beyond, each file pixel is a sharp square, while the
        // preview standing in for finer pixels stays smoothed.
        if (!check(shown->property("smooth").toBool() && !viewport->property("crispPixels").toBool(),
                   "at 100 %, smoothed")) return 1;
        key(window, Qt::Key_Plus, Qt::ControlModifier, "+");
        for (int i = 0; i < 3; ++i) settle();
        if (!check(shown && viewport->property("crispPixels").toBool() && !shown->property("smooth").toBool() &&
                   canvas->property("smooth").toBool() && viewport->property("imageReady").toBool(),
                   "beyond 100 %, the file's pixels are sharp squares, the preview stays smoothed")) return 1;
        // The comparison keeps the full resolution: the original's tiles sit on its side, same places.
        viewport->setProperty("comparisonEnabled", true);
        viewport->setProperty("originalDetailTiles", QVariantList{QVariantMap{{"x", 1536}, {"y", 512}, {"width", 512},
                                                                              {"height", 512}, {"source", tileUrl.toString()}}});
        auto *originalClip = viewport->findChild<QQuickItem *>("originalClip");
        auto *originalCanvas = viewport->findChild<QQuickItem *>("originalViewportImage");
        QPointer<QQuickItem> original;
        for (int i = 0; i < 50 && !original; ++i) {
            settle();
            for (QQuickItem *child : originalClip ? originalClip->childItems() : QList<QQuickItem *>())
                if (child->property("tileSource").toString() == tileUrl.toString() && child->isVisible())
                    original = child;
        }
        if (!check(viewport->property("wantsOriginalDetail").toBool() && viewport->property("wantsDetail").toBool() &&
                   original && originalCanvas &&
                   near(original->x(), originalCanvas->x() + 1536 * originalCanvas->width() / 3200) &&
                   near(original->width(), 512 * originalCanvas->width() / 3200),
                   "in the comparison, an original tile sits on its part of the original")) return 1;
        viewport->setProperty("comparisonEnabled", false);
        for (int i = 0; i < 3; ++i) settle();
        if (!check(!viewport->property("wantsOriginalDetail").toBool() && (!original || !original->isVisible()),
                   "the comparison closed, no original tile shows")) return 1;
        viewport->setProperty("originalDetailTiles", QVariantList());
        key(window, Qt::Key_0, Qt::ControlModifier, "0");
        for (int i = 0; i < 3; ++i) settle();
        if (!check(!shown || !shown->isVisible() || shown->parentItem() == nullptr, "back at fit, no tile shows")) return 1;
        viewport->setProperty("detailTiles", QVariantList());
        viewport->setProperty("detailSize", QSizeF(0, 0));
        viewport->setProperty("detailRatio", 1.0);
    }
    QObject *plus = visualItem(viewport, "zoomInButton");
    QObject *fit = visualItem(viewport, "fitImageButton");
    if (!check(plus && fit, "zoom toolbar should exist")) return 1;
    QMetaObject::invokeMethod(plus, "clicked");
    if (!check(near(number(viewport, "zoomScale"), .625), "zoom button should act on the same scale")) return 1;
    QObject *compare = visualItem(viewport, "compareImageButton");
    auto *originalCanvas = visualItem(viewport, "originalViewportImage");
    if (!check(compare && originalCanvas && waitForComparison(viewport)
            && compare->property("enabled").toBool(), "comparison should wait for a matching origin preview")) return 1;
    if (!check(originalCanvas->property("mipmap").toBool(), "the original preview is mipmapped like the edited one")) return 1;
    QMetaObject::invokeMethod(compare, "clicked");
    if (!check(viewport->property("showingComparison").toBool()
            && compare->property("checked").toBool(), "comparison button should show the split view")) return 1;
    const double beforeDragX = number(viewport, "offsetX");
    mouse(window, QEvent::MouseButtonPress, QPointF(400, 250), Qt::LeftButton, Qt::LeftButton);
    mouse(window, QEvent::MouseMove, QPointF(560, 250), Qt::NoButton, Qt::LeftButton);
    mouse(window, QEvent::MouseButtonRelease, QPointF(560, 250), Qt::LeftButton, Qt::NoButton);
    if (!check(near(number(viewport, "comparisonPosition"), .7)
            && near(number(viewport, "offsetX"), beforeDragX)
            && near(number(viewport, "zoomScale"), .625), "divider drag should change only the split")) return 1;
    const QPointF currentOrigin = canvas->mapToItem(viewport, QPointF());
    const QPointF beforeOrigin = originalCanvas->mapToItem(viewport, QPointF());
    if (!check(near(currentOrigin.x(), beforeOrigin.x()) && near(currentOrigin.y(), beforeOrigin.y())
            && near(canvas->width(), originalCanvas->width()) && near(canvas->height(), originalCanvas->height()),
               "comparison images should share zoom and pan geometry")) return 1;
    QWheelEvent dividerWheel(QPointF(560, 250), QPointF(window.mapToGlobal(QPoint(560, 250))),
        QPoint(), QPoint(0, 120), Qt::NoButton, Qt::ControlModifier, Qt::NoScrollPhase, false);
    QCoreApplication::sendEvent(&window, &dividerWheel);
    settle();
    if (!check(near(number(viewport, "zoomScale"), .78125), "Ctrl wheel should also zoom above the divider")) return 1;
    key(window, Qt::Key_0, Qt::ControlModifier, "0");
    // The fitted previews load asynchronously: wait until both halves are painted.
    const auto splitPainted = [&](const QImage &frame) {
        return !frame.isNull() && frame.pixelColor(200, 250) == QColor("#58718a")
            && frame.pixelColor(700, 250) == QColor("#bd7642");
    };
    QImage split = window.grabWindow();
    for (int i = 0; i < 250 && !splitPainted(split); ++i) {
        settle();
        split = window.grabWindow();
    }
    if (!check(splitPainted(split), "split should paint origin left and current right")) return 1;
    viewport->forceActiveFocus();
    const double savedScale = number(viewport, "zoomScale");
    const double savedOffset = number(viewport, "offsetX");
    const double savedSplit = number(viewport, "comparisonPosition");
    QKeyEvent holdPress(QEvent::KeyPress, Qt::Key_Space, Qt::NoModifier, " ");
    QKeyEvent holdRelease(QEvent::KeyRelease, Qt::Key_Space, Qt::NoModifier, " ");
    QCoreApplication::sendEvent(&window, &holdPress);
    settle();
    if (!check(viewport->property("showingOriginal").toBool() &&
               !viewport->property("showingComparison").toBool() &&
               window.grabWindow().pixelColor(700, 250) == QColor("#58718a"),
               "holding Space must show the original across the entire image")) return 1;
    QCoreApplication::sendEvent(&window, &holdRelease);
    settle();
    if (!check(!viewport->property("showingOriginal").toBool() &&
               viewport->property("showingComparison").toBool() &&
               near(savedScale, number(viewport, "zoomScale")) &&
               near(savedOffset, number(viewport, "offsetX")) &&
               near(savedSplit, number(viewport, "comparisonPosition")),
               "release must restore the split and preserve the image transform")) return 1;
    QCoreApplication::sendEvent(&window, &holdPress);
    auto *otherFocus = new QQuickItem(window.contentItem());
    otherFocus->forceActiveFocus();
    if (!check(!viewport->property("originalHeld").toBool(), "losing focus must release the original")) return 1;
    viewport->forceActiveFocus();
    viewport->setProperty("source", QUrl::fromLocalFile(alphaCurrent));
    viewport->setProperty("originalSource", QUrl::fromLocalFile(alphaOriginal));
    if (!check(waitForImage(viewport) && waitForComparison(viewport), "transparent comparison fixtures should load")) return 1;
    const QImage alphaSplit = window.grabWindow();
    viewport->setProperty("comparisonEnabled", false);
    settle();
    const QImage currentOnly = window.grabWindow();
    viewport->setProperty("comparisonEnabled", true);
    viewport->setProperty("comparisonPosition", 1);
    settle();
    const QImage originalOnly = window.grabWindow();
    if (!check(!alphaSplit.isNull() && !currentOnly.isNull() && !originalOnly.isNull()
            && alphaSplit.pixelColor(200, 250) == originalOnly.pixelColor(200, 250)
            && alphaSplit.pixelColor(700, 250) == currentOnly.pixelColor(700, 250)
            && originalOnly.pixelColor(200, 250) != currentOnly.pixelColor(200, 250),
               "transparent origin must not be blended over the current preview")) return 1;
    viewport->setProperty("comparisonPosition", .7);
    key(window, Qt::Key_Y, Qt::ControlModifier | Qt::ShiftModifier, "Y");
    if (!check(!viewport->property("comparisonEnabled").toBool(), "Ctrl Shift Y should toggle the comparison")) return 1;
    key(window, Qt::Key_Y, Qt::ControlModifier | Qt::ShiftModifier, "Y");
    viewport->setProperty("source", QUrl::fromLocalFile(first));
    if (!check(waitForImage(viewport) && waitForComparison(viewport)
            && viewport->property("showingComparison").toBool()
            && near(number(viewport, "comparisonPosition"), .7), "preview updates should preserve the comparison")) return 1;
    QMetaObject::invokeMethod(viewport, "moveComparison", Q_ARG(QVariant, -500));
    if (!check(near(number(viewport, "comparisonPosition"), 0), "divider should not move left of the viewport")) return 1;
    QMetaObject::invokeMethod(viewport, "moveComparison", Q_ARG(QVariant, 9000));
    if (!check(near(number(viewport, "comparisonPosition"), 1), "divider should not move right of the viewport")) return 1;
    viewport->setProperty("imageKey", "photo-C");
    if (!check(!viewport->property("comparisonEnabled").toBool()
            && near(number(viewport, "comparisonPosition"), .5), "changing photo should reset the comparison")) return 1;
    QMetaObject::invokeMethod(viewport, "setZoom", Q_ARG(QVariant, 1000), Q_ARG(QVariant, 400), Q_ARG(QVariant, 250));
    if (!check(near(number(viewport, "zoomScale"), 8) && !plus->property("enabled").toBool(), "zoom should have an upper bound")) return 1;
    viewport->setProperty("offsetX", 1e9);
    viewport->setProperty("offsetY", -1e9);
    QMetaObject::invokeMethod(viewport, "clampPan");
    if (!check(near(number(viewport, "offsetX"), number(viewport, "maxOffsetX"))
            && near(number(viewport, "offsetY"), -number(viewport, "maxOffsetY")), "pan should stay within the image")) return 1;
    QMetaObject::invokeMethod(fit, "clicked");
    viewport->setWidth(400);
    viewport->setHeight(500);
    if (!check(near(number(viewport, "zoomScale"), .25) && near(canvas->y(), 125), "fit should react to window resizing and center letterboxes")) return 1;
    QMetaObject::invokeMethod(viewport, "toggleZoom", Q_ARG(QVariant, 100), Q_ARG(QVariant, 50));
    if (!check(viewport->property("fitMode").toBool(), "clicking a letterbox should not zoom")) return 1;
    QMetaObject::invokeMethod(viewport, "setZoom", Q_ARG(QVariant, 0.0001), Q_ARG(QVariant, 200), Q_ARG(QVariant, 250));
    if (!check(near(number(viewport, "zoomScale"), .05), "zoom should have a lower bound")) return 1;
    for (int narrowWidth : {280, 350, 500, 800}) {
        viewport->setWidth(narrowWidth);
        settle();
        auto *toolbar = viewport->findChild<QQuickItem *>("viewportToolbar");
        if (!check(toolbar && toolbar->x() >= 0 && toolbar->x() + toolbar->width() <= narrowWidth,
                   "zoom and comparison toolbar must stay inside narrow viewports")) return 1;
        for (const QString &name : {QStringLiteral("compareImageButton"), QStringLiteral("holdOriginalButton"),
                                   QStringLiteral("actualSizeButton")}) {
            auto *button = visualItem(viewport, name);
            const QPointF position = button->mapToItem(toolbar, QPointF());
            if (!check(position.x() >= 0 && position.y() >= 0 &&
                       position.x() + button->width() <= toolbar->width() + .1 &&
                       position.y() + button->height() <= toolbar->height() + .1,
                       "every toolbar action must remain visible when its grid wraps")) return 1;
        }
    }
    // The camera's preview fades out over IPR's rendering instead of jumping to it (#91).
    {
        auto *cameraFrame = viewport->findChild<QQuickItem *>("cameraPreviewFade");
        viewport->setProperty("cameraSource", QUrl::fromLocalFile(first).toString());
        for (int i = 0; i < 100 && cameraFrame && cameraFrame->property("status").toInt() != 1; ++i) settle();
        if (!check(cameraFrame && !cameraFrame->isVisible(), "the camera's preview is held, hidden, while it shows")) return 1;
        viewport->setProperty("source", QUrl::fromLocalFile(updated));
        viewport->setProperty("cameraSource", QString());
        if (!check(cameraFrame->isVisible() && cameraFrame->opacity() > .5,
                   "when the rendering replaces it, the camera's preview covers it")) return 1;
        for (int i = 0; i < 40 && cameraFrame->isVisible(); ++i) settle();
        if (!check(!cameraFrame->isVisible() && cameraFrame->property("source").toUrl().isEmpty(),
                   "then fades out and is released")) return 1;
        viewport->setProperty("cameraSource", QUrl::fromLocalFile(first).toString());
        for (int i = 0; i < 100 && cameraFrame->property("status").toInt() != 1; ++i) settle();
        viewport->setProperty("cameraSource", QString());
        viewport->setProperty("imageKey", "photo-B");
        if (!check(!cameraFrame->isVisible(), "another photo stops the fade")) return 1;
        viewport->setProperty("imageKey", "photo-A");
    }
    viewport->setProperty("hasImage", false);
    if (!check(!viewport->property("imageReady").toBool() && !plus->property("enabled").toBool()
            && viewport->property("fitMode").toBool(), "without an image, interactions should be disabled")) return 1;
    if (!check(!compare->property("enabled").toBool() && !viewport->property("showingComparison").toBool(),
               "comparison should be disabled without an image")) return 1;
    std::cout << "Viewport zoom, comparison, click, drag, wheel, shortcuts, bounds and refresh checks passed" << std::endl;
    return 0;
}

#include "image_viewport_qml_test.moc"
