// Manual measurement: from a slider's step to the new preview, in the real editor, on a copy of a
// RAW file. editLatencyProbe OUTPUT.json RAW... Nothing is written beside the photos.
#include "imageeditor.h"
#include "imageprovider.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QThread>
#include <QTimer>

#include <algorithm>
#include <functional>
#include <iostream>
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

} // namespace

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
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
        ImageProvider provider;
        ImageEditor editor(&provider);
        editor.loadImage(QUrl::fromLocalFile(copy));
        if (!waitFor([&] { return editor.hasImage() && !editor.embeddedPreview() && !editor.busy(); }, 60000)) {
            std::cerr << "Cannot open " << file.toStdString() << '\n';
            return 1;
        }
        QJsonArray levels;
        for (const Level &level : Levels) {
            for (const auto &[name, value] : level.settings)
                editor.setAdjustment(QString::fromLatin1(name), value);
            waitFor([&] { return !editor.busy(); }, 20000);
            levels.append(QJsonObject{{"settings", level.name},
                {"rotation", drag(editor, [&](int i) { editor.geometryControls()->setValue(QStringLiteral("rotation"), 0.2 * i); })},
                {"exposure", drag(editor, [&](int i) { editor.setAdjustment(QStringLiteral("brightness"), 0.3 + 0.02 * i); })}});
            editor.geometryControls()->reset();
            waitFor([&] { return !editor.busy(); }, 20000);
        }
        photos.append(QJsonObject{{"photo", QFileInfo(file).fileName()}, {"levels", levels}});
        std::cout << QJsonDocument(photos.last().toObject()).toJson(QJsonDocument::Compact).toStdString() << std::endl;
    }
    const QJsonObject proof{{"schema_version", 1}, {"data_version", "v001"}, {"campaign", "edit-latency"},
        {"created_utc", QDateTime::currentDateTimeUtc().toString(Qt::ISODate)}, {"threads", QThread::idealThreadCount()},
        {"method", "Twelve steps of a slider in the editor, each waiting for its preview, the 80 ms grouping of the gestures included; the "
                   "display itself is not. Median of the steps after the first. Release: from the end of the gesture to the final preview. "
                   "Each level of settings adds to the previous one."},
        {"photos", photos}};
    QFile out(arguments[1]);
    const QByteArray bytes = QJsonDocument(proof).toJson();
    return out.open(QIODevice::NewOnly | QIODevice::WriteOnly) && out.write(bytes) == bytes.size() ? 0 : 1;
}
