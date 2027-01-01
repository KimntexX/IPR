// Manual measurement: from a slider's step to the new preview, in the real editor, on a copy of a
// RAW file. editLatencyProbe OUTPUT.json RAW... Nothing is written beside the photos.
#include "imageeditor.h"
#include "GradingWheelProvider.h"
#include "UiPreferences.h"
#include "imageprovider.h"

#include <QGuiApplication>
#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMouseEvent>
#include <QQmlComponent>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QtQml>
#include <QTemporaryDir>
#include <QThread>
#include <QTimer>

#include <algorithm>
#include <functional>
#include <iostream>
#include <memory>
#include <utility>
#include <vector>

namespace {

constexpr int Steps = 12;

bool waitFor(const std::function<bool()> &done, int milliseconds)
{
    QEventLoop loop;
    QTimer poll;
    QObject::connect(&poll, &QTimer::timeout, &loop, [&] { if (done()) loop.quit(); });
    QTimer::singleShot(milliseconds, &loop, &QEventLoop::quit);
    poll.start(1);
    if (!done()) loop.exec();
    return done();
}

struct Level
{
    const char *name;
    std::vector<std::pair<const char *, double>> settings;   // added to the previous level's
};

const std::vector<Level> Levels{
    {"none", {}},
    {"tones_and_colour", {{"brightness", 0.3}, {"contrast", 15}, {"highlights", -40}, {"shadows", 30}, {"vibrance", 15}, {"saturation", 5}}},
    {"clarity_and_sharpening", {{"clarity", 20}, {"texture", 10}, {"sharpeningAmount", 40}}},
    {"noise_reduction", {{"denoiseLuminance", 25}, {"denoiseChrominance", 25}}}};

// One drag of a slider: each step waits for its preview, then the release for the final one.
QJsonObject drag(ImageEditor &editor, const std::function<void(int)> &step)
{
    std::vector<double> times;
    editor.beginAdjustmentGesture();
    for (int i = 1; i <= Steps; ++i) {
        const QString shown = editor.imageSource();
        QElapsedTimer timer;
        timer.start();
        step(i);
        if (!waitFor([&] { return editor.imageSource() != shown && !editor.busy(); }, 20000))
            return {{"error", "no preview"}};
        times.push_back(double(timer.nsecsElapsed()) / 1e6);
    }
    const QString shown = editor.imageSource();
    QElapsedTimer timer;
    timer.start();
    editor.endAdjustmentGesture();
    const bool renders = waitFor([&] { return editor.imageSource() != shown && !editor.busy(); }, 3000);
    const double release = double(timer.nsecsElapsed()) / 1e6;
    std::sort(times.begin() + 1, times.end());   // the first step prepares what the next ones reuse
    QJsonObject result{{"first_step_ms", times.front()}, {"median_step_ms", times[1 + (times.size() - 1) / 2]}, {"worst_step_ms", times.back()}};
    result.insert("release_ms", renders ? QJsonValue(release) : QJsonValue(QJsonValue::Null));
    return result;
}

// A hand that does not stop: a value every 8 ms for two seconds, as a mouse at 125 Hz gives. How many
// previews came meanwhile, the longest wait between two, and how long the interface kept its events waiting.
// fitted: the photo at the exact size of the view, reduced by the provider; every time it gives way
// to the quicker reduction, the picture shimmers.
QJsonObject continuous(ImageEditor &editor, QQuickItem *fitted, const std::function<void(double)> &step)
{
    constexpr int DurationMs = 2000, PeriodMs = 8;
    std::vector<double> previews;
    QElapsedTimer clock, beat;
    double worstBeat = 0.0;
    waitFor([&] { return fitted->property("shown").toBool(); }, 3000);
    QString published = editor.imageSource();
    int losses = 0;
    bool fits = fitted->property("shown").toBool();
    editor.beginAdjustmentGesture();
    clock.start();
    const auto connection = QObject::connect(&editor, &ImageEditor::previewChanged, &editor, [&] {
        if (editor.imageSource() == published) return;
        published = editor.imageSource();
        previews.push_back(double(clock.nsecsElapsed()) / 1e6);
    });
    QEventLoop loop;
    QTimer mouse;
    mouse.setTimerType(Qt::PreciseTimer);
    std::vector<double> handling;   // the interface's work for one move of the mouse
    beat.start();
    QObject::connect(&mouse, &QTimer::timeout, &loop, [&] {
        worstBeat = std::max(worstBeat, double(beat.nsecsElapsed()) / 1e6);
        beat.restart();
        if (clock.elapsed() >= DurationMs) { loop.quit(); return; }
        const bool now = fitted->property("shown").toBool();
        losses += fits && !now;
        fits = now;
        QElapsedTimer work;
        work.start();
        step(double(clock.elapsed()) / DurationMs);
        handling.push_back(double(work.nsecsElapsed()) / 1e6);
    });
    mouse.start(PeriodMs);
    loop.exec();
    mouse.stop();
    const int during = int(previews.size());
    double longest = 0.0, last = 0.0;
    for (const double at : previews) {
        longest = std::max(longest, at - last);
        last = at;
    }
    longest = std::max(longest, double(DurationMs) - last);
    QElapsedTimer release;
    release.start();
    editor.endAdjustmentGesture();
    waitFor([&] { return !editor.busy(); }, 20000);
    QObject::disconnect(connection);
    std::sort(handling.begin(), handling.end());
    return {{"previews_per_second", during * 1000.0 / DurationMs}, {"longest_wait_ms", longest}, {"interface_worst_gap_ms", worstBeat},
            {"move_handling_median_ms", handling.empty() ? 0.0 : handling[handling.size() / 2]},
            {"move_handling_worst_ms", handling.empty() ? 0.0 : handling.back()},
            {"exact_size_lost", losses},
            {"final_preview_after_release_ms", double(release.nsecsElapsed()) / 1e6}};
}

} // namespace

int main(int argc, char **argv)
{
    QGuiApplication app(argc, argv);
    qmlRegisterModule("IPR", 1, 0);   // the local QML files provide its types
    const QStringList arguments = app.arguments();
    if (arguments.size() < 3 || QFileInfo::exists(arguments[1])) {
        std::cerr << "Usage: editLatencyProbe NEW.json RAW...\n";
        return 2;
    }
    QJsonArray photos;
    for (const QString &file : arguments.mid(2)) {
        QTemporaryDir folder;
        const QString copy = QDir(folder.path()).filePath(QFileInfo(file).fileName());
        if (!folder.isValid() || !QFile::copy(file, copy)) {
            std::cerr << "Cannot copy " << file.toStdString() << '\n';
            return 1;
        }
        QQmlEngine engine;
        auto *provider = new ImageProvider;   // the engine owns it
        engine.addImageProvider(QStringLiteral("editor"), provider);
        engine.addImageProvider(QStringLiteral("gradingwheel"), new GradingWheelProvider);
        UiPreferences preferences(QDir(folder.path()).filePath(QStringLiteral("ui.ini")));
        ImageEditor editor(provider);
        editor.loadImage(QUrl::fromLocalFile(copy));
        if (!waitFor([&] { return editor.hasImage() && !editor.embeddedPreview() && !editor.busy(); }, 60000)) {
            std::cerr << "Cannot open " << file.toStdString() << '\n';
            return 1;
        }
        engine.rootContext()->setContextProperty(QStringLiteral("imageEditor"), &editor);
        engine.rootContext()->setContextProperty(QStringLiteral("uiPreferences"), &preferences);
        QQmlComponent component(&engine, QUrl(QStringLiteral("qrc:/IPR/Main.qml")));
        const std::unique_ptr<QObject> root(component.create());
        auto *window = qobject_cast<QQuickWindow *>(root.get());
        if (!window) {
            std::cerr << component.errorString().toStdString() << std::endl;
            return 1;
        }
        window->resize(1800, 1200);
        auto *fitted = window->findChild<QQuickItem *>(QStringLiteral("fitViewportImage"));
        QQuickItem *slider = nullptr;
        for (auto *candidate : window->findChildren<QQuickItem *>(QStringLiteral("adjustmentSlider")))
            if (candidate->isVisible() && candidate->property("from").toDouble() == -5.0)
                slider = candidate;
        if (!fitted || !slider) {
            std::cerr << "The window lacks its image or its exposure slider" << std::endl;
            return 1;
        }
        // Moves the exposure handle to t in [0, 1] of its travel, with the mouse.
        const auto mouse = [&](QEvent::Type type, double t) {
            const QPointF place = slider->mapToScene(QPointF(12 + t * (slider->width() - 24), slider->height() / 2));
            QMouseEvent event(type, place, window->mapToGlobal(place), type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton,
                              type == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::LeftButton, Qt::NoModifier);
            QCoreApplication::sendEvent(window, &event);
        };
        waitFor([&] { return fitted->property("shown").toBool(); }, 5000);
        QJsonArray levels;
        for (const Level &level : Levels) {
            for (const auto &[name, value] : level.settings)
                editor.setAdjustment(QString::fromLatin1(name), value);
            waitFor([&] { return !editor.busy(); }, 20000);
            levels.append(QJsonObject{{"settings", level.name},
                {"rotation", drag(editor, [&](int i) { editor.geometryControls()->setValue(QStringLiteral("rotation"), 0.2 * i); })},
                {"exposure", drag(editor, [&](int i) { editor.setAdjustment(QStringLiteral("brightness"), 0.3 + 0.02 * i); })},
                {"exposure_by_mouse", [&] {
                    mouse(QEvent::MouseButtonPress, 0.5);
                    const QJsonObject result = continuous(editor, fitted, [&](double t) { mouse(QEvent::MouseMove, 0.5 + 0.12 * t); });
                    mouse(QEvent::MouseButtonRelease, 0.62);
                    waitFor([&] { return !editor.busy(); }, 20000);
                    return result;
                }()},
                {"exposure_continuous", continuous(editor, fitted, [&](double t) { editor.setAdjustment(QStringLiteral("brightness"), 0.3 + 1.2 * t); })},
                {"contrast_continuous", continuous(editor, fitted, [&](double t) { editor.setAdjustment(QStringLiteral("contrast"), int(15 + 60 * t)); })}});
            editor.geometryControls()->reset();
            waitFor([&] { return !editor.busy(); }, 20000);
        }
        photos.append(QJsonObject{{"photo", QFileInfo(file).fileName()}, {"levels", levels}});
        std::cout << QJsonDocument(photos.last().toObject()).toJson(QJsonDocument::Compact).toStdString() << std::endl;
    }
    const QJsonObject proof{{"schema_version", 1}, {"data_version", "v002"}, {"campaign", "edit-latency"},
        {"created_utc", QDateTime::currentDateTimeUtc().toString(Qt::ISODate)}, {"threads", QThread::idealThreadCount()},
        {"method", "Twelve steps of a slider in the editor, each waiting for its preview, the 80 ms grouping of the gestures included; the "
                   "display itself is not. Median of the steps after the first. Release: from the end of the gesture to the final preview. "
                   "Each level of settings adds to the previous one. Continuous: a new value every 8 ms for two seconds, without a pause."},
        {"photos", photos}};
    QFile out(arguments[1]);
    const QByteArray bytes = QJsonDocument(proof).toJson();
    return out.open(QIODevice::NewOnly | QIODevice::WriteOnly) && out.write(bytes) == bytes.size() ? 0 : 1;
}
