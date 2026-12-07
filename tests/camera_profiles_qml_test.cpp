#include "UiPreferences.h"

#include <QFontDatabase>
#include <QGuiApplication>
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

// The profile list and its window on an editor made of QML: short names, hidden profiles, "Autre…",
// and what each button asks of the editor.
namespace {

bool check(bool condition, const char *message)
{
    if (!condition)
        std::cerr << "FAILED: " << message << '\n';
    return condition;
}

// Through the items shown: those of a Repeater are not children of its object.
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
    property QtObject fake: QtObject {
        property var cameraProfiles: [
            { name: "Automatique", path: "" },
            { name: "Mien", path: "own.dcp", origin: "own", style: true },
            { name: "IPR Neutral", path: "neutral.dcp", origin: "ipr", style: true },
            { name: "Camera Landscape", path: "landscape.dcp", origin: "adobe", style: false }
        ]
        property string selectedCameraProfile: "neutral.dcp"
        property bool rawImage: true
        property bool busy: false
        property bool automaticWhiteBalance: false
        property string rawDevelopmentStatus: ""
        property bool rawProfileFastPathAvailable: false
        property string asked: ""
        property string refusal: ""
        function setAutomaticWhiteBalance(on) {}
        function setCameraProfile(path) { asked = "use " + path; selectedCameraProfile = path }
        function removeCameraProfile(path) { asked = "remove " + path; return true }
        function createCameraProfile(style, name, contrast, saturation) {
            asked = ["create", style, name, contrast, saturation].join(" "); return refusal
        }
        function importCameraProfile(file) { return refusal }
    }
    property alias module: module
    RawDevelopmentModule { id: module; width: 320; editor: window.fake; preferences: uiPreferences }
}
)";

} // namespace

int main(int argc, char **argv)
{
    QGuiApplication app(argc, argv);
    if (const QString font = qEnvironmentVariable("IPR_TEST_FONT"); !font.isEmpty())   // the offscreen platform has none of its own
        app.setFont(QFont(QFontDatabase::applicationFontFamilies(QFontDatabase::addApplicationFont(font)).value(0)));
    QTemporaryDir folder;
    UiPreferences preferences(folder.filePath(QStringLiteral("ipr-ui.ini")));
    QQmlEngine engine;
    engine.rootContext()->setContextProperty(QStringLiteral("uiPreferences"), &preferences);
    QQmlComponent component(&engine);
    component.setData(Window, QUrl::fromLocalFile(QStringLiteral(IPR_QML_DIRECTORY "/CameraProfilesTest.qml")));
    std::unique_ptr<QObject> window(component.create());
    if (!window) {
        std::cerr << component.errorString().toStdString() << '\n';
        return 1;
    }
    QObject *editor = window->property("fake").value<QObject *>();
    QObject *list = window->findChild<QObject *>(QStringLiteral("cameraProfileSelector"));
    QObject *dialog = window->findChild<QObject *>(QStringLiteral("cameraProfilesDialog"));
    if (!check(editor && list && dialog, "the list and its window")) return 1;
    // A missing item is an empty object: the checks fail on it, nothing crashes.
    QObject missing;
    const auto find = [&](const char *name) {
        QObject *item = shownItem(qobject_cast<QQuickWindow *>(window.get())->contentItem(), QString::fromUtf8(name));
        return item ? item : &missing;
    };
    const auto shown = [&](const char *name) { return find(name)->property("visible").toBool(); };
    const auto asked = [&] { return editor->property("asked").toString(); };

    if (!check(list->property("count").toInt() == 5 && list->property("currentIndex").toInt() == 2 &&
               list->property("displayText").toString() == QLatin1String("IPR Neutral"), "every profile, then Autre…")) return 1;
    list->setProperty("currentIndex", 4);
    QMetaObject::invokeMethod(list, "activated", Q_ARG(int, 4));
    QCoreApplication::processEvents();
    if (!check(dialog->property("visible").toBool() && list->property("currentIndex").toInt() == 2 && asked().isEmpty(),
               "Autre… opens the window and leaves the photo's profile")) return 1;
    {   // Moved by its title, and never out of the window.
        auto *quick = qobject_cast<QQuickWindow *>(window.get());
        const auto drag = [&](QPointF by) {
            auto *title = qobject_cast<QQuickItem *>(find("cameraProfilesTitle"));
            if (!title) return;
            const QPointF from = title->mapToScene({40, 20});
            const auto send = [&](QEvent::Type type, QPointF at, Qt::MouseButton button, Qt::MouseButtons buttons) {
                QMouseEvent event(type, at, quick->mapToGlobal(at), button, buttons, Qt::NoModifier);
                QCoreApplication::sendEvent(quick, &event);
                QCoreApplication::processEvents();
            };
            send(QEvent::MouseButtonPress, from, Qt::LeftButton, Qt::LeftButton);
            for (int step = 1; step <= 10; ++step)
                send(QEvent::MouseMove, from + by * step / 10.0, Qt::NoButton, Qt::LeftButton);
            send(QEvent::MouseButtonRelease, from + by, Qt::LeftButton, Qt::NoButton);
        };
        const auto place = [&] { return QPointF(dialog->property("x").toDouble(), dialog->property("y").toDouble()); };
        const QPointF first = place();
        drag({300, 30});
        const QPointF moved = place();
        if (!check(first.x() == 20 && std::abs(moved.x() - 320) < 1 && std::abs(moved.y() - first.y() - 30) < 1, "the window follows its title")) {
            std::cerr << moved.x() << ' ' << moved.y() << ' ' << first.y() << std::endl;
            return 1;
        }
        drag({2000, 2000});
        if (!check(place() == QPointF(1000 - dialog->property("width").toDouble(), 800 - dialog->property("height").toDouble()), "it stays whole in sight")) return 1;
        QMetaObject::invokeMethod(dialog, "close");
        QCoreApplication::processEvents();
        const QPointF left = place();
        QMetaObject::invokeMethod(dialog, "open");
        QCoreApplication::processEvents();
        if (!check(place() == left, "it opens again where it was left")) return 1;
    }
    list->setProperty("currentIndex", 3);
    QMetaObject::invokeMethod(list, "activated", Q_ARG(int, 3));
    if (!check(asked() == QLatin1String("use landscape.dcp") && list->property("currentIndex").toInt() == 3, "a profile of the list is applied")) return 1;

    // Hidden, but still in the list of the photo that uses it.
    QMetaObject::invokeMethod(find("profileShown_Camera Landscape"), "click");
    QCoreApplication::processEvents();
    if (!check(preferences.hiddenProfiles() == QStringList{QStringLiteral("Camera Landscape")} && list->property("count").toInt() == 5,
               "a hidden profile stays for its photo")) return 1;
    if (!check(shown("useProfile_IPR Neutral") && shown("removeProfile_Mien") && !shown("removeProfile_IPR Neutral"),
               "only the user's own can be removed")) return 1;
    QMetaObject::invokeMethod(find("useProfile_IPR Neutral"), "click");
    QCoreApplication::processEvents();
    if (!check(asked() == QLatin1String("use neutral.dcp") && list->property("count").toInt() == 4 &&
               list->property("displayText").toString() == QLatin1String("IPR Neutral"), "it leaves the list of the others")) return 1;
    QMetaObject::invokeMethod(find("profileShown_Camera Landscape"), "click");
    QMetaObject::invokeMethod(find("removeProfile_Mien"), "click");
    QCoreApplication::processEvents();
    if (!check(preferences.hiddenProfiles().isEmpty() && list->property("count").toInt() == 5 && asked() == QLatin1String("remove own.dcp"),
               "put back, and one of the user's removed")) return 1;

    if (!check(!shown("variantForm"), "the form is asked for")) return 1;
    QMetaObject::invokeMethod(find("newVariantButton"), "click");
    QCoreApplication::processEvents();
    if (!check(shown("variantForm") && find("variantStyle")->property("count").toInt() == 2 && !find("createVariantButton")->property("enabled").toBool(),
               "a variant starts from a style and needs a name")) return 1;
    find("variantStyle")->setProperty("currentIndex", 1);
    find("variantName")->setProperty("text", QStringLiteral(" Doux "));
    find("variantContrast")->setProperty("value", -20);
    find("variantSaturation")->setProperty("value", 15);
    editor->setProperty("refusal", QStringLiteral("Ce nom est pris."));
    QMetaObject::invokeMethod(find("createVariantButton"), "click");
    if (!check(asked() == QLatin1String("create neutral.dcp Doux -20 15") && find("cameraProfilesMessage")->property("text").toString() == QLatin1String("Ce nom est pris.") &&
               find("variantName")->property("text").toString() == QLatin1String(" Doux "), "a refusal is shown and nothing is lost")) return 1;
    editor->setProperty("refusal", QString());
    QMetaObject::invokeMethod(find("createVariantButton"), "click");
    if (!check(find("cameraProfilesMessage")->property("text").toString().contains("Doux") && find("variantName")->property("text").toString().isEmpty(),
               "the new profile is named")) return 1;
    // For a visual review: the window saved where IPR_PROFILES_GRAB says.
    if (const QString grab = qEnvironmentVariable("IPR_PROFILES_GRAB"); !grab.isEmpty())
        qobject_cast<QQuickWindow *>(window.get())->grabWindow().save(grab);
    std::cout << "camera profiles window: OK\n";
    return 0;
}
