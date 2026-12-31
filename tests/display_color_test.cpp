// The monitor's colour management (#94): the screen images converted for a monitor profile, the
// master, the histogram and the exports untouched.
#include "ColorPipeline.h"
#include "DisplayColor.h"
#include "RenderChain.h"
#include "image_testing.h"
#include "imageeditor.h"
#include "imageprovider.h"
#include "patience.h"

#include <QColorSpace>
#include <QColorTransform>
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QGuiApplication>
#include <QImage>
#include <QtGui/qrgbafloat.h>
#include <QTemporaryDir>
#include <QThread>
#include <QUrl>

#include <cmath>
#include <functional>
#include <iostream>
#include <random>

namespace {

int failures = 0;

void check(bool condition, const char *what)
{
    if (!condition) {
        std::cerr << "FAILED: " << what << '\n';
        ++failures;
    }
}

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

ColorPipeline::WorkingImage working(const ipr::Image &rgba)
{
    ColorPipeline::WorkingImage image;
    image.linearRgba = rgba.clone();
    return image;
}

// Random colours of the working space, out of every gamut and above white included.
ColorPipeline::WorkingImage randomImage(ipr::Size size)
{
    std::mt19937 random(94);
    std::uniform_real_distribution<float> value(-0.2f, 1.6f);
    ipr::Image rgba = ipr::Image::create(size, ipr::Depth::F32, 4);
    for (int y = 0; y < size.height; ++y) {
        auto *row = rgba.mutableRow<ipr::Vec4f>(y);
        for (int x = 0; x < size.width; ++x)
            row[x] = {value(random), value(random), value(random), 1.0f};
    }
    return working(rgba);
}

// What a photograph shows: soft tones over the frame, and a tenth of it in saturated colours, drawn
// as randomImage draws them. Most of a photograph sits inside the monitor's gamut; randomImage does not.
ColorPipeline::WorkingImage photographLike(ipr::Size size)
{
    std::mt19937 random(94);
    std::uniform_real_distribution<float> saturated(-0.2f, 1.6f);
    std::uniform_real_distribution<float> tint(-0.04f, 0.04f);
    ipr::Image rgba = ipr::Image::create(size, ipr::Depth::F32, 4);
    for (int y = 0; y < size.height; ++y) {
        auto *row = rgba.mutableRow<ipr::Vec4f>(y);
        for (int x = 0; x < size.width; ++x) {
            if (x < size.width / 4 && y < size.height * 2 / 5) {
                row[x] = {saturated(random), saturated(random), saturated(random), 1.0f};
                continue;
            }
            const float tone = 0.05f + 0.8f * float(x + y) / float(size.width + size.height);
            row[x] = {tone + tint(random), tone + tint(random), tone + tint(random), 1.0f};
        }
    }
    return working(rgba);
}

ColorPipeline::WorkingImage single(const ipr::Vec3f &rgb)
{
    return working(imagetest::filledWith({4, 4}, {rgb[0], rgb[1], rgb[2], 1.0}));
}

QColor pixel(const QImage &image)
{
    return image.pixelColor(1, 1);
}

bool sameImage(const QImage &a, const QImage &b)
{
    if (a.size() != b.size() || a.format() != b.format())
        return false;
    for (int y = 0; y < a.height(); ++y)
        if (memcmp(a.constScanLine(y), b.constScanLine(y), size_t(a.bytesPerLine())) != 0)
            return false;
    return true;
}

void srgbMonitors()
{
    const ColorPipeline::WorkingImage image = randomImage({97, 61});
    const QImage expected = ColorPipeline::toSrgb(image, ColorPipeline::OutputFormat::Preview8Bit);
    const auto srgb = DisplayColor::Profile::srgb();
    check(srgb && srgb->isSrgb(), "the default profile is sRGB");
    check(sameImage(ColorPipeline::toDisplay(image, srgb.get()), expected), "an sRGB monitor gets the sRGB output bit for bit");
    check(sameImage(ColorPipeline::toDisplay(image, nullptr), expected), "without profile, the sRGB output");
    // sRGB written to an ICC file and read back, as a monitor reports it.
    QString error;
    const auto read = DisplayColor::Profile::fromIcc(QColorSpace(QColorSpace::SRgb).iccProfile(), &error);
    check(read && read->isSrgb(), "an sRGB ICC file is recognised as sRGB");
    if (read)
        check(sameImage(ColorPipeline::toDisplay(image, read.get()), expected), "and gives the sRGB output bit for bit");
    check(!DisplayColor::Profile::fromIcc("not a profile", &error) && !error.isEmpty(), "an unreadable profile is refused, with a reason");
}

void displayP3()
{
    QString error;
    const QColorSpace p3space(QColorSpace::DisplayP3);
    const auto p3 = DisplayColor::Profile::fromIcc(p3space.iccProfile(), &error);
    check(p3 && p3->matrixBased() && !p3->isSrgb(), "Display P3 is a matrix profile, not sRGB");
    if (!p3)
        return;
    // The matrix agrees with Qt's own conversion of the same colour.
    const QColorTransform qt = ColorPipeline::workingColorSpace().transformationToColorSpace(
        p3space.withTransferFunction(QColorSpace::TransferFunction::Linear));
    const ipr::Vec3f sample{0.2f, 0.5f, 0.3f};
    const QRgbaFloat32 reference = qt.map(QRgbaFloat32{sample[0], sample[1], sample[2], 1.0f});
    const ipr::Vec3f ours = p3->fromWorking() * sample;
    check(std::abs(ours[0] - reference.r) < 3e-3f && std::abs(ours[1] - reference.g) < 3e-3f &&
              std::abs(ours[2] - reference.b) < 3e-3f,
          "Rec.2020 to Display P3 matches Qt's conversion");
    const ipr::Vec3f white = p3->fromWorking() * ipr::Vec3f{1, 1, 1};
    check(std::abs(white[0] - 1) < 1e-4f && std::abs(white[1] - 1) < 1e-4f && std::abs(white[2] - 1) < 1e-4f,
          "white stays white (relative colorimetric)");

    // A green inside P3 but outside sRGB: exact on the P3 monitor, reduced in sRGB.
    bool invertible = false;
    const ipr::Matrix33f toWorking = p3->fromWorking().inv(&invertible);
    const ipr::Vec3f green = toWorking * ipr::Vec3f{0.0f, 0.8f, 0.0f};
    const QImage shown = ColorPipeline::toDisplay(single(green), p3.get());
    const QColor onP3 = pixel(shown);
    const int expected = int(std::lround(WorkingColor::srgbEncode(0.8) * 255));   // P3 has the sRGB curve
    check(invertible && std::abs(onP3.green() - expected) <= 1 && onP3.red() <= 1 && onP3.blue() <= 1,
          "a P3 green is shown exactly on a P3 monitor");
    check(shown.colorSpace() == p3->colorSpace(), "the screen image carries the monitor's colour space");

    // Out of every gamut, above white: inside the cube, hue kept.
    const QColor bright = pixel(ColorPipeline::toDisplay(single({0.0f, 2.0f, 0.0f}), p3.get()));
    check(bright.green() >= bright.red() && bright.green() >= bright.blue(), "an out-of-gamut green stays green");

    // An image already encoded in sRGB (a thumbnail) is converted to the monitor's space.
    QImage thumbnail(8, 8, QImage::Format_RGBA8888);
    thumbnail.fill(QColor(255, 0, 0));
    thumbnail.setColorSpace(QColorSpace(QColorSpace::SRgb));
    const QImage converted = DisplayColor::forDisplay(thumbnail, p3.get());
    const QColor red = converted.pixelColor(1, 1);
    check(converted.colorSpace() == p3->colorSpace() && red.red() > 220 && red.red() < 245 && red.green() > 20,
          "an sRGB red is less saturated on a P3 monitor");
    check(DisplayColor::forDisplay(converted, p3.get()).cacheKey() == converted.cacheKey(),
          "an image already for the monitor is returned as is");
    QImage untagged(8, 8, QImage::Format_RGBA8888);
    untagged.fill(QColor(255, 0, 0));
    check(DisplayColor::forDisplay(untagged, p3.get()).pixelColor(1, 1) == red, "an image without space is taken as sRGB");

    // The editor's provider converts what it was given in sRGB (a camera preview).
    ImageProvider provider;
    provider.setDisplayProfile(p3);
    provider.setImage(thumbnail);
    QSize size;
    check(provider.requestImage(QStringLiteral("preview"), &size, {}).colorSpace() == p3->colorSpace(),
          "the provider serves a camera preview for the monitor");
}

void otherCurves()
{
    // Adobe RGB: a 2.2 curve; a mid grey stays neutral at its encoding.
    QString error;
    const auto adobe = DisplayColor::Profile::fromIcc(QColorSpace(QColorSpace::AdobeRgb).iccProfile(), &error);
    check(adobe && adobe->matrixBased() && !adobe->isSrgb(), "Adobe RGB is a matrix profile");
    if (adobe) {
        const QColor grey = pixel(ColorPipeline::toDisplay(single({0.18f, 0.18f, 0.18f}), adobe.get()));
        const int expected = int(std::lround(std::pow(0.18, 256.0 / 563.0) * 255));
        check(grey.red() == grey.green() && grey.green() == grey.blue() && std::abs(grey.red() - expected) <= 1,
              "an Adobe RGB grey keeps its curve and stays neutral");
    }
    // A table curve (a gamma of 1.8 sampled), as calibration software writes some.
    QList<uint16_t> table;
    for (int i = 0; i < 1024; ++i)
        table.append(uint16_t(std::lround(std::pow(i / 1023.0, 1.8) * 65535)));
    const auto sampled = DisplayColor::Profile::fromColorSpace(QColorSpace(QColorSpace::Primaries::SRgb, table), &error);
    check(sampled && sampled->matrixBased() && !sampled->isSrgb(), "a table curve is used as such");
    if (sampled) {
        const QColor grey = pixel(ColorPipeline::toDisplay(single({0.18f, 0.18f, 0.18f}), sampled.get()));
        const int expected = int(std::lround(std::pow(0.18, 1 / 1.8) * 255));
        check(std::abs(grey.green() - expected) <= 2, "a table curve encodes the grey");
    }
}

void histogramStaysSrgb()
{
    QString error;
    const auto p3 = DisplayColor::Profile::fromIcc(QColorSpace(QColorSpace::DisplayP3).iccProfile(), &error);
    const ColorPipeline::WorkingImage image = randomImage({64, 48});
    const EditRecipe::Settings neutral;
    const RenderChain::Preview srgb = RenderChain::preview(image, neutral, true);
    const RenderChain::Preview onP3 =
        RenderChain::preview(image, neutral, true, 1.0, nullptr, -1, -1, false, -1, nullptr, p3.get());
    check(onP3.preview.colorSpace() == p3->colorSpace() && onP3.originalPreview.colorSpace() == p3->colorSpace(),
          "the preview and the original are for the monitor");
    check(onP3.histogram == srgb.histogram, "the histogram reads sRGB whatever the monitor");
}

void cost()
{
    QString error;
    const auto p3 = DisplayColor::Profile::fromIcc(QColorSpace(QColorSpace::DisplayP3).iccProfile(), &error);
    const ColorPipeline::WorkingImage photograph = photographLike({2048, 1365});
    const ColorPipeline::WorkingImage everywhere = randomImage({2048, 1365});
    QElapsedTimer clock;
    clock.start();
    const QImage srgb = ColorPipeline::toSrgb(photograph, ColorPipeline::OutputFormat::Preview8Bit);
    const qint64 srgbMs = clock.restart();
    const QImage shown = ColorPipeline::toDisplay(photograph, p3.get());
    const qint64 displayMs = clock.restart();
    // Nearly every random pixel lies outside the gamut: the worst case of the Oklab mapping (#93),
    // followed under a looser bound so that a slower mapping still shows.
    const QImage worst = ColorPipeline::toDisplay(everywhere, p3.get());
    const qint64 worstMs = clock.elapsed();
    std::cout << "2048 x 1365: sRGB " << srgbMs << " ms, Display P3 " << displayMs << " ms, out of gamut "
              << worstMs << " ms\n";
    check(!srgb.isNull() && !shown.isNull() && displayMs < 1000 * Patience, "the conversion of a proxy stays short");
    check(!worst.isNull() && worstMs < 3000 * Patience, "a proxy out of gamut everywhere stays bounded");
}

void editorFollowsTheMonitor()
{
    QTemporaryDir dir;
    QImage photo(32, 24, QImage::Format_RGB32);
    photo.fill(QColor(200, 40, 40));
    const QString file = dir.filePath(QStringLiteral("photo.png"));
    check(dir.isValid() && photo.save(file), "a photo to open");
    ImageProvider provider;
    ImageEditor editor(&provider, nullptr, nullptr, [] {
        return SystemMemory::Snapshot{32ULL << 30, 24ULL << 30, 0, true, false};
    });
    editor.loadImage(QUrl::fromLocalFile(file));
    check(waitFor([&] { return editor.hasImage() && !editor.busy() && !provider.image().isNull(); }), "the photo opens");
    check(provider.image().colorSpace() == QColorSpace(QColorSpace::SRgb), "rendered in sRGB at first");

    QString error;
    const auto p3 = DisplayColor::Profile::fromIcc(QColorSpace(QColorSpace::DisplayP3).iccProfile(), &error);
    editor.setDisplayProfile(p3);
    check(editor.displayRevision() == 1 &&
              editor.thumbnailSource(QUrl::fromLocalFile(file), editor.displayRevision()).endsWith("?display=1"),
          "a new monitor gives the thumbnails a new address");
    check(waitFor([&] { return !editor.busy() && provider.image().colorSpace() == p3->colorSpace(); }),
          "the preview is rendered again for the monitor");
    editor.setDisplayProfile(DisplayColor::Profile::fromIcc(QColorSpace(QColorSpace::DisplayP3).iccProfile(), &error));
    check(editor.displayRevision() == 1, "the same profile read again changes nothing");
    editor.setDisplayProfile(DisplayColor::Profile::srgb());
    check(waitFor([&] { return !editor.busy() && provider.image().colorSpace() == QColorSpace(QColorSpace::SRgb); }) &&
              editor.displayRevision() == 2,
          "back to sRGB");
}

} // namespace

int main(int argc, char **argv)
{
    QGuiApplication app(argc, argv);
    srgbMonitors();
    displayP3();
    otherCurves();
    histogramStaysSrgb();
    cost();
    editorFollowsTheMonitor();
    if (failures == 0)
        std::cout << "display colour tests passed\n";
    return failures == 0 ? 0 : 1;
}
