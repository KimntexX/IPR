// The presets in the interface (#50), on a real editor and library: the panel's list and its search,
// the creation dialog, Édition > Préréglages… and the context menu's submenu by category. A preset
// reaches the photo only when one is chosen.
#include "BuiltinPresets.h"
#include "PresetLibrary.h"
#include "UiPreferences.h"
#include "controlled_memory.h"
#include "imageeditor.h"
#include "imageprovider.h"

#include <QDir>
#include <QEventLoop>
#include <QFileInfo>
#include <QGuiApplication>
#include <QImage>
#include <QQmlComponent>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QTemporaryDir>
#include <QTimer>

#include <functional>
#include <iostream>
#include <memory>

namespace {

bool check(bool condition, const char *message)
{
    if (!condition)
        std::cerr << "FAILED: " << message << '\n';
    return condition;
}

bool waitFor(const std::function<bool()> &done, int milliseconds = 20000)
{
    QEventLoop loop;
    QTimer poll;
    QObject::connect(&poll, &QTimer::timeout, &loop, [&] { if (done()) loop.quit(); });
    QTimer::singleShot(milliseconds, &loop, &QEventLoop::quit);
    poll.start(10);
    if (!done()) loop.exec();
    return done();
}

QStringList qmlErrors;
void collect(QtMsgType type, const QMessageLogContext &, const QString &message)
{
    if (type != QtDebugMsg && type != QtInfoMsg &&
        (message.contains(QStringLiteral(".qml")) || message.contains(QStringLiteral("TypeError")) ||
         message.contains(QStringLiteral("binding loop"))))
        qmlErrors.append(message);
    std::cerr << message.toStdString() << '\n';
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

const char *const Window = R"(
import QtQuick
import QtQuick.Controls.Basic
ApplicationWindow {
    id: window
    width: 1000; height: 800; visible: true
    property string photoKey: ""
    property alias picker: picker
    property alias creator: creator
    property alias manager: manager
    property alias menu: menu
    ApplicationActions { id: actions; editor: imageEditor; settings: QtObject {} }
    PresetPicker {
        id: picker
        x: 20; y: 20; width: 280
        editor: imageEditor
        library: presetLibrary
        onCreateRequested: creator.open()
    }
    PresetCreateDialog { id: creator; editor: imageEditor; library: presetLibrary; preferences: uiPreferences }
    PresetsDialog {
        id: manager; editor: imageEditor; library: presetLibrary; preferences: uiPreferences
        onCreateRequested: creator.open()
    }
    PhotoContextMenu {
        id: menu
        actions: actions
        editor: imageEditor
        presets: presetLibrary
        targetUrl: "file:///" + window.photoKey
        targetKey: window.photoKey
        currentImageKey: window.photoKey
        onPresetCreateRequested: creator.open()
    }
}
)";

} // namespace

int main(int argc, char **argv)
{
    QGuiApplication app(argc, argv);
    qInstallMessageHandler(collect);
    QTemporaryDir folder;
    QImage image(64, 48, QImage::Format_RGBA8888);
    image.fill(QColor(120, 100, 80));
    const QString photo = QDir(folder.path()).filePath(QStringLiteral("photo.png"));
    if (!check(folder.isValid() && image.save(photo, "PNG"), "photo written")) return 1;

    UiPreferences preferences(folder.filePath(QStringLiteral("ipr-ui.ini")));
    PresetLibrary library(folder.filePath(QStringLiteral("presets")));
    ImageProvider provider;
    ImageEditor editor(&provider, nullptr, nullptr, controlledMemory);
    editor.setPresetLibrary(&library);
    QQmlEngine engine;
    engine.rootContext()->setContextProperty(QStringLiteral("uiPreferences"), &preferences);
    engine.rootContext()->setContextProperty(QStringLiteral("presetLibrary"), &library);
    engine.rootContext()->setContextProperty(QStringLiteral("imageEditor"), &editor);
    QQmlComponent component(&engine);
    component.setData(Window, QUrl::fromLocalFile(QStringLiteral(IPR_QML_DIRECTORY "/PresetsTest.qml")));
    std::unique_ptr<QObject> window(component.create());
    if (!window) {
        std::cerr << component.errorString().toStdString() << '\n';
        return 1;
    }
    auto *quickWindow = qobject_cast<QQuickWindow *>(window.get());
    QObject *picker = window->property("picker").value<QObject *>();
    QObject *creator = window->property("creator").value<QObject *>();
    QObject *manager = window->property("manager").value<QObject *>();
    QObject *menu = window->property("menu").value<QObject *>();
    if (!check(quickWindow && picker && creator && manager && menu, "the window and its parts")) return 1;
    QObject missing;
    const auto find = [&](const char *name) {
        QQuickItem *top = quickWindow->contentItem()->parentItem() ? quickWindow->contentItem()->parentItem()
                                                                   : quickWindow->contentItem();
        QObject *item = shownItem(top, QString::fromUtf8(name));
        if (!item)
            for (QObject *part : {picker, creator, manager, menu})
                if (QObject *found = part->findChild<QObject *>(QString::fromUtf8(name))) return found;
        return item ? item : &missing;
    };
    const auto settle = [quickWindow] {
        for (int round = 0; round < 5; ++round) QCoreApplication::processEvents();
        quickWindow->grabWindow();
        QCoreApplication::processEvents();
    };

    if (!check(!picker->property("enabled").toBool(), "without a photo, the presets are not offered")) return 1;
    editor.loadImage(QUrl::fromLocalFile(photo));
    if (!check(waitFor([&] { return editor.hasImage() && !editor.busy(); }), "photo opened")) return 1;
    window->setProperty("photoKey", QFileInfo(photo).canonicalFilePath());
    settle();
    if (!check(picker->property("enabled").toBool(), "with a photo, the presets are offered")) return 1;

    // The panel's list: every preset, by category; the search keeps the black and white ones.
    QMetaObject::invokeMethod(picker, "clicked");
    settle();
    QObject *list = find("presetPickerList");
    const int builtIns = int(BuiltinPresets::all().size());
    if (!check(find("presetPickerPopup")->property("visible").toBool() && list->property("count").toInt() == builtIns,
               "the panel's list shows every preset")) return 1;
    find("presetSearchField")->setProperty("text", QStringLiteral("NOIR"));
    settle();
    if (!check(list->property("count").toInt() == 4, "the search keeps the presets it names")) return 1;
    QMetaObject::invokeMethod(find("presetPickerEntry0"), "clicked");
    settle();
    if (!check(editor.adjustmentValue(QStringLiteral("grayscale")) > 0 && !find("presetPickerPopup")->property("visible").toBool(),
               "a preset chosen in the list reaches the photo, and the list closes")) return 1;

    // Created from the photo: the white balance offered unchecked; a name taken twice is refused.
    editor.setAdjustment(QStringLiteral("contrast"), 33);
    QMetaObject::invokeMethod(creator, "open");
    settle();
    const QStringList chosen = creator->property("chosen").toStringList();
    if (!check(creator->property("visible").toBool() && !chosen.contains(QStringLiteral("whiteBalance")) &&
               chosen.contains(QStringLiteral("light")) && !find("presetCreateConfirm")->property("enabled").toBool(),
               "the creation opens with every group but the white balance, and no name")) return 1;
    find("presetNameField")->setProperty("text", QStringLiteral("Concert"));
    settle();
    QMetaObject::invokeMethod(find("presetCreateConfirm"), "clicked");
    settle();
    if (!check(!creator->property("visible").toBool() && library.presets().size() == builtIns + 1 &&
               library.presets().last().toMap().value(QStringLiteral("name")).toString() == QStringLiteral("Concert"),
               "« Créer » adds the preset and closes")) return 1;
    QMetaObject::invokeMethod(creator, "open");
    settle();
    find("presetNameField")->setProperty("text", QStringLiteral("Concert"));
    settle();
    QMetaObject::invokeMethod(find("presetCreateConfirm"), "clicked");
    settle();
    if (!check(creator->property("visible").toBool() && !creator->property("error").toString().isEmpty() &&
               library.presets().size() == builtIns + 1, "the same name is refused, said in the dialog")) return 1;
    QMetaObject::invokeMethod(creator, "close");
    settle();

    // Édition > Préréglages… : the user's preset renamed, then removed; IPR's cannot be removed.
    QMetaObject::invokeMethod(manager, "open");
    settle();
    if (!check(manager->property("visible").toBool() && !find("presetRemoveButton")->property("enabled").toBool(),
               "the manager opens on IPR's first preset, which cannot be removed")) return 1;
    const QString own = library.presets().last().toMap().value(QStringLiteral("id")).toString();
    manager->setProperty("currentId", own);
    settle();
    find("presetRenameField")->setProperty("text", QStringLiteral("Concert en salle"));
    settle();
    QMetaObject::invokeMethod(find("presetRenameButton"), "clicked");
    settle();
    if (!check(library.preset(own)->name == QStringLiteral("Concert en salle"), "a preset of the user's is renamed")) return 1;

    // The context menu: one submenu per category, whose entry applies its preset to the photo.
    const int categories = library.categories().size();
    QMetaObject::invokeMethod(menu, "popup");
    settle();
    QObject *presetMenu = find("contextPresetMenu");
    if (!check(presetMenu != &missing && presetMenu->property("count").toInt() == categories + 2,
               "the context menu lists a submenu per category, then the creation")) return 1;
    QMetaObject::invokeMethod(menu, "close");
    editor.setAdjustment(QStringLiteral("contrast"), 0);
    QObject *entry = find("contextPreset_" + own.toUtf8());
    if (!check(entry != &missing, "the user's preset is in the context menu")) return 1;
    QMetaObject::invokeMethod(entry, "triggered");
    settle();
    if (!check(editor.adjustmentValue(QStringLiteral("contrast")) == 33, "its entry applies the preset to the photo")) return 1;

    QMetaObject::invokeMethod(manager, "open");
    manager->setProperty("currentId", own);
    settle();
    QMetaObject::invokeMethod(find("presetRemoveButton"), "clicked");
    settle();
    if (!check(!library.preset(own) && library.presets().size() == builtIns, "a preset of the user's is removed")) return 1;
    if (!check(qmlErrors.isEmpty(), "no QML error")) return 1;
    std::cout << "presets qml: ok\n";
    return 0;
}
