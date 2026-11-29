#include "imageeditor.h"
#include "controlled_memory.h"
#include "imageprovider.h"
#include "Sidecar.h"

#include <QCoreApplication>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QImageReader>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>

#include <algorithm>
#include <array>
#include <cmath>
#include <QTimer>

#include <functional>
#include <iostream>
#include <limits>

namespace {

bool check(bool condition, const char *message)
{
    if (condition)
        return true;
    std::cerr << "FAILED: " << message << '\n';
    return false;
}

bool waitFor(const std::function<bool()> &done, int milliseconds = 60000)
{
    QEventLoop loop;
    QTimer poll;
    QObject::connect(&poll, &QTimer::timeout, &loop, [&] { if (done()) loop.quit(); });
    QTimer::singleShot(milliseconds, &loop, &QEventLoop::quit);
    poll.start(10);
    if (!done()) loop.exec();
    return done();
}

bool settled(ImageEditor &editor)
{
    return waitFor([&] { return !editor.busy(); });
}

bool awaitLoad(ImageEditor &editor, const QString &path, int milliseconds = 60000)
{
    editor.loadImage(QUrl::fromLocalFile(path));
    return waitFor([&] { return editor.hasImage() && !editor.busy() && editor.imageSource().size() > 0; }, milliseconds);
}

// A horizontal ramp on red and a vertical one on green, opaque.
QString writeImage(const QString &directory, const QString &name, int width, int height)
{
    QImage image(width, height, QImage::Format_RGBA8888);
    for (int y = 0; y < height; ++y)
        for (int x = 0; x < width; ++x)
            image.setPixelColor(x, y, QColor(40 + 180 * x / width, 40 + 180 * y / height, 120, 255));
    const QString path = QDir(directory).filePath(name);
    return image.save(path, "PNG") ? QFileInfo(path).canonicalFilePath() : QString();
}

// A horizon leaning by this many degrees, clockwise.
QString writeHorizon(const QString &directory, const QString &name, double degrees)
{
    QImage image(1200, 800, QImage::Format_RGBA8888);
    const double slope = std::tan(degrees * 3.14159265358979323846 / 180.0);
    for (int y = 0; y < image.height(); ++y)
        for (int x = 0; x < image.width(); ++x) {
            const bool below = y > 400.0 + (x - 600.0) * slope;
            image.setPixelColor(x, y, below ? QColor(40, 60, 90, 255) : QColor(210, 220, 235, 255));
        }
    const QString path = QDir(directory).filePath(name);
    return image.save(path, "PNG") ? QFileInfo(path).canonicalFilePath() : QString();
}

QByteArray bytesOf(const QString &path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

// Awaits the end of the export, whose result the status message tells.
QString exported(ImageEditor &editor, const QString &target, const QString &format, int milliseconds = 30000)
{
    QString status;
    QEventLoop loop;
    const auto connection = QObject::connect(&editor, &ImageEditor::statusMessageChanged, &loop, [&] {
        const QString message = editor.statusMessage();
        if (message.startsWith(QStringLiteral("Image exportée")) || message.startsWith(QStringLiteral("Échec"))) {
            status = message;
            loop.quit();
        }
    });
    QTimer::singleShot(milliseconds, &loop, &QEventLoop::quit);
    editor.exportImage(QUrl::fromLocalFile(target), format, 92);
    if (status.isEmpty())
        loop.exec();
    QObject::disconnect(connection);
    return status;
}

QJsonObject comparePreview(const QImage &preview, const QImage &exportedImage)
{
    if (preview.isNull() || exportedImage.isNull())
        return {};
    const auto reduced = exportedImage.scaled(preview.size(), Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    std::array<qint64, 256> histogram{};
    qint64 samples = 0;
    qint64 alphaMismatch = 0;
    for (int y = 0; y < preview.height(); ++y) {
        for (int x = 0; x < preview.width(); ++x) {
            const QRgb a = preview.pixel(x, y), b = reduced.pixel(x, y);
            alphaMismatch += (qAlpha(a) != qAlpha(b));
            if (qAlpha(a) != 255 || qAlpha(b) != 255)
                continue;
            ++samples;
            ++histogram[std::max({std::abs(qRed(a) - qRed(b)), std::abs(qGreen(a) - qGreen(b)),
                                  std::abs(qBlue(a) - qBlue(b))})];
        }
    }
    if (samples == 0)
        return {};
    qint64 accumulated = 0;
    int p95 = 0;
    for (; p95 < int(histogram.size()) - 1; ++p95) {
        accumulated += histogram[p95];
        if (accumulated >= 0.95 * double(samples)) break;
    }
    return {{QStringLiteral("opaquePixels"), samples}, {QStringLiteral("alphaMismatchPixels"), alphaMismatch},
            {QStringLiteral("maxChannelP95Dn8"), p95},
            {QStringLiteral("previewSize"), QStringLiteral("%1x%2").arg(preview.width()).arg(preview.height())},
            {QStringLiteral("exportSize"), QStringLiteral("%1x%2").arg(exportedImage.width()).arg(exportedImage.height())}};
}

int photoAudit(const QString &source, const QString &destination)
{
    constexpr int decodeTimeout = 240000;
    constexpr int exportTimeout = 120000;
    QTemporaryDir scratch;
    if (!scratch.isValid() || !QDir().mkpath(destination))
        return 2;
    const QString copy = QDir(scratch.path()).filePath(QFileInfo(source).fileName());
    if (!check(QFile::copy(source, copy), "audit source copied to scratch"))
        return 2;
    ImageProvider provider;
    ImageEditor editor(&provider, nullptr, nullptr, controlledMemory);
    const QDir output(destination);
    if (!check(awaitLoad(editor, copy, decodeTimeout), "audit RAW loads")) {
        std::cerr << editor.statusMessage().toStdString() << '\n';
        return 2;
    }
    const int mask = editor.addLocalMask(QStringLiteral("radial"));
    if (!check(mask >= 0 && settled(editor), "audit mask created"))
        return 2;
    editor.setLocalMaskShape(mask, 0, {{QStringLiteral("center"), QVariantList{0.43, 0.52}},
                                     {QStringLiteral("radiusX"), 0.18}, {QStringLiteral("radiusY"), 0.15}});
    editor.setLocalMaskValue(mask, QStringLiteral("exposure"), 0.7);
    if (!check(settled(editor), "audit mask rendered"))
        return 2;
    editor.setGeometryValue(QStringLiteral("rotation"), 11);
    editor.setGeometryValue(QStringLiteral("vertical"), 12);
    editor.setGeometryCrop(0.09, 0.08, 0.82, 0.84);
    if (!check(settled(editor), "audit geometry rendered"))
        return 2;
    const auto masked = provider.image();
    editor.saveCurrentAdjustments();
    const auto saved = Sidecar::read(copy);
    const bool maskPersisted = saved && saved->settings.localMasks.size() == 1;
    const QString maskedPath = output.filePath(QStringLiteral("masked.png"));
    if (!check(exported(editor, maskedPath, QStringLiteral("PNG"), exportTimeout).startsWith(QStringLiteral("Image exportée")),
               "audit masked PNG exported"))
        return 2;
    editor.setLocalMaskVisible(mask, false);
    if (!check(settled(editor), "audit unmasked image rendered"))
        return 2;
    const auto plain = provider.image();
    const QString plainPath = output.filePath(QStringLiteral("plain.png"));
    if (!check(exported(editor, plainPath, QStringLiteral("PNG"), exportTimeout).startsWith(QStringLiteral("Image exportée")),
               "audit unmasked PNG exported"))
        return 2;
    if (!masked.save(output.filePath(QStringLiteral("masked-preview.png"))) ||
        !plain.save(output.filePath(QStringLiteral("plain-preview.png"))))
        return 2;
    const QJsonObject report{{QStringLiteral("source"), QFileInfo(source).fileName()},
                             {QStringLiteral("maskPersisted"), maskPersisted},
                             {QStringLiteral("masked"), comparePreview(masked, QImage(maskedPath))},
                             {QStringLiteral("plain"), comparePreview(plain, QImage(plainPath))}};
    QFile evidence(output.filePath(QStringLiteral("geometry.json")));
    return evidence.open(QIODevice::WriteOnly | QIODevice::NewOnly) &&
           evidence.write(QJsonDocument(report).toJson()) > 0 ? 0 : 2;
}

} // namespace

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    if (argc == 4 && QString::fromLocal8Bit(argv[1]) == QStringLiteral("--photo-audit"))
        return photoAudit(QString::fromLocal8Bit(argv[2]), QString::fromLocal8Bit(argv[3]));
    QTemporaryDir directory;
    if (!check(directory.isValid(), "temporary directory")) return 1;
    const QString photo = writeImage(directory.path(), QStringLiteral("photo.png"), 120, 80);
    const QString other = writeImage(directory.path(), QStringLiteral("other.png"), 120, 80);
    if (!check(!photo.isEmpty() && !other.isEmpty(), "inputs written")) return 1;
    const QByteArray photoBytes = bytesOf(photo);

    ImageProvider provider;
    ImageEditor editor(&provider, nullptr, nullptr, controlledMemory);
    if (!check(awaitLoad(editor, photo), "photo loads")) return 1;
    const QImage neutralPreview = provider.image();
    if (!check(editor.geometry().value("identity").toBool() && editor.geometry().value("canvasWidth").toInt() == 120,
               "a photo opens with a neutral geometry")) return 1;
    if (!check(neutralPreview.size() == QSize(120, 80), "the neutral preview has the photo's size")) return 1;

    // A quarter turn: the canvas, the preview and the original turn.
    editor.turnGeometry();
    if (!check(settled(editor) && provider.image().size() == QSize(80, 120), "a turn swaps the preview's sides")) return 1;
    if (!check(provider.originalImage().size() == QSize(80, 120), "the original turns with it, to stay comparable")) return 1;
    if (!check(editor.geometry().value("canvasWidth").toInt() == 80, "the panel reads the turned canvas")) return 1;
    if (!check(editor.historySteps().size() == 2 && editor.canUndo(), "a turn is a history step")) return 1;
    editor.undo();
    if (!check(settled(editor) && provider.image() == neutralPreview, "undoing the turn gives the same preview back")) return 1;
    if (!check(editor.geometry().value("identity").toBool(), "and the same geometry")) return 1;

    // Within a gesture the original waits for the release: a drag stays fast.
    editor.beginAdjustmentGesture();
    editor.turnGeometry();
    if (!check(settled(editor) && provider.image().size() == QSize(80, 120) &&
               provider.originalImage().size() == QSize(120, 80), "a gesture does not render the original")) return 1;
    editor.endAdjustmentGesture();
    if (!check(settled(editor) && provider.originalImage().size() == QSize(80, 120), "its release does")) return 1;
    editor.undo();
    if (!check(settled(editor) && provider.originalImage().size() == QSize(120, 80), "and an undo follows")) return 1;

    // A crop: the preview shows it, the edit view shows the whole canvas.
    editor.setGeometryCrop(0.25, 0.25, 0.5, 0.5);
    if (!check(settled(editor) && provider.image().size() == QSize(60, 40), "the preview shows the crop")) return 1;
    if (!check(provider.originalImage().size() == QSize(60, 40), "the original shows the same frame")) return 1;
    const qsizetype stepsBeforeView = editor.historySteps().size();
    editor.setCropEditing(true);
    if (!check(settled(editor) && provider.image().size() == QSize(120, 80), "editing the crop shows the whole canvas")) return 1;
    if (!check(provider.originalImage().size() == QSize(120, 80), "the original too")) return 1;
    if (!check(editor.historySteps().size() == stepsBeforeView, "showing the canvas is no history step")) return 1;
    editor.setCropEditing(false);
    if (!check(settled(editor) && provider.image().size() == QSize(60, 40), "leaving the edit view shows the crop again")) return 1;

    // A rotation leaves empty zones, reported to the panel and transparent.
    editor.resetGeometryCrop();
    editor.setGeometryValue(QStringLiteral("rotation"), 15);
    if (!check(settled(editor) && editor.geometry().value("emptyZones").toBool(), "a rotation reports empty zones")) return 1;
    const QImage rotated = provider.image();
    if (!check(rotated.size() == QSize(120, 80) && qAlpha(rotated.pixel(0, 0)) == 0, "they are transparent")) return 1;
    if (!check(qAlpha(rotated.pixel(60, 40)) == 255, "the image stays opaque")) return 1;
    if (!check(editor.histogram().size() == 4, "the histogram is computed")) return 1;

    // The constraint removes them by cropping, not by filling.
    editor.setGeometryConstrain(true);
    if (!check(settled(editor) && !editor.geometry().value("emptyZones").toBool() &&
               editor.geometry().value("hasCrop").toBool(), "the constraint brings the crop on the image")) return 1;
    const QImage constrained = provider.image();
    if (!check(constrained.width() < 120 && qAlpha(constrained.pixel(0, 0)) == 255, "no empty corner remains")) return 1;
    editor.setGeometryConstrain(false);
    editor.resetGeometryCrop();
    if (!check(settled(editor) && editor.geometry().value("emptyZones").toBool(), "without it the empty zones return")) return 1;

    // Export: the formats with transparency keep it, the others say what they do.
    const QString png = QDir(directory.path()).filePath(QStringLiteral("out.png"));
    QString status = exported(editor, png, QStringLiteral("PNG"));
    if (!check(status.startsWith(QStringLiteral("Image exportée")) && !status.contains(QStringLiteral("zones vides")),
               "a PNG exports silently")) return 1;
    const QImage pngImage(png);
    if (!check(pngImage.size() == QSize(120, 80) && qAlpha(pngImage.pixel(0, 0)) == 0, "with its transparency")) return 1;
    const QString jpeg = QDir(directory.path()).filePath(QStringLiteral("out.jpg"));
    status = exported(editor, jpeg, QStringLiteral("JPEG"));
    if (!check(status.contains(QStringLiteral("zones vides")), "a JPEG tells its empty zones are black")) return 1;
    const QImage jpegImage(jpeg);
    if (!check(!jpegImage.isNull() && qRed(jpegImage.pixel(1, 1)) < 16 && qGreen(jpegImage.pixel(1, 1)) < 16,
               "and they are black, not repeated pixels")) return 1;

    editor.setGeometryCrop(0.5, 0.5, 0.5, 0.5);
    const QString tiff = QDir(directory.path()).filePath(QStringLiteral("crop.tif"));
    status = exported(editor, tiff, QStringLiteral("TIFF"));
    QImageReader reader(tiff);
    if (!check(reader.size() == QSize(60, 40), "an export is cut to the crop")) return 1;

    // Reopening brings the geometry back.
    if (!check(settled(editor), "the preview settles")) return 1;
    editor.saveCurrentAdjustments();
    const auto saved = Sidecar::read(photo);
    if (!check(saved && saved->settings.geometry.rotation == 15.f && saved->settings.geometry.cropWidth == 0.5,
               "the geometry is saved in the sidecar")) return 1;
    if (!check(awaitLoad(editor, other) && editor.geometry().value("identity").toBool(),
               "another photo has its own geometry")) return 1;
    editor.setAdjustment(QStringLiteral("contrast"), 30);
    if (!check(settled(editor), "the other photo renders")) return 1;
    editor.copyAdjustments();
    if (!check(awaitLoad(editor, photo) && editor.geometry().value("rotation").toDouble() == 15,
               "reopening a photo restores its geometry")) return 1;
    if (!check(provider.image().size() == QSize(60, 40), "and its crop")) return 1;

    // Pasting edits leaves the framing of the target.
    editor.pasteAdjustments();
    if (!check(settled(editor) && editor.geometry().value("rotation").toDouble() == 15 &&
               editor.adjustmentValue(QStringLiteral("contrast")) == 30, "a paste keeps the target's framing")) return 1;

    // Removing a step of the history replays around the geometry.
    editor.setGeometryValue(QStringLiteral("rotation"), 0);
    if (!check(settled(editor), "the rotation is cleared")) return 1;
    editor.resetGeometry();
    if (!check(settled(editor) && editor.geometry().value("identity").toBool(), "the panel's reset clears everything")) return 1;
    if (!check(provider.image().size() == QSize(120, 80), "and the preview follows")) return 1;

    // Invalid values change nothing.
    editor.setGeometryValue(QStringLiteral("rotation"), std::numeric_limits<double>::quiet_NaN());
    editor.setGeometryValue(QStringLiteral("nothing"), 5);
    editor.setGeometryCrop(std::numeric_limits<double>::quiet_NaN(), 0, 1, 1);
    if (!check(editor.geometry().value("identity").toBool(), "invalid commands change nothing")) return 1;
    editor.setGeometryValue(QStringLiteral("scale"), 1000);
    if (!check(editor.geometry().value("scale").toInt() == 150, "values are bounded")) return 1;

    // Straightening proposes from the photo's lines, and says why when it does not.
    editor.setGeometryValue(QStringLiteral("scale"), 100);
    if (!check(settled(editor), "the scale is back")) return 1;
    const QVariantMap before = editor.geometry();
    QString lastError;
    int errors = 0;
    QObject::connect(&editor, &ImageEditor::errorReported, &editor, [&](const QString &message) {
        ++errors;
        lastError = message;
    });
    editor.proposeStraightening(QStringLiteral("level"));
    if (!check(errors == 1 && lastError == editor.statusMessage(), "a ramp has no line: refused, and reported")) return 1;
    if (!check(editor.geometry() == before, "a refusal changes nothing")) return 1;
    editor.proposeStraightening(QStringLiteral("level"));
    if (!check(errors == 2, "each refused click is reported")) return 1;
    if (!check(editor.statusMessage().contains(QStringLiteral("aucune proposition")), "and it says so")) return 1;
    editor.proposeStraightening(QStringLiteral("nothing"));
    if (!check(editor.geometry() == before, "an unknown mode does nothing")) return 1;
    {
        ImageProvider emptyProvider;
        ImageEditor empty(&emptyProvider, nullptr, nullptr, controlledMemory);
        int emptyErrors = 0;
        QObject::connect(&empty, &ImageEditor::errorReported, &empty, [&] { ++emptyErrors; });
        empty.proposeStraightening(QStringLiteral("level"));
        if (!check(emptyErrors == 1, "without a photo: reported")) return 1;
        if (!check(empty.statusMessage().contains(QStringLiteral("aucune proposition")), "and it says so")) return 1;
        empty.exportImage(QUrl::fromLocalFile(QStringLiteral("x.png")), QStringLiteral("PNG"), 90);
        if (!check(emptyErrors == 2, "an export without a photo is reported")) return 1;
    }

    const QString horizon = writeHorizon(directory.path(), QStringLiteral("horizon.png"), 3.0);
    const QByteArray horizonBytes = bytesOf(horizon);
    if (!check(!horizon.isEmpty() && awaitLoad(editor, horizon), "the horizon loads")) return 1;
    editor.setGeometryValue(QStringLiteral("scale"), 110);
    const int errorsBefore = errors;
    editor.proposeStraightening(QStringLiteral("level"));
    if (!check(errors == errorsBefore, "a horizon gets a proposal, not an error")) return 1;
    if (!check(settled(editor), "the proposal renders")) return 1;
    if (!check(std::abs(editor.geometry().value("rotation").toDouble() + 3.0) < 0.1, "the proposal levels it")) return 1;
    if (!check(editor.geometry().value("scale").toInt() == 110, "the rest of the geometry stays")) return 1;
    if (!check(editor.statusMessage().contains(QStringLiteral("Redressement proposé")), "and it says what happened")) return 1;
    if (!check(bytesOf(horizon) == horizonBytes, "the horizon is never written")) return 1;
    for (const char *mode : {"vertical", "full"}) {
        editor.resetGeometry();
        if (!check(settled(editor), "reset before a mode")) return 1;
        editor.proposeStraightening(QString::fromLatin1(mode));
        if (!check(settled(editor) && std::abs(editor.geometry().value("rotation").toDouble() + 3.0) < 0.1, mode)) return 1;
    }
    editor.resetGeometry();
    if (!check(settled(editor), "reset")) return 1;

    editor.beginAdjustmentGesture();
    editor.setGeometryValue(QStringLiteral("rotation"), 11);
    if (!check(editor.geometryPreviewActive() && settled(editor), "geometry gesture publishes a fast preview")) return 1;
    const auto displaySize = provider.image().size();
    editor.endAdjustmentGesture();
    if (!check(!editor.geometryPreviewActive() && settled(editor), "release restores normal rendering")) return 1;
    if (!check(provider.image().size() == displaySize, "fast geometry keeps displayed pixel dimensions stable")) return 1;
    editor.undo();
    if (!check(settled(editor) && editor.geometry().value("rotation").toDouble()==0,
               "geometry gesture has one history step")) return 1;

    if (!check(bytesOf(photo) == photoBytes, "the photo is never written")) return 1;
    std::cout << "editor geometry: ok\n";
    return 0;
}
