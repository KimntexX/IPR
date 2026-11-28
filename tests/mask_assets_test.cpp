// Object mask assets beside the sidecar (B5 D4): stored by digest, verified on reading.
#include "MaskAssets.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QTemporaryDir>

#include <cstring>
#include <iostream>

namespace {
bool passed = true;

void check(bool condition, const char *message)
{
    if (!condition) {
        std::cerr << "FAILED: " << message << '\n';
        passed = false;
    }
}

ipr::Image pattern(int width, int height)
{
    ipr::Image image = ipr::Image::create({width, height}, ipr::Depth::U8, 1);
    for (int y = 0; y < height; ++y)
        for (int x = 0; x < width; ++x)
            image.mutableRow<std::uint8_t>(y)[x] = std::uint8_t((x * 7 + y * 13) % 256);
    return image;
}

bool same(const ipr::Image &a, const ipr::Image &b)
{
    if (a.size() != b.size())
        return false;
    for (int y = 0; y < a.height(); ++y)
        if (std::memcmp(a.row<std::uint8_t>(y), b.row<std::uint8_t>(y), size_t(a.width())) != 0)
            return false;
    return true;
}
} // namespace

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    QTemporaryDir directory;
    check(directory.isValid(), "temporary folder");
    const QString photo = QDir(directory.path()).filePath(QStringLiteral("photo é.CR3"));
    check(MaskAssets::folder(photo) == photo + ".ipr-data", "the folder sits beside the photo");

    const ipr::Image mask = pattern(37, 21);
    QString error;
    const QString name = MaskAssets::store(photo, mask, &error);
    check(LocalAdjustments::validAssetName(name) && error.isEmpty(), "a mask is stored under its digest");
    const QString file = QDir(MaskAssets::folder(photo)).filePath(name + ".png");
    check(QFile::exists(file), "the asset is a PNG in the folder");
    check(MaskAssets::store(photo, mask) == name, "the same mask keeps the same name");
    check(MaskAssets::store(photo, pattern(37, 22)) != name, "another mask gets another name");
    const auto loaded = MaskAssets::load(photo, name);
    check(loaded && same(*loaded, mask), "the pixels read back exactly");

    LocalAdjustments::Shape object;
    object.kind = LocalAdjustments::Kind::Object;
    object.objectAsset = name;
    LocalAdjustments::Mask holder;
    holder.shapes.push_back(object);
    LocalAdjustments::Masks masks{holder};
    check(MaskAssets::attach(photo, masks) && masks[0].shapes[0].objectPixels, "attach finds the asset");
    check(!MaskAssets::attach(photo + "x", masks) && !masks[0].shapes[0].objectPixels,
          "another photo does not see this asset");

    {
        QFile edited(file);
        check(edited.open(QIODevice::Append) && edited.write("x", 1) == 1, "edit the asset");
    }
    check(!MaskAssets::load(photo, name), "an edited asset is lost, not misread");
    check(!MaskAssets::load(photo, QString(64, QLatin1Char('0'))), "a missing asset is lost");
    check(!MaskAssets::load(photo, QStringLiteral("../x")), "a name that is not a digest is refused");

    error.clear();
    check(MaskAssets::store(photo, ipr::Image::zeros({4, 4}, ipr::Depth::F32, 1), &error).isEmpty() && !error.isEmpty(),
          "only one 8-bit channel is stored");
    check(MaskAssets::store(QString(), mask).isEmpty() && MaskAssets::store(photo, ipr::Image()).isEmpty(),
          "a photo and a mask are required");

    if (passed)
        std::cout << "mask assets: ok\n";
    return passed ? 0 : 1;
}
