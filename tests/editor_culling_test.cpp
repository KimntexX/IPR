// Culling (#91): moving and rating while a photo develops. A photo reached during a development
// shows its preview at once, takes the stars given to it, and is developed only once the user
// pauses on it; a photo passed by is never developed and keeps its stars in its sidecar.
#include "imageeditor.h"
#include "image_testing.h"
#include "imageprovider.h"
#include "Sidecar.h"

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QHash>
#include <QImage>
#include <QMutex>
#include <QTemporaryDir>
#include <QThread>

#include <array>
#include <atomic>
#include <functional>
#include <iostream>

namespace {
bool waitFor(const std::function<bool()> &condition, int timeout = 8000)
{
    QElapsedTimer clock;
    clock.start();
    while (!condition() && clock.elapsed() < timeout) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
        QThread::msleep(2);
    }
    return condition();
}

// Lets the event loop run for `ms` without waiting for anything.
void settle(int ms)
{
    QElapsedTimer clock;
    clock.start();
    while (clock.elapsed() < ms) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
        QThread::msleep(2);
    }
}

bool write(const QString &file)
{
    QFile f(file);
    return f.open(QIODevice::WriteOnly) && f.write("fixture") == 7;
}

int failed(int code, const char *what)
{
    std::cerr << "FAILED: " << what << '\n';
    return code;
}
} // namespace

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    QTemporaryDir dir;
    if (!dir.isValid()) return failed(1, "temporary folder");
    const QStringList names{"A", "B", "C", "D", "E"};
    QStringList files;
    for (const QString &name : names) {
        files.append(dir.filePath(name + ".cullmock"));
        if (!write(files.last())) return failed(1, "fixture files");
    }
    const QString &a = files[0], &b = files[1], &c = files[2], &d = files[3], &e = files[4];

    // Each photo has its own colour: its development is pure, its preview half as bright.
    const auto colourOf = [files](const QString &file) {
        const int index = int(files.indexOf(file));
        static const std::array<std::array<float, 3>, 5> colours{{{1, 0, 0}, {0, 1, 0}, {0, 0, 1}, {1, 1, 0}, {0, 1, 1}}};
        return index < 0 ? std::array<float, 3>{.5f, .5f, .5f} : colours[size_t(index)];
    };
    QMutex callsLock;
    QHash<QString, int> developments;
    std::atomic_int cancelled{0};
    const auto developed = [&](const QString &file) {
        QMutexLocker locker(&callsLock);
        return developments.value(file);
    };
    RawDecoder::FormatOptions format;
    format.decoderId = "culling-test";
    format.decoderVersion = "1";
    format.dimensions = [](const QString &) { return QSize(64, 48); };
    // The camera's preview, and its full-size JPEG four times larger.
    format.thumbnail = [colourOf](const QString &file, const QSize &bound, QString *) {
        const auto colour = colourOf(file);
        QImage preview(bound.isValid() ? QSize(64, 48) : QSize(256, 192), QImage::Format_RGB32);
        preview.fill(QColor::fromRgbF(colour[0] * .5f, colour[1] * .5f, colour[2] * .5f));
        return preview;
    };
    QString error;
    if (!RawDecoder::registerFormatHandler({"cullmock"},
        [&](const QString &file, const RawDecoder::Options &options, ImageMetadata *, QString *failure) {
            {
                QMutexLocker locker(&callsLock);
                ++developments[file];
            }
            for (int i = 0; i < 80; ++i) {   // about 400 ms, as a slow RAW
                if (options.cancellationRequested && options.cancellationRequested()) {
                    ++cancelled;
                    if (failure) *failure = "Canceled fixture";
                    return ColorPipeline::WorkingImage{};
                }
                QThread::msleep(5);
            }
            ColorPipeline::WorkingImage image;
            const auto colour = colourOf(file);
            image.linearRgba = imagetest::filledWith({64, 48}, {colour[0], colour[1], colour[2], 1.f});
            return image;
        }, &error, format))
        return failed(2, "format registration");

    ImageProvider provider;
    ImageEditor editor(&provider, nullptr, nullptr, [] {
        return SystemMemory::Snapshot{32ULL << 30, 24ULL << 30, 0, true, false};
    });
    editor.setDecodedImageCacheBudgetBytes(0);   // every photo is developed, nothing prefetched
    const auto ready = [&] { return editor.hasImage() && !editor.busy() && !editor.imageSource().isEmpty(); };
    // The open photo, as the filmstrip follows it; imageInfo() names the developed one.
    const auto shows = [&](const QString &name) {
        return editor.imageDetails().value(QStringLiteral("name")).toString() == name + ".cullmock";
    };
    const auto developedShows = [&](const QString &name) { return editor.imageInfo().contains(name + ".cullmock"); };
    // A preview is half as bright as its photo; the development is close to the pure colour.
    const auto screen = [&] {
        const QColor pixel = provider.image().pixelColor(32, 24);
        return std::array<int, 3>{pixel.red(), pixel.green(), pixel.blue()};
    };
    const auto previewOf = [&](const QString &file) {
        const auto colour = colourOf(file);
        const auto shown = screen();
        for (size_t i = 0; i < 3; ++i)
            if (std::abs(shown[i] - int(std::lround(colour[i] * .5f * 255))) > 2) return false;
        return editor.embeddedPreview();
    };
    const auto rating = [](const QString &file) {
        const auto saved = Sidecar::readMetadata(file);
        return saved && saved->ratingSet ? saved->rating : -1;
    };

    editor.openImage(QUrl::fromLocalFile(a));
    if (!waitFor(ready) || !shows("A")) return failed(3, "first photo opens");

    // B opens at once; moving on to C while it develops shows C at once and cancels B.
    editor.loadImage(QUrl::fromLocalFile(b));
    if (!waitFor([&] { return developed(b) == 1; })) return failed(4, "B starts developing");
    settle(150);   // time for the previews ahead of B to be decoded
    editor.loadImage(QUrl::fromLocalFile(c));
    if (!shows("C") || !editor.busy()) return failed(4, "C is the open photo at once");
    if (!previewOf(c)) return failed(4, "C's preview, decoded ahead, shows without waiting");
    if (!waitFor([&] { return cancelled.load() >= 1; }, 2000)) return failed(4, "B's development is cancelled");

    // Stars given to C before its development: on screen at once, kept when C is passed by.
    editor.setImageRating(4);
    if (editor.imageRating() != 4) return failed(5, "C's stars show at once");
    editor.loadImage(QUrl::fromLocalFile(d));
    if (!shows("D") || editor.imageRating() != 0) return failed(5, "D is open without C's stars");
    if (rating(c) != 4) return failed(5, "C's stars are written when it is left");

    // D, where the user stops, is developed once after the pause; C never was.
    if (!waitFor(ready) || !shows("D") || !developedShows("D")) return failed(6, "D is developed after the pause");
    if (developed(c) != 0 || developed(d) != 1) return failed(6, "C passed by is never developed, D once");
    // The rendering softens the colours, D's yellow (255, 252, 197): far brighter than its preview (128, 128, 0).
    const auto shown = screen();
    if (editor.embeddedPreview() || shown[0] < 200 || shown[1] < 200 || shown[2] > shown[0] - 30)
        return failed(6, "D's development replaces its preview");

    // Stars given while E opens normally survive the opening and reach its sidecar.
    editor.loadImage(QUrl::fromLocalFile(e));
    if (!waitFor([&] { return developed(e) == 1; })) return failed(7, "E starts developing");
    editor.setImageRating(2);
    if (editor.imageRating() != 2) return failed(7, "E's stars show while it develops");
    if (!waitFor(ready) || !shows("E") || editor.imageRating() != 2) return failed(7, "E keeps its stars once developed");
    if (!waitFor([&] { return rating(e) == 2; }, 3000)) return failed(7, "E's stars reach its sidecar");

    // A setting touched while a photo waits changes nothing: neither the preview nor the photo opened.
    editor.loadImage(QUrl::fromLocalFile(a));
    if (!waitFor([&] { return developed(a) == 2; })) return failed(8, "A starts developing again");
    editor.loadImage(QUrl::fromLocalFile(b));
    if (!waitFor([&] { return previewOf(b); }, 1000)) return failed(8, "B's preview shows");
    editor.setAdjustment(QStringLiteral("brightness"), .5f);
    settle(100);
    if (!previewOf(b)) return failed(8, "the photo left does not cover the preview");
    // Resting on B: the zoom gets the camera's full-size preview before the development ends.
    if (!waitFor([&] { return editor.detailImageSource().contains("camera") && editor.detailRatio() == 4.0 &&
                              editor.detailSize() == QSize(256, 192) && editor.detailTiles().isEmpty(); }, 2000))
        return failed(8, "the camera's full-size preview serves the zoom");
    if (provider.cameraDetailImage().size() != QSize(256, 192)) return failed(8, "the provider holds it");
    if (!waitFor(ready) || !shows("B") || editor.adjustmentValue("brightness") != 0)
        return failed(8, "B opens with its own settings");
    if (editor.detailImageSource().contains("camera") || !provider.cameraDetailImage().isNull())
        return failed(8, "the development replaces the camera's full-size preview, which is released");

    // Back to the photo left, which keeps its stars: C opens with the four given in passing.
    editor.loadImage(QUrl::fromLocalFile(c));
    if (!waitFor(ready) || !developedShows("C") || editor.imageRating() != 4) return failed(9, "C opens with its stars");

    std::cout << "Editor culling: move and rate during a development, preview at once, previews ahead, camera's "
                 "full size for the zoom, development after a pause, stars kept for photos passed by\n";
    return 0;
}
