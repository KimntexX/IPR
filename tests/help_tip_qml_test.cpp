#include <QEventLoop>
#include <QGuiApplication>
#include <QMouseEvent>
#include <QQmlComponent>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QTimer>

#include <functional>
#include <iostream>
#include <memory>

namespace {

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

void moveTo(QQuickWindow *window, QPointF position)
{
    QMouseEvent move(QEvent::MouseMove, position, position, Qt::NoButton, Qt::NoButton, Qt::NoModifier);
    QGuiApplication::sendEvent(window, &move);
}

} // namespace

// The help of a control: after the mouse rests on it, hidden at a move or when it leaves, and off
// when the Interface preference says so.
int main(int argc, char **argv)
{
    QGuiApplication app(argc, argv);
    QQmlEngine engine;
    // The application's uiPreferences: an object whose layout map notifies its changes.
    QQmlComponent preferencesComponent(&engine);
    preferencesComponent.setData("import QtQuick\nQtObject { property var layout: ({ showHelpTips: true }) }\n", QUrl());
    std::unique_ptr<QObject> preferencesObject(preferencesComponent.create());
    if (!check(preferencesObject != nullptr, "the preferences load")) return 1;
    QObject &preferences = *preferencesObject;
    engine.rootContext()->setContextProperty(QStringLiteral("uiPreferences"), &preferences);
    QQmlComponent component(&engine);
    component.setData("import QtQuick\nimport QtQuick.Controls.Basic\n"
                      "ApplicationWindow { width: 400; height: 300; visible: true\n"
                      "  Button { objectName: \"button\"; x: 100; y: 100; width: 200; height: 80; text: \"Corriger\"\n"
                      "    ToolTip.text: \"Corrige la distorsion selon le profil d'objectif.\"\n"
                      "    HelpTip { objectName: \"help\"; text: parent.ToolTip.text; delay: 150 } }\n"
                      "}\n",
                      QUrl::fromLocalFile(QStringLiteral(IPR_QML_DIRECTORY "/HelpTipTest.qml")));
    std::unique_ptr<QObject> window(component.create());
    if (!check(window != nullptr, "the window loads")) {
        std::cerr << component.errorString().toStdString() << '\n';
        return 1;
    }
    auto *quickWindow = qobject_cast<QQuickWindow *>(window.get());
    QObject *help = window->findChild<QObject *>(QStringLiteral("help"));
    if (!check(quickWindow && help, "the help is reachable")) return 1;
    const auto shown = [&] { return help->property("shown").toBool(); };
    if (!check(help->property("text").toString().startsWith(QStringLiteral("Corrige")), "the text comes from the control"))
        return 1;

    // Resting on the control shows the help after the delay, not before.
    if (!check(waitFor([&] { return quickWindow->isExposed(); }, 2000), "the window is shown")) return 1;
    moveTo(quickWindow, {150, 120});
    if (!check(waitFor([&] { return help->property("hovered").toBool(); }, 1000), "the pointer is over the control"))
        return 1;
    if (!check(!waitFor(shown, 80), "nothing before the delay") || !check(waitFor(shown, 2000), "the help after the rest"))
        return 1;
    // A hover delivered again at the same place (the window does so at each frame of an animation)
    // is no move: the help stays.
    moveTo(quickWindow, {150, 120});
    if (!check(shown() && !waitFor([&] { return !shown(); }, 300), "a hover without move keeps the help")) return 1;
    // A move hides it; resting again shows it again.
    moveTo(quickWindow, {160, 125});
    if (!check(!shown(), "a move hides the help") || !check(waitFor(shown, 2000), "a new rest shows it again")) return 1;
    // Leaving the control hides it, and it stays hidden.
    moveTo(quickWindow, {20, 20});
    if (!check(!shown() && !waitFor(shown, 300), "leaving hides the help")) return 1;

    // The preference off: no help, even after a long rest.
    preferences.setProperty("layout", QVariantMap{{QStringLiteral("showHelpTips"), false}});
    moveTo(quickWindow, {150, 120});
    if (!check(!waitFor(shown, 500), "the preference turns the help off")) return 1;
    preferences.setProperty("layout", QVariantMap{{QStringLiteral("showHelpTips"), true}});
    moveTo(quickWindow, {155, 121});
    if (!check(waitFor(shown, 2000), "back on, the help shows again")) return 1;
    std::cout << "help tip tests passed\n";
    return 0;
}
