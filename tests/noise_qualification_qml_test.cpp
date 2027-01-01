#include "NoiseQualificationService.h"
#include "noise_synthetic_session.h"

#include <QEventLoop>
#include <QGuiApplication>
#include <QList>
#include <QQmlComponent>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QRectF>
#include <QTemporaryDir>
#include <QTimer>

#include <functional>
#include <iostream>
#include <memory>

// The assistant's window on the real service and a synthetic session: the page follows the
// stage, the buttons drive the measurement and keep the profile once.
namespace {

using namespace NoiseSyntheticSession;

bool check(bool condition, const char *message)
{
    if (condition)
        return true;
    std::cerr << "FAILED: " << message << '\n';
    return false;
}

bool waitFor(const std::function<bool()> &done, int milliseconds)
{
    QEventLoop loop;
    QTimer poll;
    QObject::connect(&poll, &QTimer::timeout, &loop, [&] { if (done()) loop.quit(); });
    QTimer::singleShot(milliseconds, &loop, &QEventLoop::quit);
    poll.start(10);
    if (!done()) loop.exec();
    return done();
}

bool shown(QObject *item)
{
    return item && item->property("visible").toBool() && item->property("enabled").toBool();
}

} // namespace

int main(int argc, char **argv)
{
    QGuiApplication app(argc, argv);
    if (!check(argc > 1, "catalogue path")) return 1;
    Folder folder;
    qint64 sequence = 0;
    addIso(folder.shots, 100, sequence);
    for (const char *name : {"F100_2_0.CR2", "F100_2_1.CR2", "F100_5_0.CR2", "F100_5_1.CR2"})
        folder.shots[QString::fromLatin1(name)].gradient = 0.2;   // two levels lit from one side
    QTemporaryDir profiles;
    if (!check(folder.write() && profiles.isValid(), "session written")) return 1;
    NoiseQualificationService service([&](const QString &path, QString *) { return folder.read(path); }, profiles.path(),
                                      QString::fromLocal8Bit(argv[1]));

    QQmlEngine engine;
    engine.rootContext()->setContextProperty(QStringLiteral("noiseQualification"), &service);
    QQmlComponent component(&engine);
    component.setData("import QtQuick\nimport QtQuick.Controls.Basic\n"
                      "ApplicationWindow { width: 900; height: 760; visible: true\n"
                      "  property alias dialog: dialog\n"
                      "  property QtObject fakePreferences: QtObject {\n"
                      "    property QtObject theme: QtObject { property color panel: \"#202020\"; property color text: \"#eeeeee\";"
                      " property color secondaryText: \"#aaaaaa\" }\n"
                      "  }\n"
                      "  NoiseQualificationDialog { id: dialog; parent: Overlay.overlay; service: noiseQualification;"
                      " preferences: fakePreferences }\n"
                      "}\n",
                      QUrl::fromLocalFile(QStringLiteral(IPR_QML_DIRECTORY "/NoiseQualificationTest.qml")));
    std::unique_ptr<QObject> window(component.create());
    if (!check(window != nullptr, "the window loads")) {
        std::cerr << component.errorString().toStdString() << '\n';
        return 1;
    }
    QObject *dialog = window->property("dialog").value<QObject *>();
    if (!check(dialog != nullptr, "dialog reachable")) return 1;
    QMetaObject::invokeMethod(dialog, "open");
    const auto find = [&](const char *name) { return window->findChild<QObject *>(QString::fromLatin1(name)); };
    if (!check(waitFor([&] { return dialog->property("opened").toBool(); }, 5000), "dialog opens") ||
        !check(shown(find("chooseSessionFolderButton")) && !find("measureSessionButton")->property("visible").toBool(),
               "first page asks for a folder"))
        return 1;

    service.planFolder(QUrl::fromLocalFile(folder.directory.path()));
    if (!check(waitFor([&] { return service.stage() == QStringLiteral("planned"); }, 60000), "planned") ||
        !check(shown(find("measureSessionButton")) && shown(find("closeQualificationButton")), "the plan offers the measurement"))
        return 1;
    // Optional: the window with the plan, then with the result, saved for a visual review.
    if (argc > 2) {
        auto *quickWindow = qobject_cast<QQuickWindow *>(window.get());
        if (!check(quickWindow && quickWindow->grabWindow().save(QString::fromLocal8Bit(argv[2])), "window grabbed")) return 1;
    }
    QMetaObject::invokeMethod(find("measureSessionButton"), "clicked");
    if (!check(service.busy() || service.stage() == QStringLiteral("measured"), "the button starts the measurement") ||
        !check(waitFor([&] { return service.stage() == QStringLiteral("measured"); }, 60000), "measured") ||
        !check(shown(find("saveNoiseProfileButton")) && shown(find("exportNoiseContributionButton")), "the result offers to keep it"))
        return 1;
    // Repeater delegates are visual children only: look for them in the item tree.
    const std::function<QQuickItem *(QQuickItem *, const QString &)> item = [&](QQuickItem *from, const QString &name) -> QQuickItem * {
        if (!from) return nullptr;
        if (from->objectName() == name) return from;
        for (QQuickItem *child : from->childItems())
            if (QQuickItem *found = item(child, name)) return found;
        return nullptr;
    };
    QQuickItem *overlay = qvariant_cast<QQuickItem *>(dialog->property("parent"));
    if (!check(waitFor([&] {
                   const QQuickItem *note = item(overlay, QStringLiteral("unevenLightNote"));
                   return note && note->isVisible() && note->property("text").toString().contains(QLatin1Char('2'));
               }, 2000), "the two unevenly lit levels are noted, and kept"))
        return 1;
    // Every button stays inside the window, the dialog's margin away from its edges, at its width
    // and in a narrow one, and no two buttons overlap.
    const auto buttonsInside = [&] {
        const auto *frame = dialog->property("background").value<QQuickItem *>();
        const double margin = dialog->property("margin").toDouble();
        if (!frame || frame->width() <= 0.0 || margin <= 0.0) return false;
        QList<QRectF> placed;
        for (const char *name : {"chooseSessionFolderButton", "measureSessionButton", "saveNoiseProfileButton",
                                 "exportNoiseReportButton", "exportNoiseContributionButton", "newSessionButton",
                                 "cancelQualificationButton", "closeQualificationButton"}) {
            const auto *button = qobject_cast<QQuickItem *>(find(name));
            if (!button) return false;
            if (!button->isVisible()) continue;
            const QRectF box = button->mapRectToItem(frame, QRectF(0, 0, button->width(), button->height()));
            if (box.left() < margin - 0.5 || box.right() > frame->width() - margin + 0.5 ||
                box.bottom() > frame->height() - margin + 0.5)
                return false;
            for (const QRectF &other : placed)
                if (other.intersects(box)) return false;
            placed.append(box);
        }
        return !placed.isEmpty();
    };
    if (!check(waitFor(buttonsInside, 2000), "the buttons fit the window")) return 1;
    window->setProperty("width", 620);
    if (!check(waitFor([&] { return dialog->property("width").toDouble() < 600.0 && buttonsInside(); }, 2000),
               "the buttons wrap in a narrow window"))
        return 1;
    window->setProperty("width", 900);
    if (!check(waitFor([&] { return dialog->property("width").toDouble() > 800.0 && buttonsInside(); }, 2000), "the buttons fit the full width again"))
        return 1;
    if (argc > 3) {
        auto *quickWindow = qobject_cast<QQuickWindow *>(window.get());
        if (!check(quickWindow && quickWindow->grabWindow().save(QString::fromLocal8Bit(argv[3])), "result grabbed")) return 1;
    }
    QMetaObject::invokeMethod(find("saveNoiseProfileButton"), "clicked");
    if (!check(service.profiles().size() == 1 && waitFor([&] { return !find("saveNoiseProfileButton")->property("enabled").toBool(); }, 2000),
               "the profile is kept once"))
        return 1;
    QMetaObject::invokeMethod(find("newSessionButton"), "clicked");
    if (!check(service.stage().isEmpty(), "back to the first page") ||
        !check(waitFor([&] { return item(overlay, QStringLiteral("noiseProfileEnabled0")) != nullptr; }, 2000),
               "the kept profile is listed"))
        return 1;
    std::cout << "noise qualification qml tests passed\n";
    return 0;
}
