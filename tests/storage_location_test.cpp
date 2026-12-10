#include "StorageLocation.h"
#include "ThumbnailProvider.h"

#include <QDir>
#include <QElapsedTimer>
#include <QGuiApplication>
#include <QImage>
#include <QQuickTextureFactory>
#include <QTemporaryDir>
#include <QThread>
#include <QUrl>

#include <iostream>
#include <memory>

#if defined(Q_OS_WIN)
#include <windows.h>
#endif

namespace {

bool check(bool condition, const char *message)
{
    if (!condition)
        std::cerr << "FAILED: " << message << '\n';
    return condition;
}

// The thumbnail the ribbon would show for this file, with the default loader.
QImage thumbnailOf(ThumbnailProvider &provider, const QString &file)
{
    std::unique_ptr<QQuickImageResponse> response(provider.requestImageResponse(
        QString::fromLatin1(QUrl::toPercentEncoding(file)), QSize(48, 32)));
    bool done = false;
    QObject::connect(response.get(), &QQuickImageResponse::finished, [&done] { done = true; });
    QElapsedTimer clock;
    clock.start();
    while (!done && clock.elapsed() < 10000) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
        QThread::msleep(2);
    }
    std::unique_ptr<QQuickTextureFactory> factory(response->textureFactory());
    return factory ? factory->image() : QImage();
}

bool uniform(const QImage &image)
{
    if (image.isNull())
        return false;
    const QRgb first = image.pixel(0, 0);
    for (int y = 0; y < image.height(); ++y)
        for (int x = 0; x < image.width(); ++x)
            if (image.pixel(x, y) != first)
                return false;
    return true;
}

} // namespace

int main(int argc, char **argv)
{
    QGuiApplication app(argc, argv);
    QTemporaryDir folder;
    if (!check(folder.isValid(), "temporary folder")) return 1;

    if (!check(!StorageLocation::keptOnline(QString()), "no path is not kept online")) return 1;
    if (!check(!StorageLocation::keptOnline(folder.filePath(QStringLiteral("missing.png"))),
               "a missing file is not kept online")) return 1;

    QImage gradient(48, 32, QImage::Format_RGB32);
    for (int y = 0; y < gradient.height(); ++y)
        for (int x = 0; x < gradient.width(); ++x)
            gradient.setPixel(x, y, qRgb(5 * x, 7 * y, 120));
    const QString photo = folder.filePath(QStringLiteral("photo.png"));
    if (!check(gradient.save(photo), "the photo is written")) return 1;
    if (!check(!StorageLocation::keptOnline(photo), "a local file is not kept online")) return 1;
    if (!check(!StorageLocation::keptOnline(folder.path()), "a local folder is not kept online")) return 1;

    {
        ThumbnailProvider provider;
        provider.setActiveFiles({photo});
        if (!check(!uniform(thumbnailOf(provider, photo)), "a local photo gets its thumbnail")) return 1;
    }

#if defined(Q_OS_WIN)
    // A file marked offline stands for one kept online by a drive's client.
    const auto native = reinterpret_cast<const wchar_t *>(QDir::toNativeSeparators(photo).utf16());
    const DWORD attributes = GetFileAttributesW(native);
    if (!check(attributes != INVALID_FILE_ATTRIBUTES &&
               SetFileAttributesW(native, attributes | FILE_ATTRIBUTE_OFFLINE), "the photo is marked offline"))
        return 1;
    const bool keptOnline = StorageLocation::keptOnline(photo);
    QImage online;
    {
        ThumbnailProvider provider;
        provider.setActiveFiles({photo});
        online = thumbnailOf(provider, photo);
    }
    SetFileAttributesW(native, attributes);
    if (!check(keptOnline, "a file marked offline is kept online")) return 1;
    if (!check(uniform(online), "a file kept online gets the plain thumbnail, without being read")) return 1;
#endif

    std::cout << "storage location: all passed\n";
    return 0;
}
