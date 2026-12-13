#include "SignatureLibrary.h"
#include "UiPreferences.h"

#include <QFontDatabase>
#include <QGuiApplication>
#include <QJSValue>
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
// made of QML: a signature made, named, written and chosen for every export, then added to photos.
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
    SignatureDialog { id: manager; library: signatureLibrary; width: 760 }
    SignatureApplyDialog { id: apply; library: signatureLibrary; editor: window.fake }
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
    QObject missing;
    const auto find = [&](const char *name) {
        QObject *item = shownItem(qobject_cast<QQuickWindow *>(window.get())->contentItem(), QString::fromUtf8(name));
        if (!item) {   // a popup's items live in the overlay
            for (QObject *popup : {manager, apply})
                if (QObject *found = popup->findChild<QObject *>(QString::fromUtf8(name))) return found;
        }
        return item ? item : &missing;
    };
    const auto settle = [] { for (int round = 0; round < 5; ++round) QCoreApplication::processEvents(); };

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
    QObject *size = find("signatureSizeSlider");
    size->setProperty("value", 6.5);
    QMetaObject::invokeMethod(size, "moved");
    settle();
    const QVariantMap stored = library.signature(id);
    if (!check(stored.value(QStringLiteral("text")).toString() == QStringLiteral("© Test ")
                   && std::abs(stored.value(QStringLiteral("size")).toDouble() - 6.5) < 1e-6,
               "the text and the size reach the library as typed")) return 1;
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
    QMetaObject::invokeMethod(find("removeSignatureButton"), "clicked");
    settle();
    if (!check(library.signatures().isEmpty() && !library.automaticStyle(), "« Supprimer » removes it")) return 1;
    if (!check(qmlErrors.isEmpty(), "no QML error")) return 1;
    std::cout << "signature QML tests passed\n";
    return 0;
}
