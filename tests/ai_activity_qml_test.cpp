#include <QEventLoop>
#include <QGuiApplication>
#include <QMouseEvent>
#include <QQmlComponent>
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

} // namespace

// The window that makes the interface wait while an AI model works.
int main(int argc, char **argv)
{
    QGuiApplication app(argc, argv);
    QQmlEngine engine;
    QQmlComponent component(&engine);
    component.setData("import QtQuick\nimport QtQuick.Controls.Basic\n"
                      "ApplicationWindow { width: 900; height: 600; visible: true\n"
                      "  property alias popup: popup\n"
                      "  property QtObject fakeEditor: QtObject { property string aiActivity: \"\" }\n"
                      "  property int clicks: 0\n"
                      "  Button { objectName: \"behind\"; anchors.centerIn: parent; width: 200; height: 60; onClicked: clicks++ }\n"
                      "  AiActivityPopup { id: popup; parent: Overlay.overlay; editor: fakeEditor; delayMilliseconds: 100 }\n"
                      "}\n",
                      QUrl::fromLocalFile(QStringLiteral(IPR_QML_DIRECTORY "/AiActivityTest.qml")));
    std::unique_ptr<QObject> window(component.create());
    if (!check(window != nullptr, "the window loads")) {
        std::cerr << component.errorString().toStdString() << '\n';
        return 1;
    }
    auto *quickWindow = qobject_cast<QQuickWindow *>(window.get());
    QObject *popup = window->property("popup").value<QObject *>();
    QObject *editor = window->property("fakeEditor").value<QObject *>();
    if (!check(quickWindow && popup && editor, "popup and editor reachable")) return 1;
    const auto shown = [&] { return popup->property("visible").toBool(); };

    // A quick answer never shows the window.
    editor->setProperty("aiActivity", QStringLiteral("Analyse de l'image par le modèle de détection…"));
    waitFor([] { return false; }, 40);
    editor->setProperty("aiActivity", QString());
    if (!check(!waitFor(shown, 300), "an answer quicker than the delay shows nothing")) return 1;

    // A longer one shows it, with what works, above the interface.
    editor->setProperty("aiActivity", QStringLiteral("Débruitage IA en cours…"));
    if (!check(waitFor(shown, 2000), "a longer AI work shows the window")) return 1;
    auto *text = popup->findChild<QObject *>(QStringLiteral("aiActivityText"));
    if (!check(text && text->property("text").toString() == QStringLiteral("Débruitage IA en cours…") &&
                   popup->property("modal").toBool(),
               "the modal window says which model works")) return 1;

    // Nothing behind it can be clicked meanwhile.
    auto *behind = window->findChild<QQuickItem *>(QStringLiteral("behind"));
    const QPointF centre = behind ? behind->mapToScene(QPointF(behind->width() / 2, behind->height() / 4)) : QPointF();
    QMouseEvent press(QEvent::MouseButtonPress, centre, centre, Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
    QMouseEvent release(QEvent::MouseButtonRelease, centre, centre, Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
    QGuiApplication::sendEvent(quickWindow, &press);
    QGuiApplication::sendEvent(quickWindow, &release);
    if (!check(window->property("clicks").toInt() == 0, "the interface behind does not answer")) return 1;

    // Another model taking over keeps it open with its own text; the end closes it.
    editor->setProperty("aiActivity", QStringLiteral("Affinage du masque par le modèle de détection…"));
    if (!check(shown() && text->property("text").toString().startsWith(QStringLiteral("Affinage")),
               "the text follows the model at work")) return 1;
    editor->setProperty("aiActivity", QString());
    if (!check(waitFor([&] { return !shown(); }, 2000), "the end of the work closes the window")) return 1;
    // The modal overlay leaves with the window's exit, a moment later on a busy machine: click until
    // the interface answers, within two seconds.
    const bool answers = waitFor([&] {
        if (window->property("clicks").toInt() > 0) return true;
        QMouseEvent again(QEvent::MouseButtonPress, centre, centre, Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
        QMouseEvent up(QEvent::MouseButtonRelease, centre, centre, Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
        QGuiApplication::sendEvent(quickWindow, &again);
        QGuiApplication::sendEvent(quickWindow, &up);
        return window->property("clicks").toInt() > 0;
    }, 2000);
    if (!check(answers && window->property("clicks").toInt() == 1, "the interface answers again")) return 1;
    std::cout << "AI activity window tests passed\n";
    return 0;
}
