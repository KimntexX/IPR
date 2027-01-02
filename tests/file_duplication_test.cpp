#include "FileDuplication.h"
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

QString writeImage(const QString &directory, const QString &name)
{
    QImage image(16, 12, QImage::Format_RGBA8888);
    image.fill(QColor(90, 120, 150));
    const QString path = QDir(directory).filePath(name);
    return image.save(path, "PNG") ? path : QString();
}

QString writeBytes(const QString &directory, const QString &name, const QByteArray &bytes)
{
    const QString path = QDir(directory).filePath(name);
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size() ? path : QString();
}

QByteArray bytesOf(const QString &path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

// No temporary file of IPR's is left behind, whatever happened.
bool noLeftover(const QString &directory)
{
    for (const QString &name : QDir(directory).entryList(QDir::Files))
        if (name.contains(QStringLiteral(".ipr-copy-")))
            return false;
    return true;
}

Sidecar::Document recipe(int contrast)
{
    Sidecar::Document document;
    document.settings.contrast = contrast;
    document.metadata.rating = 3;
    return document;
}

bool names(const QString &directory)
{
    const QString source = QDir(directory).filePath(QStringLiteral("photo.cr2"));
    return check(FileDuplication::copyName(source, 1) == QDir(directory).filePath(QStringLiteral("photo (copie).cr2")),
                 "the first copy is named « (copie) »") &&
           check(FileDuplication::copyName(source, 2) == QDir(directory).filePath(QStringLiteral("photo (copie 2).cr2")),
                 "the next copies are numbered") &&
           check(FileDuplication::copyName(QDir(directory).filePath(QStringLiteral("archive.tar.png")), 1) ==
                     QDir(directory).filePath(QStringLiteral("archive.tar (copie).png")),
                 "only the last suffix follows the mark") &&
           check(FileDuplication::copyName(QDir(directory).filePath(QStringLiteral("sans")), 1) ==
                     QDir(directory).filePath(QStringLiteral("sans (copie)")),
                 "a name without suffix gets none");
}

bool copies(const QString &directory)
{
    // A camera raw is copied byte for byte, whatever its content.
    QByteArray raw("II*\0fake raw bytes", 18);
    raw.append(QByteArray(4096, '\x5a'));
    const QString source = writeBytes(directory, QStringLiteral("IMG_0001.CR2"), raw);
    if (!check(!source.isEmpty(), "raw source written")) return false;
    const FileDuplication::Result first = FileDuplication::duplicate(source, recipe(25));
    if (!check(first.error.isEmpty() && QFileInfo(first.path).fileName() == QStringLiteral("IMG_0001 (copie).CR2"),
               "a raw is copied under the first copy name")) return false;
    if (!check(bytesOf(first.path) == raw && bytesOf(source) == raw, "the copy is exact and the source intact"))
        return false;
    const auto saved = Sidecar::read(first.path);
    if (!check(saved && saved->settings.contrast == 25 && saved->metadata.rating == 3,
               "the copy carries the recipe given")) return false;
    if (!check(!QFileInfo::exists(Sidecar::path(source)), "the source's settings are left alone")) return false;

    const FileDuplication::Result second = FileDuplication::duplicate(source, recipe(30));
    if (!check(QFileInfo(second.path).fileName() == QStringLiteral("IMG_0001 (copie 2).CR2"),
               "a second copy takes the next name")) return false;
    if (!check(Sidecar::read(first.path)->settings.contrast == 25, "an earlier copy is never replaced")) return false;

    // A name is taken by a file, or by the settings of a photo that is gone.
    const QString raster = writeImage(directory, QStringLiteral("été à Paris.png"));
    if (!check(!raster.isEmpty(), "unicode source written")) return false;
    if (!check(!writeBytes(directory, QStringLiteral("été à Paris (copie).png"), "other").isEmpty() &&
               !writeBytes(directory, QStringLiteral("été à Paris (copie 2).png.ipr"), "stale").isEmpty(),
               "taken names written")) return false;
    const FileDuplication::Result unicode = FileDuplication::duplicate(raster, recipe(10));
    if (!check(QFileInfo(unicode.path).fileName() == QStringLiteral("été à Paris (copie 3).png"),
               "names taken by a file or by lone settings are skipped, in a unicode name")) return false;
    if (!check(bytesOf(QDir(directory).filePath(QStringLiteral("été à Paris (copie).png"))) == "other" &&
               bytesOf(QDir(directory).filePath(QStringLiteral("été à Paris (copie 2).png.ipr"))) == "stale",
               "files in the way stay as they were")) return false;
    if (!check(QImage(unicode.path).size() == QSize(16, 12), "the raster copy opens")) return false;
    return check(noLeftover(directory), "no temporary file is left after copies");
}

bool failures(const QString &directory)
{
    const FileDuplication::Result missing =
        FileDuplication::duplicate(QDir(directory).filePath(QStringLiteral("absent.png")), recipe(0));
    if (!check(missing.path.isEmpty() && !missing.error.isEmpty(), "a missing source is reported")) return false;

    const QString source = writeImage(directory, QStringLiteral("cancel.png"));
    const FileDuplication::Result cancelled = FileDuplication::duplicate(source, recipe(0), [] { return true; });
    if (!check(cancelled.path.isEmpty() && !cancelled.error.isEmpty(), "a cancelled copy is reported")) return false;
    if (!check(!QFileInfo::exists(FileDuplication::copyName(source, 1)), "a cancelled copy leaves no copy"))
        return false;
    return check(noLeftover(directory), "a cancelled copy leaves no temporary file");
}

// In the editor: the recipe on screen, unsaved edits included, reaches the copy; the open photo stays.
bool fromEditor(const QString &directory)
{
    const QString source = writeImage(directory, QStringLiteral("open.png"));
    if (!check(!source.isEmpty(), "editor source written")) return false;
    ImageProvider provider;
    ImageEditor editor(&provider, nullptr, nullptr, controlledMemory);
    editor.openFolder(QUrl::fromLocalFile(directory));
    editor.duplicateCurrentImage();
    if (!check(!editor.statusMessage().isEmpty() && !QFileInfo::exists(FileDuplication::copyName(source, 1)),
               "without an open photo nothing is copied, and the status says why")) return false;

    editor.loadImage(QUrl::fromLocalFile(source));
    if (!check(waitFor([&] { return editor.hasImage() && !editor.busy() && !editor.imageSource().isEmpty(); }),
               "photo opened")) return false;
    editor.setAdjustment(QStringLiteral("contrast"), 41);
    editor.setImageSelected(QUrl::fromLocalFile(source), true);
    if (!check(waitFor([&] { return !editor.busy(); }), "the preview settles")) return false;
    editor.duplicateCurrentImage();
    const QString copy = FileDuplication::copyName(source, 1);
    if (!check(waitFor([&] { return editor.statusMessage().contains(QStringLiteral("open (copie).png")); }),
               "the status names the copy")) return false;
    const auto saved = Sidecar::read(copy);
    if (!check(saved && saved->settings.contrast == 41, "the unsaved edit reaches the copy")) return false;
    if (!check(editor.hasImage() && editor.adjustmentValue(QStringLiteral("contrast")) == 41 &&
               editor.selectedImageCount() == 1, "the open photo and the selection stay")) return false;
    return check(noLeftover(directory), "no temporary file after a copy from the editor");
}

} // namespace

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    QTemporaryDir directory;
    if (!check(directory.isValid(), "temporary directory")) return 1;
    const QString path = directory.path();
    for (const QString &name : {QStringLiteral("names"), QStringLiteral("copies"), QStringLiteral("failures"),
                                QStringLiteral("editor")})
        if (!check(QDir(path).mkdir(name), "sub-directory created")) return 1;
    if (!names(QDir(path).filePath(QStringLiteral("names")))) return 1;
    if (!copies(QDir(path).filePath(QStringLiteral("copies")))) return 1;
    if (!failures(QDir(path).filePath(QStringLiteral("failures")))) return 1;
    if (!fromEditor(QDir(path).filePath(QStringLiteral("editor")))) return 1;
    std::cout << "file duplication: ok\n";
    return 0;
}
