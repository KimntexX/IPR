// The photo signature: its style and place, its drawing on an export, its place in a recipe and
// a sidecar, the user's library of signatures, and the exports that carry it.
#include "EditSession.h"
#include "ExportService.h"
#include "ImageImporter.h"
#include "PhotoSignature.h"
#include "RecipeCodec.h"
#include "Sidecar.h"
#include "SignatureLibrary.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QImage>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>

#include <algorithm>
#include <cmath>
#include <iostream>

namespace {

bool check(bool condition, const char *message)
{
    if (condition)
        return true;
    std::cerr << "FAILED: " << message << '\n';
    return false;
}

PhotoSignature::Style whiteText(PhotoSignature::Anchor anchor = PhotoSignature::Anchor::BottomRight)
{
    PhotoSignature::Style style;
    style.name = QStringLiteral("Perso");
    style.text = QStringLiteral("SIGNATURE");
    style.size = 8;
    style.margin = 3;
    style.opacity = 100;
    style.shadow = false;
    style.anchor = anchor;
    return style;
}

// The box of the pixels brighter than `threshold` in an image on a black ground.
QRect inkBox(const QImage &image, int threshold = 60)
{
    QRect box;
    const QImage rgb = image.convertToFormat(QImage::Format_RGB888);
    for (int y = 0; y < rgb.height(); ++y)
        for (int x = 0; x < rgb.width(); ++x)
            if (qGray(rgb.pixel(x, y)) > threshold)
                box = box.united(QRect(x, y, 1, 1));
    return box;
}

int brightest(const QImage &image)
{
    int value = 0;
    const QImage rgb = image.convertToFormat(QImage::Format_RGB888);
    for (int y = 0; y < rgb.height(); ++y)
        for (int x = 0; x < rgb.width(); ++x)
            value = std::max(value, qGray(rgb.pixel(x, y)));
    return value;
}

QImage black(int width, int height, QImage::Format format = QImage::Format_RGB888)
{
    QImage image(width, height, format);
    image.fill(QColor(0, 0, 0));
    return image;
}

bool styleTests()
{
    using namespace PhotoSignature;
    Style wild;
    wild.text = QStringLiteral("a\r\nb  c");
    wild.size = 1000;
    wild.margin = -4;
    wild.opacity = 0;
    wild.color = QColor();
    bound(wild);
    if (!check(wild.text == QStringLiteral("a  b  c") && wild.size == MaximumSize && wild.margin == 0
                   && wild.opacity == MinimumOpacity && wild.color == QColor(255, 255, 255),
               "a style is brought within its ranges, its spaces kept")) return false;
    if (!check(!drawable(Style{}) && drawable(whiteText()), "a blank text draws nothing")) return false;

    const Style style = whiteText(Anchor::Top);
    if (!check(fromVariant(toVariant(style)) == style, "a style survives its QML form")) return false;
    if (!check(fromVariant({{QStringLiteral("anchor"), 42}}).anchor == Anchor::BottomRight
                   && fromVariant({{QStringLiteral("color"), QStringLiteral("#80ff0000")}}).color == QColor(255, 0, 0),
               "an anchor out of range and a colour with alpha are bounded")) return false;

    Mark applied{State::Applied, style};
    if (!check(decode(*encode(applied)) == applied, "an applied mark survives its recipe form")) return false;
    Mark removed{State::Removed, {}};
    if (!check(decode(*encode(removed)) == removed && !encode(Mark{}).has_value() && decode({}) == Mark{},
               "a removed mark is kept, an automatic one is absent")) return false;

    const std::optional<Style> automatic = whiteText(Anchor::Center);
    if (!check(effective(applied, automatic) == style, "a photo's own signature wins")) return false;
    if (!check(!effective(removed, automatic), "a removed signature stays removed when exports are signed"))
        return false;
    if (!check(effective(Mark{}, automatic) == automatic && !effective(Mark{}, std::nullopt),
               "a photo without its own takes the automatic one, if any")) return false;

    if (!check(alignment(Anchor::TopLeft) == (Qt::AlignLeft | Qt::AlignTop)
                   && alignment(Anchor::Center) == (Qt::AlignHCenter | Qt::AlignVCenter)
                   && alignment(Anchor::BottomRight) == (Qt::AlignRight | Qt::AlignBottom),
               "the nine anchors map to Qt's alignments")) return false;
    const QRectF area = frame(whiteText(), QSize(400, 200));
    if (!check(qFuzzyCompare(area.left(), 6.0) && qFuzzyCompare(area.right(), 394.0)
                   && qFuzzyCompare(pixelSize(whiteText(), QSize(200, 400)), 16.0),
               "sizes follow the shorter side, whatever the orientation")) return false;
    return true;
}

bool drawingTests()
{
    using namespace PhotoSignature;
    QImage small = black(400, 300);
    draw(small, whiteText());
    const QRect ink = inkBox(small);
    // 8 % of 300 px is a 24 px font; the margin, 3 %, is 9 px.
    if (!check(!ink.isEmpty() && ink.right() >= 380 && ink.bottom() >= 280 && ink.top() > 150,
               "the text is drawn in its corner")) return false;
    if (!check(ink.right() <= 400 - 9 && ink.bottom() <= 300 - 9, "the margin is kept")) return false;

    QImage large = black(800, 600);
    draw(large, whiteText());
    const QRect largeInk = inkBox(large);
    // Within 5 %: glyphs are hinted differently at 24 and 48 px, more so on macOS.
    const auto twice = [](int large, int small) { return std::abs(large - 2 * small) <= std::max(6.0, 0.05 * large); };
    if (!check(twice(largeInk.width(), ink.width()) && twice(largeInk.height(), ink.height()),
               "the signature keeps its proportions at another size")) {
        std::cerr << "ink " << ink.width() << 'x' << ink.height() << ", twice as large "
                  << largeInk.width() << 'x' << largeInk.height() << '\n';
        return false;
    }

    QImage topLeft = black(400, 300);
    draw(topLeft, whiteText(Anchor::TopLeft));
    const QRect topInk = inkBox(topLeft);
    if (!check(!topInk.isEmpty() && topInk.left() >= 9 && topInk.left() <= 20 && topInk.top() >= 9
                   && topInk.bottom() < 150, "another anchor, another place")) return false;

    PhotoSignature::Style faint = whiteText();
    faint.opacity = 30;
    QImage faintImage = black(400, 300);
    draw(faintImage, faint);
    if (!check(brightest(faintImage) < 120 && brightest(small) > 200, "the opacity lightens the text")) return false;

    QImage deep = black(400, 300, QImage::Format_RGBA64);
    draw(deep, whiteText());
    if (!check(inkBox(deep) == ink, "a 16-bit image is signed as an 8-bit one")) return false;

    QImage blank = black(400, 300);
    PhotoSignature::Style empty = whiteText();
    empty.text = QStringLiteral("   ");
    draw(blank, empty);
    if (!check(inkBox(blank).isEmpty(), "a blank text leaves the image as it was")) return false;
    QImage none;
    draw(none, whiteText());   // a null image is left alone
    return true;
}

bool recipeTests()
{
    EditRecipe::Settings settings;
    if (!check(!RecipeCodec::encodeSettings(settings).contains(QStringLiteral("signature")),
               "a recipe without signature is written as before")) return false;
    settings.signature = {PhotoSignature::State::Applied, whiteText()};
    EditRecipe::Settings read;
    if (!check(RecipeCodec::decodeSettings(RecipeCodec::encodeSettings(settings), read)
                   && read.signature == settings.signature, "the recipe keeps the signature")) return false;
    if (!check(Sidecar::FormatVersion == 18, "the sidecar format says it carries a signature")) return false;

    EditRecipe::Settings copied;
    copied.contrast = 20;
    copied.signature = {PhotoSignature::State::Removed, {}};
    const EditRecipe::Settings pasted = RecipeTransfer::ontoPhoto(copied, settings);
    if (!check(pasted.contrast == 20 && pasted.signature == settings.signature,
               "pasting adjustments leaves each photo its signature")) return false;
    return true;
}

bool libraryTests(const QString &directory)
{
    const QString path = QDir(directory).filePath(QStringLiteral("config/signatures.json"));
    QString first;
    QString second;
    {
        SignatureLibrary library(path);
        if (!check(library.signatures().isEmpty() && !library.automaticStyle(), "a new library is empty"))
            return false;
        first = library.create();
        if (!check(!first.isEmpty() && library.defaultId() == first, "the first signature is the default"))
            return false;
        if (!check(library.update(first, {{QStringLiteral("text"), QStringLiteral("© Moi ")},
                                          {QStringLiteral("anchor"), 6},
                                          {QStringLiteral("unknown"), 3}})
                       && library.signature(first).value(QStringLiteral("text")).toString() == QStringLiteral("© Moi ")
                       && library.signature(first).value(QStringLiteral("anchor")).toInt() == 6,
                   "a signature changes, its typed spaces kept")) return false;
        if (!check(!library.update(QStringLiteral("nobody"), {}), "an unknown signature is refused")) return false;
        second = library.duplicate(first);
        const QString secondName = library.signature(second).value(QStringLiteral("name")).toString();
        if (!check(!second.isEmpty() && secondName != library.signature(first).value(QStringLiteral("name")).toString(),
                   "a copy gets a name of its own")) return false;
        if (!check(!library.automaticStyle(), "no signature on exports until asked")) return false;
        library.setAutomatic(true);
        library.setDefaultId(second);
        if (!check(library.automaticStyle() && library.automaticStyle()->name == secondName,
                   "the default signature is written on every export once asked")) return false;
        library.update(second, {{QStringLiteral("text"), QString()}});
        if (!check(!library.automaticStyle(), "a blank default signs nothing")) return false;
        library.update(second, {{QStringLiteral("text"), QStringLiteral("Club")}});
    }   // saved when the library goes
    {
        SignatureLibrary library(path);
        if (!check(library.signatures().size() == 2 && library.automatic() && library.defaultId() == second
                       && library.signature(first).value(QStringLiteral("text")).toString() == QStringLiteral("© Moi "),
                   "the library is read back as it was left")) return false;
        library.remove(second);
        if (!check(library.defaultId() == first && library.signatures().size() == 1,
                   "removing the default makes another one the default")) return false;
        if (!check(library.save() && library.saveError().isEmpty(), "the library is saved on request")) return false;
    }
    {
        QFile damaged(QDir(directory).filePath(QStringLiteral("damaged.json")));
        if (!damaged.open(QIODevice::WriteOnly) || damaged.write("{ not json") < 0) return false;
        damaged.close();
        SignatureLibrary library(damaged.fileName());
        if (!check(library.signatures().isEmpty() && library.defaultId().isEmpty(), "a damaged file reads as empty"))
            return false;
    }
    {
        const QString blocked = QDir(directory).filePath(QStringLiteral("blocked"));
        QFile occupier(blocked);
        if (!occupier.open(QIODevice::WriteOnly)) return false;
        occupier.close();
        SignatureLibrary library(blocked + QStringLiteral("/signatures.json"));   // a file stands for the folder
        library.create();
        if (!check(!library.save() && !library.saveError().isEmpty(), "a failed save is reported")) return false;
    }
    return true;
}

QString writePng(const QString &directory, const QString &name)
{
    QImage image(160, 120, QImage::Format_RGBA8888);
    image.fill(QColor(0, 0, 0, 255));
    const QString path = QDir(directory).filePath(name);
    return image.save(path, "PNG") ? QFileInfo(path).canonicalFilePath() : QString();
}

bool exportTests(const QString &directory)
{
    const QString photo = writePng(directory, QStringLiteral("photo.png"));
    if (!check(!photo.isEmpty(), "photo written")) return false;
    auto loaded = ImageImport::load(photo);
    if (!check(!loaded.image.isNull(), "photo loads")) return false;
    const auto exportOf = [&](const EditRecipe::Settings &settings, const QString &name, const QString &format,
                              const ExportService::AutomaticSignature &automatic) {
        const auto result = ExportService::writeImage(loaded.image, settings, QDir(directory).filePath(name), format,
                                                      95, automatic);
        return result.success ? result.path : QString();
    };
    EditRecipe::Settings plain;
    EditRecipe::Settings signedPhoto;
    signedPhoto.signature = {PhotoSignature::State::Applied, whiteText()};
    EditRecipe::Settings removed;
    removed.signature = {PhotoSignature::State::Removed, {}};
    const ExportService::AutomaticSignature automatic = whiteText(PhotoSignature::Anchor::TopLeft);

    const QString unsignedPng = exportOf(plain, QStringLiteral("plain.png"), QStringLiteral("PNG"), {});
    const QString ownPng = exportOf(signedPhoto, QStringLiteral("own.png"), QStringLiteral("PNG"), automatic);
    const QString autoPng = exportOf(plain, QStringLiteral("auto.png"), QStringLiteral("PNG"), automatic);
    const QString removedPng = exportOf(removed, QStringLiteral("removed.png"), QStringLiteral("PNG"), automatic);
    const QString ownJpeg = exportOf(signedPhoto, QStringLiteral("own.jpg"), QStringLiteral("JPEG"), {});
    const QString ownTiff = exportOf(signedPhoto, QStringLiteral("own.tif"), QStringLiteral("TIFF"), {});
    if (!check(!unsignedPng.isEmpty() && !ownPng.isEmpty() && !autoPng.isEmpty() && !removedPng.isEmpty()
                   && !ownJpeg.isEmpty() && !ownTiff.isEmpty(), "every export is written")) return false;
    const QRect own = inkBox(QImage(ownPng));
    const QRect automaticInk = inkBox(QImage(autoPng));
    if (!check(inkBox(QImage(unsignedPng)).isEmpty() && inkBox(QImage(removedPng)).isEmpty(),
               "an unsigned or removed photo exports clean")) return false;
    if (!check(!own.isEmpty() && own.right() >= 145 && own.bottom() >= 105 && own.top() > 60,
               "the photo's own signature is exported")) return false;
    if (!check(!automaticInk.isEmpty() && automaticInk.left() <= 12 && automaticInk.top() <= 12
                   && automaticInk.bottom() < 60,
               "a photo without its own carries the automatic signature")) return false;
    if (!check(!inkBox(QImage(ownJpeg)).isEmpty() && !inkBox(QImage(ownTiff)).isEmpty(),
               "JPEG and TIFF exports are signed")) return false;

    const QString plainDng = exportOf(plain, QStringLiteral("plain.dng"), QStringLiteral("DNG"), {});
    const QString signedDng = exportOf(signedPhoto, QStringLiteral("signed.dng"), QStringLiteral("DNG"), automatic);
    QFile first(plainDng);
    QFile second(signedDng);
    if (!check(!plainDng.isEmpty() && !signedDng.isEmpty() && first.open(QIODevice::ReadOnly)
                   && second.open(QIODevice::ReadOnly) && first.readAll() == second.readAll(),
               "a DNG is never signed")) return false;
    return true;
}

bool markTests(const QString &directory)
{
    const QString edited = writePng(directory, QStringLiteral("edited.png"));
    const QString fresh = writePng(directory, QStringLiteral("fresh.png"));
    Sidecar::Document document;
    document.settings.contrast = 25;
    document.settings.temperature = 4800;
    if (!check(Sidecar::write(edited, document), "edited sidecar written")) return false;

    const PhotoSignature::Mark mark{PhotoSignature::State::Applied, whiteText()};
    const ExportService::BatchResult result = ExportService::markFiles({edited, fresh}, mark, {});
    if (!check(result.written == 2 && result.failed.isEmpty(), "both photos are marked")) return false;
    const auto editedSaved = Sidecar::read(edited);
    if (!check(editedSaved && editedSaved->settings.signature == mark && editedSaved->settings.contrast == 25
                   && editedSaved->settings.temperature == 4800,
               "a mark leaves the other settings as they were")) return false;
    if (!check(editedSaved->history.canUndo(), "the mark is a step of the photo's history")) return false;
    const auto freshSaved = Sidecar::read(fresh);
    if (!check(freshSaved && freshSaved->settings.signature == mark && freshSaved->raw.normalizationEnabled,
               "a photo without sidecar gets one, as it would open")) return false;

    const PhotoSignature::Mark removed{PhotoSignature::State::Removed, {}};
    if (!check(ExportService::markFiles({edited}, removed, {}).written == 1
                   && Sidecar::read(edited)->settings.signature == removed, "a signature is removed")) return false;
    const ExportService::BatchResult missing =
        ExportService::markFiles({QDir(directory).filePath(QStringLiteral("absent/none.png"))}, mark, {});
    if (!check(missing.written == 0 && missing.failed.size() == 1, "a sidecar that cannot be written is reported"))
        return false;
    return true;
}

} // namespace

int main(int argc, char **argv)
{
    QGuiApplication app(argc, argv);   // fonts for the text
    QTemporaryDir directory;
    if (!check(directory.isValid(), "temporary directory")) return 1;
    if (!styleTests() || !drawingTests() || !recipeTests() || !libraryTests(directory.path())
        || !exportTests(directory.path()) || !markTests(directory.path()))
        return 1;
    std::cout << "photo signature tests passed\n";
    return 0;
}
