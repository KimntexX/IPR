// Manual measurement of culling (#91), in the real editor, on copies of RAW files in a temporary
// folder: cullingLatencyProbe OUTPUT.json RAW... Nothing is written beside the photos.
//  - the camera previews: the 2048 px interim view, the full-size JPEG for the zoom, and the former
//    CR2 path (full-size JPEG decoded, then scaled down);
//  - fast navigation: a move every 150 ms, from the key to the photo's preview on screen, then from
//    the last move to IPR's rendering after the pause; a rating given in passing;
//  - the process's peak memory.
#include "imageeditor.h"
#include "imageprovider.h"
#include "RawDecoder.h"
#include "Sidecar.h"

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

#include <algorithm>
#include <functional>
#include <iostream>
#include <vector>

#ifdef Q_OS_WIN
#include <windows.h>
#include <psapi.h>
#endif

namespace {
bool waitFor(const std::function<bool()> &done, int milliseconds)
{
    QElapsedTimer clock;
    clock.start();
    while (!done() && clock.elapsed() < milliseconds) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 5);
        QThread::usleep(500);
    }
    return done();
}

double median(std::vector<double> values)
{
    if (values.empty()) return -1;
    std::sort(values.begin(), values.end());
    const size_t middle = values.size() / 2;
    return values.size() % 2 ? values[middle] : (values[middle - 1] + values[middle]) / 2;
}

double milliseconds(const std::function<void()> &work)
{
    QElapsedTimer clock;
    clock.start();
    work();
    return clock.nsecsElapsed() / 1e6;
}

double peakMemoryMiB()
{
#ifdef Q_OS_WIN
    PROCESS_MEMORY_COUNTERS counters{};
    if (GetProcessMemoryInfo(GetCurrentProcess(), &counters, sizeof(counters)))
        return counters.PeakWorkingSetSize / (1024.0 * 1024.0);
#endif
    return -1;
}

QJsonObject summary(const std::vector<double> &values)
{
    return {{"count", int(values.size())},
            {"median_ms", median(values)},
            {"max_ms", values.empty() ? -1 : *std::max_element(values.begin(), values.end())}};
}
} // namespace

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    if (argc < 3) {
        std::cerr << "usage: cullingLatencyProbe OUTPUT.json RAW...\n";
        return 2;
    }
    QTemporaryDir folder;
    if (!folder.isValid()) return 3;
    QStringList copies;
    for (int i = 2; i < argc; ++i) {
        const QString source = QString::fromLocal8Bit(argv[i]);
        const QString copy = folder.filePath(QStringLiteral("%1-%2").arg(i, 3, 10, QLatin1Char('0')).arg(QFileInfo(source).fileName()));
        if (!QFile::copy(source, copy)) {
            std::cerr << "cannot copy " << argv[i] << '\n';
            return 3;
        }
        copies.append(copy);
    }

    // The camera previews, file by file, after a first warm-up read of each file.
    QJsonArray previews;
    QHash<QString, std::vector<double>> interim, full, former;
    for (const QString &file : std::as_const(copies)) {
        const QString camera = QFileInfo(file).suffix().toUpper();
        (void)RawDecoder::decodeEmbeddedThumbnail(file, QSize(2048, 2048));
        QImage interimImage, fullImage, scaled;
        const double interimMs = milliseconds([&] { interimImage = RawDecoder::decodeEmbeddedThumbnail(file, QSize(2048, 2048)); });
        const double fullMs = milliseconds([&] { fullImage = RawDecoder::decodeEmbeddedThumbnail(file, QSize()); });
        const double formerMs = milliseconds([&] {
            scaled = RawDecoder::decodeEmbeddedThumbnail(file, QSize()).scaled(QSize(2048, 2048), Qt::KeepAspectRatio,
                                                                               Qt::SmoothTransformation);
        });
        interim[camera].push_back(interimMs);
        full[camera].push_back(fullMs);
        former[camera].push_back(formerMs);
        previews.append(QJsonObject{{"file", QFileInfo(file).fileName()},
                                    {"interim_ms", interimMs}, {"interim_size", QStringLiteral("%1x%2").arg(interimImage.width()).arg(interimImage.height())},
                                    {"full_ms", fullMs}, {"full_size", QStringLiteral("%1x%2").arg(fullImage.width()).arg(fullImage.height())},
                                    {"former_cr2_path_ms", formerMs}});
    }
    QJsonObject byCamera;
    for (auto it = interim.cbegin(); it != interim.cend(); ++it)
        byCamera.insert(it.key(), QJsonObject{{"interim", summary(it.value())},
                                              {"full_size", summary(full.value(it.key()))},
                                              {"former_full_then_scaled", summary(former.value(it.key()))}});

    // Fast navigation in the editor: a move every 150 ms, a rating on every other photo.
    ImageProvider provider;
    ImageEditor editor(&provider, nullptr, nullptr);
    const auto ready = [&] { return editor.hasImage() && !editor.busy() && !editor.imageSource().isEmpty(); };
    const auto openName = [&] { return editor.imageDetails().value(QStringLiteral("name")).toString(); };
    QElapsedTimer clock;
    clock.start();
    editor.openImage(QUrl::fromLocalFile(copies.first()));
    if (!waitFor(ready, 120000)) {
        std::cerr << "the first photo did not open\n";
        return 4;
    }
    const double firstOpenMs = clock.elapsed();
    std::vector<double> toPreview;
    int previewsMissed = 0, ratingsGiven = 0;
    for (qsizetype i = 1; i < copies.size(); ++i) {
        const QString name = QFileInfo(copies[i]).fileName();
        clock.restart();
        editor.loadImage(QUrl::fromLocalFile(copies[i]));
        const bool shown = waitFor([&] { return openName() == name && editor.embeddedPreview(); }, 150);
        if (shown) toPreview.push_back(clock.nsecsElapsed() / 1e6);
        else ++previewsMissed;
        if (i % 2 == 0) {
            editor.setImageRating(3);
            ratingsGiven += editor.imageRating() == 3;
        }
        waitFor([] { return false; }, std::max<qint64>(0, 150 - clock.elapsed()));
    }
    clock.restart();
    const bool rendered = waitFor(ready, 120000);
    const double lastToRenderMs = clock.elapsed();
    int ratingsSaved = 0;
    for (qsizetype i = 2; i < copies.size(); i += 2) {
        const auto saved = Sidecar::readMetadata(copies[i]);
        ratingsSaved += saved && saved->ratingSet && saved->rating == 3;
    }

    const QJsonObject result{
        {"schema", "ipr.culling-latency.v1"},
        {"date", QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs)},
        {"files", int(copies.size())},
        {"previews", previews},
        {"previews_by_extension", byCamera},
        {"navigation", QJsonObject{{"first_open_ms", firstOpenMs},
                                   {"move_interval_ms", 150},
                                   {"key_to_preview", summary(toPreview)},
                                   {"previews_missed_within_150_ms", previewsMissed},
                                   {"ratings_given_in_passing", ratingsGiven},
                                   {"ratings_saved", ratingsSaved},
                                   {"last_move_to_ipr_render_ms", rendered ? lastToRenderMs : -1}}},
        {"peak_working_set_mib", peakMemoryMiB()},
    };
    QFile output(QString::fromLocal8Bit(argv[1]));
    if (!output.open(QIODevice::WriteOnly)) return 5;
    output.write(QJsonDocument(result).toJson());
    std::cout << QJsonDocument(result).toJson(QJsonDocument::Indented).constData();
    return 0;
}
