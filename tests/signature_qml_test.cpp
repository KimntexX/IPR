#include "SignatureLibrary.h"
#include "UiPreferences.h"

#include <QFontDatabase>
#include <QGuiApplication>
#include <QJSValue>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QQmlComponent>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QTemporaryDir>

#include <cmath>
#include <iostream>
#include <memory>

// Édition > Signatures… and « Ajouter la signature… » on a real signature library and an editor
// made of QML: a signature made, chosen in the list, named with the keyboard, written and chosen for
// every export, then added to photos, and opened again from « Modifier… ».
namespace {

bool check(bool condition, const char *message)
{
    if (!condition)
        std::cerr << "FAILED: " << message << '\n';
    return condition;
}

QObject *shownItem(QQuickItem *from, const QString &name)
{
    if (!from || from->objectName() == name)
        return from;
    for (QQuickItem *child : from->childItems())
        if (QObject *found = shownItem(child, name))
            return found;
    return nullptr;
}

// A QML error (a binding on an undefined value, a wrong type) fails the test.
QVariant plain(QVariant value)
{
    if (value.metaType() == QMetaType::fromType<QJSValue>())
        return value.value<QJSValue>().toVariant();
    return value;
}

// A press and a release in the middle of a shown item. False when there is nothing to click: an
// item missing, hidden or not laid out yet.
bool click(QQuickWindow *window, QObject *target)
{
    auto *item = qobject_cast<QQuickItem *>(target);
    if (!window || !item || !item->isVisible() || item->width() <= 0 || item->height() <= 0) {
        std::cerr << "nothing to click: " << (target ? target->objectName().toStdString() : "null") << '\n';
        return false;
    }
    const QPointF at = item->mapToScene(QPointF(item->width() / 2, item->height() / 2));
    const QPointF global = window->mapToGlobal(at.toPoint());
    // As a hand would: the release later than the press, the events in between delivered (Qt 6.8
    // loses a release sent at the press's own time).
    static quint64 clock = 1000;
    QMouseEvent press(QEvent::MouseButtonPress, at, global, Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
    press.setTimestamp(clock += 100);
    QCoreApplication::sendEvent(window, &press);
    QCoreApplication::processEvents();
    QMouseEvent release(QEvent::MouseButtonRelease, at, global, Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
    release.setTimestamp(clock += 100);
    QCoreApplication::sendEvent(window, &release);
    QCoreApplication::processEvents();
    return true;
}

void type(QQuickWindow *window, const QString &text)
{
    for (const QChar character : text) {
        QKeyEvent press(QEvent::KeyPress, Qt::Key_unknown, Qt::NoModifier, QString(character));
        QKeyEvent release(QEvent::KeyRelease, Qt::Key_unknown, Qt::NoModifier, QString(character));
        QCoreApplication::sendEvent(window, &press);
        QCoreApplication::sendEvent(window, &release);
    }
}

QStringList qmlErrors;
void collect(QtMsgType type, const QMessageLogContext &, const QString &message)
{
    if (type != QtDebugMsg && type != QtInfoMsg && (message.contains(QStringLiteral(".qml")) ||
                                                    message.contains(QStringLiteral("TypeError"))))
        qmlErrors.append(message);
    std::cerr << message.toStdString() << '\n';
}

const char *const Window = R"(
import QtQuick
import QtQuick.Controls.Basic
ApplicationWindow {
    id: window
    width: 1100; height: 900; visible: true
    property QtObject fake: QtObject {
        id: fakeEditor
        property var files: []
        property var style: ({})
        function applySignature(files, style) { fakeEditor.files = files; fakeEditor.style = style }
    }
    property alias manager: manager
    property alias apply: apply
    SignatureDialog { id: manager; library: signatureLibrary; preferences: uiPreferences }
    SignatureApplyDialog {
        id: apply; library: signatureLibrary; editor: window.fake; preferences: uiPreferences
        onManageRequested: (id) => manager.openOn(id)
    }
}
)";

} // namespace

int main(int argc, char **argv)
{
    QGuiApplication app(argc, argv);
    if (const QString font = qEnvironmentVariable("IPR_TEST_FONT"); !font.isEmpty())
        app.setFont(QFont(QFontDatabase::applicationFontFamilies(QFontDatabase::addApplicationFont(font)).value(0)));
    qInstallMessageHandler(collect);
    QTemporaryDir folder;
    UiPreferences preferences(folder.filePath(QStringLiteral("ipr-ui.ini")));
    SignatureLibrary library(folder.filePath(QStringLiteral("signatures.json")));
    QQmlEngine engine;
    engine.rootContext()->setContextProperty(QStringLiteral("uiPreferences"), &preferences);
    engine.rootContext()->setContextProperty(QStringLiteral("signatureLibrary"), &library);
    QQmlComponent component(&engine);
    component.setData(Window, QUrl::fromLocalFile(QStringLiteral(IPR_QML_DIRECTORY "/SignatureTest.qml")));
    std::unique_ptr<QObject> window(component.create());
    if (!window) {
        std::cerr << component.errorString().toStdString() << '\n';
        return 1;
    }
    QObject *manager = window->property("manager").value<QObject *>();
    QObject *apply = window->property("apply").value<QObject *>();
    QObject *editor = window->property("fake").value<QObject *>();
    if (!check(manager && apply && editor, "both windows")) return 1;
    auto *quickWindow = qobject_cast<QQuickWindow *>(window.get());
    if (!check(quickWindow && quickWindow->contentItem(), "a Quick window")) return 1;
    QObject missing;
    // Searched in what is shown, the popups' overlay included: a list's rows are not always children
    // of their view as objects (Qt 6.8), only as items.
    const auto find = [&](const char *name) {
        QQuickItem *top = quickWindow->contentItem()->parentItem() ? quickWindow->contentItem()->parentItem()
                                                                   : quickWindow->contentItem();
        QObject *item = shownItem(top, QString::fromUtf8(name));
        if (!item) {
            for (QObject *popup : {manager, apply})
                if (QObject *found = popup->findChild<QObject *>(QString::fromUtf8(name))) return found;
        }
        return item ? item : &missing;
    };
    // Events, then a frame drawn: it lays out what changed, as the screen would before a click.
    const auto settle = [quickWindow] {
        for (int round = 0; round < 5; ++round) QCoreApplication::processEvents();
        quickWindow->grabWindow();
        QCoreApplication::processEvents();
    };

    QMetaObject::invokeMethod(manager, "open");
    settle();
    if (!check(manager->property("visible").toBool() && !find("signatureForm")->property("enabled").toBool(),
               "an empty library opens with nothing to edit")) return 1;
    QMetaObject::invokeMethod(find("newSignatureButton"), "clicked");
    settle();
    const QString id = manager->property("currentId").toString();
    if (!check(!id.isEmpty() && library.signatures().size() == 1 && find("signatureForm")->property("enabled").toBool(),
               "« Nouvelle » makes a signature and selects it")) return 1;
    if (!check(find("signatureNameField")->property("text").toString() == QStringLiteral("Signature"),
               "the form shows the new signature's name")) return 1;

    QObject *text = find("signatureTextField");
    text->setProperty("text", QStringLiteral("© Test "));
    QMetaObject::invokeMethod(text, "textEdited");
    find("signatureSizeSlider")->setProperty("value", 6.5);
    settle();
    const QVariantMap stored = library.signature(id);
    if (!check(stored.value(QStringLiteral("text")).toString() == QStringLiteral("© Test ")
                   && std::abs(stored.value(QStringLiteral("size")).toDouble() - 6.5) < 1e-6,
               "the text and the size reach the library as typed")) return 1;

    // A second one, then the first chosen again in the list: the form and its sliders follow it, and
    // the name typed with the keyboard is the first one's.
    QMetaObject::invokeMethod(find("newSignatureButton"), "clicked");
    settle();
    const QString second = manager->property("currentId").toString();
    if (!check(second != id && std::abs(find("signatureSizeSlider")->property("value").toDouble() - 3.0) < 1e-6,
               "a new signature shows its own size")) return 1;
    if (!check(click(quickWindow, find("signatureEntry0")), "the first signature of the list can be clicked")) return 1;
    settle();
    if (!check(manager->property("currentId").toString() == id
                   && std::abs(find("signatureSizeSlider")->property("value").toDouble() - 6.5) < 1e-6,
               "a click in the list opens that signature in the form")) return 1;
    if (!check(std::abs(library.signature(second).value(QStringLiteral("size")).toDouble() - 3.0) < 1e-6,
               "showing a signature changes no other")) return 1;
    QObject *name = find("signatureNameField");
    if (!check(click(quickWindow, name), "the name field can be clicked")) return 1;
    settle();
    {   // to the end of the name, as a user would
        QKeyEvent end(QEvent::KeyPress, Qt::Key_End, Qt::NoModifier);
        QCoreApplication::sendEvent(quickWindow, &end);
    }
    type(quickWindow, QStringLiteral(" Club"));
    settle();
    // « Autre… » : a code typed, then a click in the square, then « Choisir ».
    QMetaObject::invokeMethod(find("otherColorButton"), "clicked");
    settle();
    QObject *picker = manager->findChild<QObject *>(QStringLiteral("colorPickerDialog"));
    if (!check(picker && picker->property("visible").toBool(), "« Autre… » opens the colour window")) return 1;
    QObject *hex = picker->findChild<QObject *>(QStringLiteral("colorHexField"));
    hex->setProperty("text", QStringLiteral("#3366cc"));
    QMetaObject::invokeMethod(hex, "textEdited");
    QMetaObject::invokeMethod(picker->findChild<QObject *>(QStringLiteral("acceptColorButton")), "clicked");
    settle();
    if (!check(!picker->property("visible").toBool()
                   && library.signature(id).value(QStringLiteral("color")).toString() == QStringLiteral("#3366cc"),
               "the code typed becomes the signature's colour")) return 1;
    QMetaObject::invokeMethod(find("otherColorButton"), "clicked");
    settle();
    if (!check(click(quickWindow, picker->findChild<QObject *>(QStringLiteral("colorSquare"))),
               "the colour square can be clicked")) return 1;
    settle();
    const QColor picked = picker->property("chosen").value<QColor>();
    if (!check(std::abs(picked.hsvSaturationF() - 0.5) < 0.02 && std::abs(picked.valueF() - 0.5) < 0.02,
               "a click in the square picks its saturation and brightness")) return 1;
    QMetaObject::invokeMethod(picker, "reject");
    settle();
    if (!check(library.signature(id).value(QStringLiteral("color")).toString() == QStringLiteral("#3366cc"),
               "« Annuler » keeps the colour")) return 1;
    if (!check(library.signature(id).value(QStringLiteral("name")).toString() == QStringLiteral("Signature Club")
                   && library.signature(second).value(QStringLiteral("name")).toString() != QStringLiteral("Signature Club"),
               "the name typed renames the signature chosen")) return 1;
    if (!check(find("signaturePreview")->property("visible").toBool(), "the preview shows the signature")) return 1;

    QObject *automatic = find("automaticSignatureBox");
    automatic->setProperty("checked", true);
    QMetaObject::invokeMethod(automatic, "toggled");
    settle();
    if (!check(library.automatic() && library.automaticStyle()
                   && library.automaticStyle()->text == QStringLiteral("© Test "),
               "the box signs every export with the chosen signature")) return 1;
    QMetaObject::invokeMethod(manager, "close");
    settle();

    QMetaObject::invokeMethod(apply, "openFor", Q_ARG(QVariant, QVariant(QStringList{
        QStringLiteral("file:///a.png"), QStringLiteral("C:/photos/b.png")})));
    settle();
    if (!check(apply->property("visible").toBool() && find("signatureChoice")->property("currentIndex").toInt() == 0,
               "the default signature is offered")) return 1;
    // « Modifier… » opens the manager on the signature chosen, then the photos are still to sign.
    find("signatureChoice")->setProperty("currentIndex", 1);
    QMetaObject::invokeMethod(find("editChosenSignatureButton"), "clicked");
    settle();
    if (!check(!apply->property("visible").toBool() && manager->property("visible").toBool()
                   && manager->property("currentId").toString() == second,
               "« Modifier… » opens the chosen signature in the manager")) return 1;
    QMetaObject::invokeMethod(manager, "close");
    QMetaObject::invokeMethod(apply, "openFor", Q_ARG(QVariant, QVariant(QStringList{
        QStringLiteral("file:///a.png"), QStringLiteral("C:/photos/b.png")})));
    settle();
    QMetaObject::invokeMethod(find("applySignatureButton"), "clicked");
    settle();
    const QVariantList files = plain(editor->property("files")).toList();
    const QVariantMap style = plain(editor->property("style")).toMap();
    if (!check(files.size() == 2 && !apply->property("visible").toBool(), "« Ajouter » signs the photos and closes"))
        return 1;
    if (!check(style.value(QStringLiteral("text")).toString() == QStringLiteral("© Test "),
               "with the chosen signature's style")) return 1;

    QMetaObject::invokeMethod(manager, "open");
    settle();
    for (int round = 0; round < 2; ++round) {
        QMetaObject::invokeMethod(find("removeSignatureButton"), "clicked");
        settle();
    }
    if (!check(library.signatures().isEmpty() && !library.automaticStyle(), "« Supprimer » removes them")) return 1;
    if (!check(qmlErrors.isEmpty(), "no QML error")) return 1;
    std::cout << "signature QML tests passed\n";
    return 0;
}
