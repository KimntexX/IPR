// What the application shows is what its recipe gives. A long, seeded session of edits, undone and
// redone, turns and masks runs in the editor, whose previews resume from the stages it keeps. At
// each stop the saved recipe is read back and rendered from the file with nothing kept: the same
// pixels, bit for bit. With RAW files as arguments, the same on copies of them.
#include "ImageLoading.h"
#include "RawSelection.h"
#include "RenderChain.h"
#include "Sidecar.h"
#include "controlled_memory.h"
#include "imageeditor.h"
#include "imageprovider.h"
#include "patience.h"

#include <QCoreApplication>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QTemporaryDir>
#include <QTimer>

#include <algorithm>
#include <functional>
#include <iostream>
#include <random>

namespace {

constexpr int Stops = 8;
constexpr int ActionsPerStop = 5;

bool check(bool condition, const QString &message)
{
    if (!condition)
        std::cerr << "FAILED: " << message.toStdString() << '\n';
    return condition;
}

bool waitFor(const std::function<bool()> &done, int milliseconds)
{
    QEventLoop loop;
    QTimer poll;
    QObject::connect(&poll, &QTimer::timeout, &loop, [&] { if (done()) loop.quit(); });
    QTimer::singleShot(milliseconds, &loop, &QEventLoop::quit);
    poll.start(2);
    if (!done()) loop.exec();
    return done();
}

bool settled(ImageEditor &editor)
{
    // A command may schedule its render a moment later: idle twice in a row.
    for (int i = 0; i < 2; ++i) {
        if (!waitFor([&] { return editor.hasImage() && !editor.embeddedPreview() && !editor.busy(); }, 60000 * Patience))
            return false;
        QEventLoop loop;
        QTimer::singleShot(5, &loop, &QEventLoop::quit);
        loop.exec();
    }
    return !editor.busy();
}

// One command of the panels, drawn from the seed. Returns its name for a failure's message.
QString act(ImageEditor &editor, std::mt19937 &random)
{
    const auto below = [&random](int n) { return int(random() % unsigned(n)); };
    const auto within = [&below](int low, int high) { return low + below(high - low + 1); };
    static const struct { const char *name; int low, high; } sliders[] = {
        {"contrast", -60, 60}, {"shadows", -70, 70}, {"blacks", -50, 50}, {"highlights", -80, 60}, {"whites", -50, 50},
        {"temperature", 3500, 8000}, {"tint", -40, 40}, {"vibrance", -60, 60}, {"saturation", -40, 40}, {"texture", -40, 60},
        {"clarity", -40, 50}, {"dehaze", -25, 35}, {"grain", 0, 40}, {"denoiseLuminance", 0, 40}, {"denoiseChrominance", 0, 40},
        {"sharpeningAmount", 0, 90}, {"sharpeningMasking", 0, 60}};
    switch (below(13)) {
    case 0: case 1: case 2: case 3: {
        const auto &slider = sliders[size_t(below(int(std::size(sliders))))];
        const int value = below(5) == 0 ? (QString::fromLatin1(slider.name) == QStringLiteral("temperature") ? 5200 : 0) : within(slider.low, slider.high);
        editor.setAdjustment(QString::fromLatin1(slider.name), value);
        return QStringLiteral("%1 %2").arg(QString::fromLatin1(slider.name)).arg(value);
    }
    case 4:
        editor.setAdjustment(QStringLiteral("brightness"), within(-12, 12) / 10.0);
        return QStringLiteral("exposure");
    case 5: {
        // A drag: the lighter preview of a geometry gesture must leave nothing behind.
        editor.beginAdjustmentGesture();
        for (int i = 0; i < 3; ++i)
            editor.geometryControls()->setValue(QStringLiteral("rotation"), within(-50, 50) / 10.0);
        waitFor([&] { return !editor.busy(); }, 20000 * Patience);
        editor.endAdjustmentGesture();
        return QStringLiteral("rotation drag");
    }
    case 6:
        if (below(2)) editor.geometryControls()->turn();
        else editor.geometryControls()->mirror(below(2) == 0);
        return QStringLiteral("turn or mirror");
    case 7:
        if (below(2)) editor.geometryControls()->setCrop(0.1, 0.15, 0.7, 0.6);
        else editor.geometryControls()->resetCrop();
        return QStringLiteral("crop");
    case 8: {
        const int mask = editor.maskControls()->add(below(2) ? QStringLiteral("linear") : QStringLiteral("radial"));
        if (mask >= 0) {
            editor.maskControls()->setValue(mask, QStringLiteral("exposure"), within(-10, 10) / 10.0);
            editor.maskControls()->setValue(mask, QStringLiteral("saturation"), within(-50, 50));
        }
        return QStringLiteral("mask");
    }
    case 9:
        editor.setColorMixer(below(8), within(-40, 40), within(-40, 40), within(-30, 30));
        return QStringLiteral("mixer");
    case 10:
        editor.setColorGrading(below(4), within(0, 359), within(0, 40));
        return QStringLiteral("grading");
    case 11:
        for (int i = within(1, 3); i > 0; --i) editor.undo();
        return QStringLiteral("undo");
    default:
        editor.redo();
        return QStringLiteral("redo");
    }
}

// The preview of the photo's saved recipe, from the file, with nothing kept from the editor.
QImage reference(const QString &photo)
{
    const auto document = Sidecar::read(photo);
    if (!document)
        return {};
    bool automaticWhiteBalance = false;
    QString key;
    const auto options = RawSelection::optionsForFile(photo, &automaticWhiteBalance, &key);
    const auto loaded = ImageLoading::fromDisk(photo, automaticWhiteBalance, options);
    const auto &source = loaded.editProxy.isNull() ? loaded.image : loaded.editProxy;
    if (source.isNull())
        return {};
    const auto longSide = [](const ipr::Size &size) { return double(std::max(size.width, size.height)); };
    const double scale = longSide(source.linearRgba.size()) / longSide(loaded.image.linearRgba.size());
    auto settings = document->settings;
    settings.denoiseBeforeProfile = RawSelection::signedDevelopment(photo);   // of the format, not of the recipe
    return RenderChain::preview(source, settings, false, scale).preview;
}

int differing(const QImage &a, const QImage &b)
{
    if (a.isNull() || a.size() != b.size())
        return -1;
    const QImage x = a.convertToFormat(QImage::Format_RGBA8888), y = b.convertToFormat(QImage::Format_RGBA8888);
    int count = 0;
    for (int row = 0; row < x.height(); ++row) {
        const auto *p = reinterpret_cast<const quint32 *>(x.constScanLine(row)), *q = reinterpret_cast<const quint32 *>(y.constScanLine(row));
        for (int column = 0; column < x.width(); ++column)
            count += p[column] != q[column];
    }
    return count;
}

bool session(const QString &photo, unsigned seed)
{
    std::mt19937 random(seed);
    const QString name = QFileInfo(photo).fileName();
    ImageProvider provider;
    QImage last;
    {
        ImageEditor editor(&provider, nullptr, nullptr, controlledMemory);
        editor.loadImage(QUrl::fromLocalFile(photo));
        if (!check(settled(editor), name + QStringLiteral(": opened"))) return false;
        QStringList done;
        for (int stop = 0; stop < Stops; ++stop) {
            for (int i = 0; i < ActionsPerStop; ++i) {
                done.append(act(editor, random));
                // Some renders run to their end between two commands, others are overtaken.
                if (random() % 3 == 0) waitFor([&] { return !editor.busy(); }, 20000 * Patience);
            }
            if (!check(settled(editor), name + QStringLiteral(": settled"))) return false;
            editor.saveCurrentAdjustments();
            last = provider.image();
            const int gap = differing(last, reference(photo));
            if (!check(gap == 0, QStringLiteral("%1, seed %2, stop %3: %4 pixels differ from the saved recipe, after %5")
                                     .arg(name).arg(seed).arg(stop).arg(gap).arg(done.mid(std::max(0, int(done.size()) - 8)).join(QStringLiteral(", ")))))
                return false;
        }
    }
    // Opened again, the photo shows the same.
    ImageEditor again(&provider, nullptr, nullptr, controlledMemory);
    again.loadImage(QUrl::fromLocalFile(photo));
    return check(settled(again) && differing(provider.image(), last) == 0, name + QStringLiteral(": the same when opened again"));
}

} // namespace

// A hand that does not stop sees the photo follow it, and the release gives the exact preview back.
bool previewsFollowTheHand(const QString &photo)
{
    ImageProvider provider;
    ImageEditor editor(&provider, nullptr, nullptr, controlledMemory);
    editor.loadImage(QUrl::fromLocalFile(photo));
    if (!check(settled(editor), QStringLiteral("opened for the drags"))) return false;
    const QSize size = provider.image().size();
    // A value every 5 ms, never a pause: the previews that came meanwhile, and whether they were light.
    const auto drag = [&](const QString &name, double from, double to, bool *light) {
        int previews = 0;
        QString source = editor.imageSource();
        bool sameSize = true;
        *light = false;
        const auto connection = QObject::connect(&editor, &ImageEditor::previewChanged, &editor, [&] {
            if (editor.imageSource() == source) return;
            source = editor.imageSource();
            ++previews;
            sameSize = sameSize && provider.image().size() == size;
        });
        editor.beginAdjustmentGesture();
        int moves = 0;
        QEventLoop loop;
        constexpr int steps = 400 * Patience;
        QTimer hand;
        QObject::connect(&hand, &QTimer::timeout, &loop, [&] {
            editor.setAdjustment(name, from + (to - from) * moves / double(steps));
            *light = *light || editor.tonePreviewActive();
            // Slow machines have the time they need: until three previews came, or 30 s (more under the sanitizers).
            if (++moves >= steps || previews >= 3) loop.quit();
        });
        hand.start(5);
        QTimer::singleShot(30000 * Patience, &loop, &QEventLoop::quit);
        loop.exec();
        hand.stop();
        if (moves >= steps)   // the hand now rests at the end, the gesture still open
            waitFor([&] { return previews >= 3; }, 30000 * Patience);
        const int during = previews;
        editor.endAdjustmentGesture();
        QObject::disconnect(connection);
        return sameSize ? during : -1;
    };
    bool light = false;
    if (!check(drag(QStringLiteral("brightness"), 0.0, 1.0, &light) >= 3 && light, QStringLiteral("previews come while exposure moves, on fewer pixels")) ||
        !check(!editor.tonePreviewActive() && settled(editor), QStringLiteral("the release leaves the light preview")))
        return false;
    editor.saveCurrentAdjustments();
    if (!check(differing(provider.image(), reference(photo)) == 0, QStringLiteral("and shows the exact preview"))) return false;
    if (!check(drag(QStringLiteral("sharpeningAmount"), 0.0, 120.0, &light) >= 3 && !light,
               QStringLiteral("sharpening keeps the full preview while it moves")) || !check(settled(editor), QStringLiteral("sharpened")))
        return false;
    editor.saveCurrentAdjustments();
    return check(differing(provider.image(), reference(photo)) == 0, QStringLiteral("the sharpened preview is exact"));
}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    QTemporaryDir directory;
    if (!check(directory.isValid(), QStringLiteral("temporary directory"))) return 1;
    QStringList photos;
    if (argc > 1) {
        for (const QString &file : app.arguments().mid(1)) {
            const QString copy = QDir(directory.path()).filePath(QFileInfo(file).fileName());
            if (!check(QFile::copy(file, copy), file + QStringLiteral(": copied"))) return 1;
            photos.append(copy);
        }
    } else {
        // Larger than the preview, so that the proxy and its scale take part.
        QImage image(2300, 1300, QImage::Format_RGBA8888);
        std::mt19937 random(5);
        for (int y = 0; y < image.height(); ++y) {
            auto *row = reinterpret_cast<quint32 *>(image.scanLine(y));
            for (int x = 0; x < image.width(); ++x) {
                const int noise = int(random() % 24);
                row[x] = qRgba(std::min(255, 60 + x / 20 + noise), std::min(255, 40 + y / 12 + noise), std::min(255, 90 + (x + y) / 40), 255);
            }
        }
        const QString photo = QDir(directory.path()).filePath(QStringLiteral("photo.png"));
        if (!check(image.save(photo, "PNG"), QStringLiteral("input written"))) return 1;
        photos.append(photo);
    }
    if (!previewsFollowTheHand(photos.front())) return 1;
    for (const QString &photo : photos)
        for (const unsigned seed : {3u, 17u}) {
            QFile::remove(Sidecar::path(photo));
            if (!session(photo, seed)) return 1;
            std::cout << QFileInfo(photo).fileName().toStdString() << ", seed " << seed << ": " << Stops << " stops identical\n";
        }
    return 0;
}
