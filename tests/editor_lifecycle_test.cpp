#include "imageeditor.h"
#include "controlled_memory.h"
#include "imageprovider.h"
#include "patience.h"
#include "Sidecar.h"
#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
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

bool waitFor(const std::function<bool()> &done, int milliseconds = 8000)
{
    QEventLoop loop;
    QTimer poll;
    QObject::connect(&poll, &QTimer::timeout, &loop, [&] { if (done()) loop.quit(); });
    QTimer::singleShot(milliseconds, &loop, &QEventLoop::quit);
    poll.start(5);
    if (!done()) loop.exec();
    return done();
}

QByteArray bytesOf(const QString &path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

int auditRawLoad(const QString &source, const QString &mode)
{
    const bool cancel = mode == QStringLiteral("cancel");
    if (!cancel && mode != QStringLiteral("complete"))
        return 2;
    QTemporaryDir directory;
    const QString photo = QDir(directory.path()).filePath(QFileInfo(source).fileName());
    if (!check(directory.isValid() && QFile::copy(source, photo), "copy RAW to audit directory"))
        return 2;

    ImageProvider provider;
    auto editor = std::make_unique<ImageEditor>(&provider, nullptr, nullptr, controlledMemory);
    QElapsedTimer timer;
    timer.start();
    editor->loadImage(QUrl::fromLocalFile(photo));
    bool completed = false;
    if (cancel) {
        QEventLoop loop;
        QTimer::singleShot(200, Qt::PreciseTimer, &loop, &QEventLoop::quit);
        loop.exec();
    } else {
        completed = waitFor([&] { return editor->hasImage() && !editor->busy(); }, 150000);
    }
    const auto loadMs = timer.restart();
    const bool busyAtClose = editor->busy();
    const QString statusAtClose = editor->statusMessage();
    editor.reset();
    const bool sidecarWritten = Sidecar::read(photo).has_value();
    const QJsonObject result{{"mode", mode}, {"source", QFileInfo(source).fileName()},
                             {"load_ms", loadMs}, {"destruction_ms", timer.elapsed()},
                             {"busy_at_close", busyAtClose}, {"status_at_close", statusAtClose},
                             {"completed", completed}, {"sidecar_written", sidecarWritten}};
    std::cout << QJsonDocument(result).toJson(QJsonDocument::Compact).toStdString() << '\n';
    return (cancel ? busyAtClose && !sidecarWritten : completed) ? 0 : 1;
}

} // namespace

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    if (argc == 4 && QString::fromLocal8Bit(argv[1]) == QStringLiteral("--raw-load-audit"))
        return auditRawLoad(QString::fromLocal8Bit(argv[2]), QString::fromLocal8Bit(argv[3]));
    {
        ImageProvider provider;
        // No worker has started. Destruction must not wait on an empty future.
        ImageEditor editor(&provider);
    }

    QTemporaryDir directory;
    if (!check(directory.isValid(), "temporary directory")) return 1;
    // Large enough for a render to be running when the editor closes.
    QImage image(1600, 1200, QImage::Format_RGBA8888);
    image.fill(QColor(90, 120, 150));
    const QString photo = QDir(directory.path()).filePath(QStringLiteral("photo.png"));
    if (!check(image.save(photo, "PNG"), "input written")) return 1;
    const QByteArray original = bytesOf(photo);
    const QUrl url = QUrl::fromLocalFile(photo);

    QElapsedTimer timer;
    timer.start();
    {
        // Closed while the photo opens: nothing was edited, so nothing is saved.
        ImageProvider provider;
        ImageEditor editor(&provider, nullptr, nullptr, controlledMemory);
        editor.loadImage(url);
    }
    if (!check(!Sidecar::read(photo), "closing during the opening writes no recipe")) return 1;

    {
        // Closed while an edit renders: the edit is kept, not lost with the render.
        ImageProvider provider;
        ImageEditor editor(&provider, nullptr, nullptr, controlledMemory);
        editor.loadImage(url);
        if (!check(waitFor([&] { return editor.hasImage() && !editor.busy(); }), "photo loads")) return 1;
        editor.setAdjustment(QStringLiteral("clarity"), 40);
        waitFor([&] { return editor.busy(); }, 1000);
    }
    const auto closedDuringRender = Sidecar::read(photo);
    if (!check(closedDuringRender && closedDuringRender->settings.clarity == 40,
               "closing during a render saves the last edit")) return 1;

    const QString exported = QDir(directory.path()).filePath(QStringLiteral("exported.tif"));
    {
        // Closed during an export: it ends, or it leaves no partial file.
        ImageProvider provider;
        ImageEditor editor(&provider, nullptr, nullptr, controlledMemory);
        editor.loadImage(url);
        if (!check(waitFor([&] { return editor.hasImage() && !editor.busy(); }), "photo reloads")) return 1;
        editor.exportImage(QUrl::fromLocalFile(exported), QStringLiteral("TIFF"), 92);
    }
    if (!check(!QFile::exists(exported) || !QImage(exported).isNull(),
               "closing during an export leaves no partial file")) return 1;

    // Under the sanitizers every task runs several times slower: the bound says closing ends.
    if (!check(timer.elapsed() < 8000 * Patience, "closing during a task is bounded")) return 1;
    if (!check(bytesOf(photo) == original, "the photo itself is never written")) return 1;
    std::cout << "editor lifecycle: ok\n";
    return 0;
}
