// The editor's signature commands: the open photo takes a signature as a step of its history, the
// other selected photos in the background; a removal holds against the automatic signature, and
// an export carries what the photo's recipe says.
#include "imageeditor.h"
#include "controlled_memory.h"
#include "imageprovider.h"
#include "PhotoSignature.h"
#include "Sidecar.h"

#include <QDir>
#include <QEventLoop>
#include <QFileInfo>
#include <QGuiApplication>
#include <QImage>
#include <QTemporaryDir>
#include <QTimer>

#include <functional>
#include <iostream>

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

bool awaitLoad(ImageEditor &editor, const QString &path)
{
    editor.loadImage(QUrl::fromLocalFile(path));
    return waitFor([&] { return editor.hasImage() && !editor.busy() && editor.imageSource().size() > 0; });
}

QString writePng(const QString &directory, const QString &name)
{
    QImage image(240, 160, QImage::Format_RGBA8888);
    image.fill(QColor(0, 0, 0, 255));
    const QString path = QDir(directory).filePath(name);
    return image.save(path, "PNG") ? QFileInfo(path).canonicalFilePath() : QString();
}

QString exported(ImageEditor &editor, const QString &target)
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
    QTimer::singleShot(60000, &loop, &QEventLoop::quit);
    editor.exportImage(QUrl::fromLocalFile(target), QStringLiteral("PNG"), 92);
    if (status.isEmpty()) loop.exec();
    QObject::disconnect(connection);
    return status;
}

bool inked(const QString &path)
{
    const QImage image = QImage(path).convertToFormat(QImage::Format_RGB888);
    for (int y = 0; y < image.height(); ++y)
        for (int x = 0; x < image.width(); ++x)
            if (qGray(image.pixel(x, y)) > 60) return true;
    return false;
}

QVariantMap style(const QString &text)
{
    PhotoSignature::Style value;
    value.name = QStringLiteral("Perso");
    value.text = text;
    value.size = 10;
    value.opacity = 100;
    return PhotoSignature::toVariant(value);
}

} // namespace

int main(int argc, char **argv)
{
    QGuiApplication app(argc, argv);
    QTemporaryDir directory;
    if (!check(directory.isValid(), "temporary directory")) return 1;
    const QString open = writePng(directory.path(), QStringLiteral("open.png"));
    const QString other = writePng(directory.path(), QStringLiteral("other.png"));
    const QString third = writePng(directory.path(), QStringLiteral("third.png"));
    if (!check(!open.isEmpty() && !other.isEmpty() && !third.isEmpty(), "photos written")) return 1;

    ImageProvider provider;
    ImageEditor editor(&provider, nullptr, nullptr, controlledMemory);
    if (!check(!editor.signature().value(QStringLiteral("visible")).toBool(), "no photo, no signature")) return 1;
    if (!check(awaitLoad(editor, open), "the photo opens")) return 1;
    if (!check(editor.signature().value(QStringLiteral("state")).toString() == QStringLiteral("automatic")
                   && !editor.signature().value(QStringLiteral("visible")).toBool(),
               "a photo starts unsigned")) return 1;

    // The selection: the open photo at once, the other in the background.
    editor.setImageSelected(QUrl::fromLocalFile(open), true);
    editor.setImageSelected(QUrl::fromLocalFile(other), true);
    int signals_ = 0;
    QObject::connect(&editor, &ImageEditor::signatureChanged, [&] { ++signals_; });
    editor.applySignature(editor.selectedImageUrls(), style(QStringLiteral("© Test")));
    if (!check(editor.signature().value(QStringLiteral("visible")).toBool()
                   && editor.signature().value(QStringLiteral("text")).toString() == QStringLiteral("© Test")
                   && signals_ > 0, "the open photo shows its signature at once")) return 1;
    if (!check(waitFor([&] { return !editor.batchApplying(); })
                   && editor.statusMessage().contains(QStringLiteral("Signature ajoutée")),
               "the selection is signed in the background")) return 1;
    const auto otherSaved = Sidecar::read(other);
    if (!check(otherSaved && otherSaved->settings.signature.state == PhotoSignature::State::Applied
                   && otherSaved->settings.signature.style.text == QStringLiteral("© Test"),
               "the other photo's recipe carries the signature")) return 1;
    editor.saveCurrentAdjustments();
    if (!check(Sidecar::read(open) && Sidecar::read(open)->settings.signature.state == PhotoSignature::State::Applied,
               "the open photo's recipe is saved with it")) return 1;

    // A blank text is refused; a reset keeps the signature; undo and redo follow the history.
    editor.applySignature({open}, style(QStringLiteral("  ")));
    if (!check(editor.signature().value(QStringLiteral("text")).toString() == QStringLiteral("© Test"),
               "a blank signature is refused")) return 1;
    editor.resetAdjustments();
    waitFor([&] { return !editor.busy(); });
    if (!check(editor.signature().value(QStringLiteral("state")).toString() == QStringLiteral("applied"),
               "a reset of the adjustments keeps the signature")) return 1;
    for (int step = 0; step < 3 && editor.signature().value(QStringLiteral("state")).toString()
                                       != QStringLiteral("automatic"); ++step) {
        editor.undo();
        waitFor([&] { return !editor.busy(); });
    }
    if (!check(editor.signature().value(QStringLiteral("state")).toString() == QStringLiteral("automatic"),
               "undo takes the signature off")) return 1;
    editor.redo();
    waitFor([&] { return !editor.busy(); });
    if (!check(editor.signature().value(QStringLiteral("state")).toString() == QStringLiteral("applied"),
               "redo puts it back")) return 1;

    // Removed: unsigned even when every export is signed.
    editor.removeSignature({QUrl::fromLocalFile(open).toString()});
    editor.setAutomaticSignature(PhotoSignature::fromVariant(style(QStringLiteral("AUTO"))));
    if (!check(editor.signature().value(QStringLiteral("state")).toString() == QStringLiteral("removed")
                   && !editor.signature().value(QStringLiteral("visible")).toBool(),
               "a removed signature is not replaced by the automatic one")) return 1;
    const QString cleanExport = QDir(directory.path()).filePath(QStringLiteral("clean.png"));
    if (!check(exported(editor, cleanExport).startsWith(QStringLiteral("Image exportée")) && !inked(cleanExport),
               "the photo exports without signature")) return 1;

    // A photo without its own takes the automatic signature, in the preview and the export.
    if (!check(awaitLoad(editor, third), "a third photo opens")) return 1;
    if (!check(editor.signature().value(QStringLiteral("visible")).toBool()
                   && editor.signature().value(QStringLiteral("text")).toString() == QStringLiteral("AUTO"),
               "the automatic signature is shown")) return 1;
    const QString signedExport = QDir(directory.path()).filePath(QStringLiteral("signed.png"));
    if (!check(exported(editor, signedExport).startsWith(QStringLiteral("Image exportée")) && inked(signedExport),
               "the export carries the automatic signature")) return 1;
    editor.setAutomaticSignature(std::nullopt);
    if (!check(!editor.signature().value(QStringLiteral("visible")).toBool(), "unsigned exports again")) return 1;

    std::cout << "signature editor tests passed\n";
    return 0;
}
