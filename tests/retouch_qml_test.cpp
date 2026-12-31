// The Retouch tab in a window: the real editor, on a generated photo.
#include "controlled_memory.h"
#include "imageeditor.h"
#include "imageprovider.h"
#include "qml_warnings.h"

#include <QCoreApplication>
#include <QDir>
#include <QEventLoop>
#include <QGuiApplication>
#include <QImage>
#include <QMouseEvent>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QTemporaryDir>
#include <QTimer>
#include <QUrl>
#include <QVariantMap>

#include <cmath>
#include <functional>
#include <iostream>
#include <random>

namespace {

bool check(bool condition, const char *message)
{
    if (!condition)
        std::cerr << "FAILED: " << message << '\n';
    return condition;
}

bool waitFor(const std::function<bool()> &done, int milliseconds = 60000)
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

void settle()
{
    QEventLoop loop;
    QTimer::singleShot(50, &loop, &QEventLoop::quit);
    loop.exec();
}

QQuickItem *named(QQuickItem *root, const QString &name)
{
    if (root->objectName() == name)
        return root;
    for (QQuickItem *child : root->childItems())
        if (QQuickItem *found = named(child, name))
            return found;
    return nullptr;
}

void click(QQuickItem *button)
{
    if (button)
        QMetaObject::invokeMethod(button, "click");
    QCoreApplication::processEvents();
}

void mouseClick(QQuickWindow &window, const QPointF &point, Qt::MouseButton button = Qt::LeftButton,
                Qt::KeyboardModifiers modifiers = Qt::NoModifier)
{
    unsigned long timestamp = 1000;
    for (auto type : {QEvent::MouseButtonPress, QEvent::MouseButtonRelease}) {
        QMouseEvent event(type, point, QPointF(window.mapToGlobal(point.toPoint())),
            button, type == QEvent::MouseButtonPress ? button : Qt::NoButton,
            modifiers);
        event.setTimestamp(timestamp);
        timestamp += 50;
        QCoreApplication::sendEvent(&window, &event);
        QCoreApplication::processEvents();
    }
}

} // namespace

int main(int argc, char **argv)
{
    QGuiApplication app(argc, argv);
    const MessageCounter bindingLoops(QStringLiteral("Binding loop detected"));
    QTemporaryDir folder;
    if (!check(folder.isValid(), "a temporary folder")) return 1;
    QImage image(400, 300, QImage::Format_RGB32);
    std::mt19937 random(3);
    for (int y = 0; y < image.height(); ++y)
        for (int x = 0; x < image.width(); ++x) {
            const int grain = int(random() % 11) - 5;
            image.setPixel(x, y, qRgb(100 + grain, 120 + grain, 80 + grain));
        }
    for (int y = 140; y < 160; ++y)
        for (int x = 190; x < 210; ++x)
            image.setPixel(x, y, qRgb(250, 250, 250));
    const QString photo = QDir(folder.path()).filePath(QStringLiteral("photo.png"));
    image.save(photo);

    ImageProvider provider;
    ImageEditor editor(&provider, nullptr, nullptr, controlledMemory);
    QQmlEngine engine;
    QQmlComponent component(&engine, QUrl::fromLocalFile(QStringLiteral(IPR_QML_DIRECTORY "/RetouchPanel.qml")));
    QScopedPointer<QObject> object(component.createWithInitialProperties({{QStringLiteral("editor"), QVariant::fromValue(&editor)}}));
    if (!object) {
        std::cerr << component.errorString().toStdString();
        return 1;
    }
    auto *panel = qobject_cast<QQuickItem *>(object.data());
    QQuickWindow window;
    window.resize(360, 1000);
    panel->setParentItem(window.contentItem());
    panel->setWidth(360);
    panel->setHeight(1000);
    window.show();
    settle();

    auto *remove = named(panel, QStringLiteral("retouchNew_remove"));
    auto *heal = named(panel, QStringLiteral("retouchNew_heal"));
    auto *clone = named(panel, QStringLiteral("retouchNew_clone"));
    auto *details = named(panel, QStringLiteral("retouchDetails"));
    auto *zone = named(panel, QStringLiteral("retouchShowZone"));
    auto *source = named(panel, QStringLiteral("retouchPlaceSource"));
    auto *paintTarget = named(panel, QStringLiteral("retouchPaintTarget"));
    auto *finish = named(panel, QStringLiteral("retouchFinish"));
    auto *opacity = named(panel, QStringLiteral("retouchOpacity"));
    auto *hint = named(panel, QStringLiteral("retouchHint"));
    if (!check(remove && heal && clone && details && zone && source && opacity && hint && paintTarget && finish, "the panel has its controls")) return 1;

    // Before a photo, nothing can start.
    if (!check(!remove->isEnabled(), "without a photo no retouch can start")) return 1;
    if (!check(!details->isVisible(), "and there is nothing in hand")) return 1;
    if (!check(panel->property("currentShape").isNull() || !panel->property("currentShape").isValid() || panel->property("currentShape").toMap().isEmpty(), "and nothing to paint")) return 1;

    editor.loadImage(QUrl::fromLocalFile(photo));
    if (!check(waitFor([&] { return editor.hasImage() && !editor.busy() && editor.imageSource().size() > 0; }), "the photo loads")) return 1;
    settle();
    if (!check(remove->isEnabled(), "a photo can be retouched")) return 1;

    // A retouch comes in hand, ready to paint.
    click(remove);
    settle();
    if (!check(editor.retouchControls()->items().size() == 1 && panel->property("selected").toInt() == 0, "the button adds a retouch and selects it")) return 1;
    if (!check(details->isVisible(), "its details show")) return 1;
    if (!check(panel->property("currentShape").toMap().value(QStringLiteral("kind")).toString() == QStringLiteral("brush"), "the viewport paints")) return 1;
    if (!check(hint->property("text").toString().contains(QStringLiteral("inventée")), "and says that the zone is invented")) return 1;
    if (!check(!source->isVisible(), "erasing has no source to move")) return 1;

    // The brush's size reads in pixels of the photo, down to one pixel; the recipe keeps a share.
    {
        const QVariantMap geometry = editor.geometryControls()->values();
        const double side = std::max(geometry.value(QStringLiteral("canvasWidth")).toDouble(),
                                     geometry.value(QStringLiteral("canvasHeight")).toDouble());
        auto *size = named(panel, QStringLiteral("retouchBrushSize"));
        if (!check(size && side > 0 && size->property("minimumValue").toDouble() == 1
                   && std::abs(size->property("maximumValue").toDouble() - std::round(0.4 * side)) < 1e-9
                   && std::abs(size->property("value").toDouble() - 0.03 * 2 * side) < 1e-6,
                   "the brush's size reads in pixels of the photo")) return 1;
        QMetaObject::invokeMethod(size, "valueEdited", Q_ARG(double, 1.0));
        if (!check(std::abs(panel->property("brushSize").toDouble() - 0.5 / side) < 1e-12,
                   "a one-pixel brush is half a pixel of radius")) return 1;
        panel->setProperty("brushSize", 0.03);
    }

    // The viewport's stroke reaches the engine.
    const QVariant centre(QVariantList{0.5, 0.5});
    QMetaObject::invokeMethod(panel, "applyStroke", Q_ARG(QVariant, centre));
    if (!check(waitFor([&] { return !editor.busy(); }), "the stroke renders")) return 1;
    settle();
    if (!check(editor.retouchControls()->items().at(0).toMap().value(QStringLiteral("strokes")).toInt() == 1, "the stroke is kept")) return 1;
    if (!check(qRed(provider.image().pixel(provider.image().width() / 2, provider.image().height() / 2)) < 180, "the spot is gone")) return 1;

    // The opacity goes both ways.
    opacity->setProperty("value", 40);
    QMetaObject::invokeMethod(opacity, "valueEdited", Q_ARG(double, 40.0));
    if (!check(std::abs(editor.retouchControls()->items().at(0).toMap().value(QStringLiteral("opacity")).toDouble() - 0.4) < 1e-6, "the opacity reaches the engine")) return 1;
    if (!check(waitFor([&] { return !editor.busy(); }), "it renders")) return 1;
    editor.undo();
    if (!check(waitFor([&] { return !editor.busy(); }), "an undo renders")) return 1;
    settle();
    if (!check(std::abs(opacity->property("value").toDouble() - 100.0) < 1e-6, "an undo reaches the slider")) return 1;

    // The zone shows on demand, while the tab is open.
    click(zone);
    settle();
    if (!check(editor.retouchControls()->overlay() == 0, "the box shows the zone")) return 1;
    panel->setVisible(false);
    settle();
    if (!check(editor.retouchControls()->overlay() == -1, "leaving the tab hides it")) return 1;
    panel->setVisible(true);
    settle();
    if (!check(editor.retouchControls()->overlay() == 0, "coming back shows it")) return 1;
    click(zone);
    settle();
    if (!check(editor.retouchControls()->overlay() == -1, "the box hides it")) return 1;
    if (!check(waitFor([&] { return !editor.busy(); }), "the preview settles")) return 1;

    // A clone has a source: suggested, and moved through the viewport's handle.
    click(clone);
    settle();
    if (!check(panel->property("selected").toInt() == 1, "a second retouch comes in hand")) return 1;
    if (!check(source->isVisible(), "a clone has a source to move")) return 1;
    if (!check(!source->isEnabled(), "a source cannot be chosen before painting a target")) return 1;
    const QString targetInstruction = panel->property("canvasInstruction").toString();
    if (!check(targetInstruction.startsWith("1."), "clone guidance starts with painting the target")) return 1;
    const QVariant corner(QVariantList{0.2, 0.2});
    QMetaObject::invokeMethod(panel, "applyStroke", Q_ARG(QVariant, corner));
    if (!check(waitFor([&] { return !editor.busy(); }), "its stroke renders")) return 1;
    settle();
    const QVariantMap cloned = editor.retouchControls()->items().at(1).toMap();
    if (!check(cloned.value(QStringLiteral("sourceX")).toDouble() != 0.0 || cloned.value(QStringLiteral("sourceY")).toDouble() != 0.0, "it comes with a source")) return 1;
    if (!check(panel->property("placingSource").toBool() && source->isEnabled(),
               "the first stroke opens source picking automatically")) return 1;
    const QString sourceInstruction = panel->property("canvasInstruction").toString();
    if (!check(sourceInstruction.startsWith("2."), "clone guidance then asks for the source")) return 1;
    const QVariantMap handle = panel->property("currentShape").toMap();
    if (!check(handle.value(QStringLiteral("kind")).toString() == QStringLiteral("point"), "the viewport shows the source's handle")) return 1;
    if (!check(std::abs(handle.value(QStringLiteral("center")).toList().at(0).toDouble() - (0.2 + cloned.value(QStringLiteral("sourceX")).toDouble())) < 1e-6, "at the source")) return 1;
    QQmlComponent overlayComponent(&engine, QUrl::fromLocalFile(QStringLiteral(IPR_QML_DIRECTORY "/MaskOverlay.qml")));
    QScopedPointer<QObject> overlayObject(overlayComponent.create());
    auto *overlay = qobject_cast<QQuickItem *>(overlayObject.data());
    if (!check(overlay != nullptr, "the real source overlay loads")) {
        std::cerr << overlayComponent.errorString().toStdString(); return 1;
    }
    QQuickWindow sourceWindow;
    sourceWindow.resize(600,400);
    overlay->setParentItem(sourceWindow.contentItem());
    overlay->setWidth(600); overlay->setHeight(400);
    overlay->setProperty("imageX",40); overlay->setProperty("imageY",30);
    overlay->setProperty("imageWidth",520); overlay->setProperty("imageHeight",340);
    overlay->setProperty("shape",panel->property("currentShape"));
    if (!check(QObject::connect(overlay,SIGNAL(shapeEdited(QVariant)),panel,SLOT(applyShape(QVariant))),
               "source clicks reach the panel")) return 1;
    sourceWindow.show(); settle();
    mouseClick(sourceWindow,{10,10});
    if (!check(panel->property("placingSource").toBool(), "clicking outside the photo does not choose a source")) return 1;
    mouseClick(sourceWindow,{40+.7*520,30+.6*340});
    if (!check(waitFor([&] { return !editor.busy(); }), "the moved source renders")) return 1;
    settle();
    if (!check(std::abs(editor.retouchControls()->items().at(1).toMap().value(QStringLiteral("sourceX")).toDouble() - 0.5) < 1e-5, "the handle moves the source")) return 1;
    if (!check(!panel->property("placingSource").toBool() &&
               panel->property("currentShape").toMap().value("kind").toString()=="brush" &&
               editor.retouchControls()->items().at(1).toMap().value("strokes").toInt()==1,
               "a click anywhere on the photo applies the source and resumes painting without another stroke")) return 1;
    const QString completedInstruction = panel->property("canvasInstruction").toString();
    if (!check(!completedInstruction.isEmpty() && completedInstruction != targetInstruction &&
               completedInstruction != sourceInstruction, "clone guidance confirms the applied result")) return 1;
    editor.undo();
    if (!check(waitFor([&] { return !editor.busy(); }) &&
               std::abs(editor.retouchControls()->items().at(1).toMap().value("sourceX").toDouble()-cloned.value("sourceX").toDouble())<1e-6,
               "undo restores the suggested source")) return 1;
    editor.redo();
    if (!check(waitFor([&] { return !editor.busy(); }) &&
               std::abs(editor.retouchControls()->items().at(1).toMap().value("sourceX").toDouble()-.5)<1e-5,
               "redo restores the chosen source")) return 1;
    click(source); settle();
    editor.geometryControls()->setValue(QStringLiteral("rotation"),20);
    if (!check(waitFor([&] { return !editor.busy(); }), "rotated source renders")) return 1;
    settle();
    const auto projected = panel->property("currentShape").toMap();
    const auto forward = projected.value(QStringLiteral("frameToCanvas")).toList();
    const auto inverse = projected.value(QStringLiteral("canvasToFrame")).toList();
    if (!check(forward.size()==9 && inverse.size()==9 && std::abs(forward[1].toDouble())>.01,
               "source handle receives the same rotated frame and inverse as the correction")) return 1;
    QVariantMap movedTo;
    movedTo.insert(QStringLiteral("center"), QVariantList{0.7, 0.6});
    QMetaObject::invokeMethod(panel, "applyShape", Q_ARG(QVariant, QVariant(movedTo)));
    if (!check(waitFor([&] { return !editor.busy(); }) &&
               std::abs(editor.retouchControls()->items().at(1).toMap().value("sourceX").toDouble()-.5)<1e-5,
               "source edit remains expressed in the fixed reference frame")) return 1;
    editor.geometryControls()->setValue(QStringLiteral("rotation"),0);
    if (!check(waitFor([&] { return !editor.busy(); }), "reset geometry after source test")) return 1;
    click(source); click(paintTarget);
    settle();
    if (!check(!panel->property("placingSource").toBool(), "painting can be resumed explicitly")) return 1;
    click(finish); settle();
    if (!check(panel->property("selected").toInt()==-1 && !details->isVisible() && editor.retouchControls()->items().size()==2,
               "finishing releases the viewport without deleting the correction")) return 1;

    // A retouch can be hidden, chosen and removed from its row.
    click(named(panel, QStringLiteral("retouchSelect_0")));
    settle();
    if (!check(panel->property("selected").toInt() == 0, "a row selects its retouch")) return 1;
    click(named(panel, QStringLiteral("retouchVisible_0")));
    if (!check(!editor.retouchControls()->items().at(0).toMap().value(QStringLiteral("visible")).toBool(), "a row's box hides it")) return 1;
    if (!check(waitFor([&] { return !editor.busy(); }), "it renders")) return 1;
    settle();
    if (!check(qRed(provider.image().pixel(provider.image().width() / 2, provider.image().height() / 2)) > 200, "and the spot is back")) return 1;

    click(named(panel, QStringLiteral("retouchRemove_1")));
    settle();
    if (!check(editor.retouchControls()->items().size() == 1 && panel->property("selected").toInt() == 0, "a removal falls back on what exists")) return 1;
    click(named(panel, QStringLiteral("retouchRemove_0")));
    settle();
    if (!check(editor.retouchControls()->items().isEmpty() && !details->isVisible(), "nothing left, nothing in hand")) return 1;
    if (!check(waitFor([&] { return !editor.busy(); }), "the preview settles at the end")) return 1;

    click(heal); settle();
    QMetaObject::invokeMethod(panel, "applyStroke", Q_ARG(QVariant, centre));
    if (!check(waitFor([&] { return !editor.busy(); }) && panel->property("placingSource").toBool(),
               "the corrector offers the same guided source workflow")) return 1;
    click(finish); settle();
    if (!check(!panel->property("placingSource").toBool() && editor.retouchControls()->items().size()==1,
               "finishing source picking keeps the suggested correction")) return 1;

    // Choosing an object (B6) without the detection model: refused, and the panel says why.
    auto *fromObject = named(panel, QStringLiteral("retouchObject_remove"));
    auto *objectBox = named(panel, QStringLiteral("retouchObjectSelection"));
    auto *objectHint = named(panel, QStringLiteral("retouchObjectHint"));
    if (!check(fromObject && objectBox && objectHint && fromObject->isEnabled(), "the panel offers a retouch from an object")) return 1;
    click(fromObject); settle();
    if (!check(!panel->property("objectPicking").toBool() && objectBox->isVisible() &&
               objectHint->property("text").toString().contains(QStringLiteral("préférences")) &&
               editor.retouchControls()->items().size() == 1, "without the model, a retouch from an object is refused with the reason")) return 1;
    click(named(panel, QStringLiteral("retouchObjectCancel"))); settle();
    if (!check(!objectBox->isVisible(), "the reason can be dismissed")) return 1;

    // The viewport's clicks on an object: kept with the left button, excluded with the right
    // one or with Alt, nothing outside the photo.
    QQmlComponent pickerComponent(&engine);
    pickerComponent.setData(QByteArrayLiteral("import QtQuick\n"
        "import \"file:///") + QByteArray(IPR_QML_DIRECTORY) + QByteArrayLiteral("\"\n"
        "MaskOverlay {\n"
        "    property var received: []\n"
        "    onObjectClicked: (x, y, positive) => received = received.concat([[x, y, positive]])\n"
        "}\n"), QUrl());
    QScopedPointer<QObject> pickerObject(pickerComponent.create());
    auto *picker = qobject_cast<QQuickItem *>(pickerObject.data());
    if (!check(picker != nullptr, "the overlay loads for object clicks")) {
        std::cerr << pickerComponent.errorString().toStdString(); return 1;
    }
    QQuickWindow pickerWindow;
    pickerWindow.resize(600, 400);
    picker->setParentItem(pickerWindow.contentItem());
    picker->setWidth(600); picker->setHeight(400);
    picker->setProperty("imageX", 40); picker->setProperty("imageY", 30);
    picker->setProperty("imageWidth", 520); picker->setProperty("imageHeight", 340);
    QVariantMap clickShape;
    clickShape.insert(QStringLiteral("kind"), QStringLiteral("objectClick"));
    clickShape.insert(QStringLiteral("clicks"), QVariantList{QVariantList{0.5, 0.5, true}});
    picker->setProperty("shape", clickShape);
    pickerWindow.show(); settle();
    mouseClick(pickerWindow, {40 + 0.25 * 520, 30 + 0.5 * 340});
    mouseClick(pickerWindow, {40 + 0.75 * 520, 30 + 0.5 * 340}, Qt::RightButton);
    mouseClick(pickerWindow, {40 + 0.5 * 520, 30 + 0.25 * 340}, Qt::LeftButton, Qt::AltModifier);
    mouseClick(pickerWindow, {10, 10});
    const QVariantList received = picker->property("received").toList();
    const auto clickAt = [&](int i) { return received.value(i).toList(); };
    if (!check(received.size() == 3, "three clicks on the photo, none outside it")) return 1;
    if (!check(std::abs(clickAt(0).value(0).toDouble() - 0.25) < 1e-3 && std::abs(clickAt(0).value(1).toDouble() - 0.5) < 1e-3 &&
               clickAt(0).value(2).toBool(), "a left click keeps, on the normalized canvas")) return 1;
    if (!check(!clickAt(1).value(2).toBool() && !clickAt(2).value(2).toBool(), "a right or Alt click excludes")) return 1;

    // A much larger photo keeps the brush's share: the slider, still on the previous photo's
    // range, must not clamp it, and shows it once it has the new range (#96).
    {
        auto *size = named(panel, QStringLiteral("retouchBrushSize"));
        const double brush = panel->property("brushSize").toDouble();
        const double previousMaximum = size ? size->property("maximumValue").toDouble() : 0;
        if (!check(size && brush * 2 * 2800 > previousMaximum, "the brush is beyond the previous photo's range")) return 1;
        QImage larger(2800, 16, QImage::Format_RGB32);
        larger.fill(qRgb(100, 120, 80));
        const QString largerPhoto = QDir(folder.path()).filePath(QStringLiteral("larger.png"));
        if (!check(larger.save(largerPhoto), "a larger photo is written")) return 1;
        editor.loadImage(QUrl::fromLocalFile(largerPhoto));
        if (!check(waitFor([&] { return !editor.busy() && panel->property("photoLongSide").toDouble() == 2800; }),
                   "the larger photo loads")) return 1;
        settle();
        if (!check(panel->property("brushSize").toDouble() == brush, "a new photo keeps the brush")) return 1;
        if (!check(std::abs(size->property("maximumValue").toDouble() - std::round(0.4 * 2800)) < 1e-9
                   && std::abs(size->property("value").toDouble() - brush * 2 * 2800) < 1e-6,
                   "and shows it in the new photo's pixels")) return 1;
    }
    if (!check(bindingLoops.count() == 0, "the panel has no binding loop")) return 1;

    std::cout << "retouch panel: ok\n";
    return 0;
}
