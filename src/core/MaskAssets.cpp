#include "MaskAssets.h"

#include <QBuffer>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QImage>
#include <QSaveFile>

#include <cstring>
#include <map>

namespace MaskAssets {
namespace {
// An asset larger than this is refused rather than read into memory.
constexpr qint64 largestAssetBytes = 256ll * 1024 * 1024;

QString digest(const QByteArray &bytes)
{
    return QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex());
}

QString assetPath(const QString &photo, const QString &name)
{
    return QDir(folder(photo)).filePath(name + QStringLiteral(".png"));
}

void fail(QString *error, const QString &message)
{
    if (error)
        *error = message;
}
} // namespace

QString folder(const QString &photo)
{
    return photo + QStringLiteral(".ipr-data");
}

QString store(const QString &photo, const ipr::Image &mask, QString *error)
{
    if (photo.isEmpty() || mask.empty() || mask.depth() != ipr::Depth::U8 || mask.channels() != 1) {
        fail(error, QStringLiteral("A photo and a mask of one 8-bit channel are required")); // i18n: ignore
        return {};
    }
    QImage grey(mask.width(), mask.height(), QImage::Format_Grayscale8);
    if (grey.isNull()) {
        fail(error, QStringLiteral("Not enough memory for the mask"));
        return {};
    }
    for (int y = 0; y < mask.height(); ++y)
        std::memcpy(grey.scanLine(y), mask.row<std::uint8_t>(y), size_t(mask.width()));
    QByteArray bytes;
    QBuffer buffer(&bytes);
    if (!buffer.open(QIODevice::WriteOnly) || !grey.save(&buffer, "PNG")) {
        fail(error, QStringLiteral("The mask could not be encoded"));
        return {};
    }
    const QString name = digest(bytes);
    const QString path = assetPath(photo, name);
    if (QFile::exists(path))
        return name;
    if (!QDir().mkpath(folder(photo))) {
        fail(error, QStringLiteral("The folder %1 could not be created").arg(folder(photo)));
        return {};
    }
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() || !file.commit()) {
        fail(error, QStringLiteral("The mask could not be written to %1").arg(path));
        return {};
    }
    return name;
}

std::shared_ptr<const ipr::Image> load(const QString &photo, const QString &name)
{
    if (photo.isEmpty() || !LocalAdjustments::validAssetName(name))
        return {};
    QFile file(assetPath(photo, name));
    if (!file.open(QIODevice::ReadOnly) || file.size() > largestAssetBytes)
        return {};
    const QByteArray bytes = file.readAll();
    if (digest(bytes) != name)
        return {};
    QImage grey;
    if (!grey.loadFromData(bytes, "PNG"))
        return {};
    grey = grey.convertToFormat(QImage::Format_Grayscale8);
    if (grey.isNull())
        return {};
    auto pixels = std::make_shared<ipr::Image>(ipr::Image::create({grey.width(), grey.height()}, ipr::Depth::U8, 1));
    for (int y = 0; y < grey.height(); ++y)
        std::memcpy(pixels->mutableRow<std::uint8_t>(y), grey.constScanLine(y), size_t(grey.width()));
    return pixels;
}

bool attach(const QString &photo, LocalAdjustments::Masks &masks)
{
    std::map<QString, std::shared_ptr<const ipr::Image>> loaded;
    for (const QString &name : LocalAdjustments::objectAssets(masks))
        loaded[name] = load(photo, name);
    LocalAdjustments::attachObjectPixels(masks, [&](const QString &name) {
        const auto found = loaded.find(name);
        return found == loaded.end() ? nullptr : found->second;
    });
    return !LocalAdjustments::objectMissing(masks);
}

bool attach(const QString &photo, Retouch::Operations &retouches)
{
    std::map<QString, std::shared_ptr<const ipr::Image>> loaded;
    for (const QString &name : Retouch::objectAssets(retouches))
        loaded[name] = load(photo, name);
    Retouch::attachObjectPixels(retouches, [&](const QString &name) {
        const auto found = loaded.find(name);
        return found == loaded.end() ? nullptr : found->second;
    });
    return !Retouch::objectMissing(retouches);
}

} // namespace MaskAssets
