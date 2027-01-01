#include "ColorPipeline.h"
#include "image_testing.h"
#include "Pixels.h"
#include "WorkingColorSpace.h"

#include <QColor>
#include <QBuffer>
#include <QCoreApplication>
#include <QImageReader>
#include <QImageWriter>

#include <cmath>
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

}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);

    QImage srgb(1, 1, QImage::Format_RGBA8888);
    srgb.setPixelColor(0, 0, QColor(128, 128, 128, 255));
    srgb.setColorSpace(QColorSpace(QColorSpace::SRgb));

    QString error;
    ColorPipeline::WorkingImage ramp;
    ramp.linearRgba = ipr::Image::create({65536, 1}, ipr::Depth::F32, 4);
    for (int code = 0; code <= 65535; ++code) {
        const float value = float(code) / 65535.f;
        imagetest::at<ipr::Vec4f>(ramp.linearRgba, 0, code) = {value, value, value, .37f};
    }
    ramp.colorSpace = ColorPipeline::workingColorSpace();
    const QImage encodedRamp = ColorPipeline::toSrgb(ramp, ColorPipeline::OutputFormat::HighBitDepth, &error);
    if (!check(!encodedRamp.isNull(), "full-range sRGB ramp should encode")) return 1;
    const auto *codes = reinterpret_cast<const QRgba64 *>(encodedRamp.constScanLine(0));
    for (int code = 0; code <= 65535; ++code) {
        const double value = double(float(code) / 65535.f);
        const double encoded = value <= .0031308 ? value * 12.92
            : 1.055 * std::pow(value, 1. / 2.4) - .055;
        const int expected = int(std::lround(encoded * 65535.));
        if (!check(std::abs(int(codes[code].red()) - expected) <= 1 &&
                   codes[code].red() == codes[code].green() && codes[code].red() == codes[code].blue() &&
                   std::abs(int(codes[code].alpha()) - int(std::lround(.37f * 65535.f))) <= 1,
                   "analytic transfer must preserve ramp accuracy and straight alpha")) return 1;
        if (code && !check(codes[code].red() >= codes[code-1].red(), "ramp should be monotonic")) return 1;
    }
    if (!check(codes[1].red() == 13 && codes[15].red() == 194 &&
               codes[0].red() == 0 && codes[65535].red() == 65535,
               "low linear codes must survive; endpoints must remain exact")) return 1;
    const ColorPipeline::WorkingImage linear =
        ColorPipeline::fromSourceImage(srgb, &error);
    if (!check(!linear.isNull(), "sRGB input should convert to working space"))
        return 1;
    if (!check((linear.linearRgba.depth() == ipr::Depth::F32 && linear.linearRgba.channels() == 4),
               "working image should be float RGBA"))
        return 1;
    if (!check(linear.sourceProfile.contains(QStringLiteral("sRGB"),
                                             Qt::CaseInsensitive),
               "working image should retain input profile provenance"))
        return 1;

    const ipr::Vec4f gray = imagetest::at<ipr::Vec4f>(linear.linearRgba, 0, 0);
    if (!check(std::abs(gray[0] - 0.21586f) < 0.002f,
               "sRGB gray should be linearized"))
        return 1;
    if (!check(std::abs(gray[3] - 1.0f) < 0.0001f,
               "alpha should be preserved"))
        return 1;

    const QImage preview = ColorPipeline::toSrgb(
        linear, ColorPipeline::OutputFormat::Preview8Bit, &error);
    if (!check(!preview.isNull(), "linear image should encode to preview sRGB"))
        return 1;
    const QColor previewGray = preview.pixelColor(0, 0);
    if (!check(std::abs(previewGray.red() - 128) <= 1,
               "sRGB round trip should preserve an 8-bit gray sample"))
        return 1;

    QImage profiled(1, 1, QImage::Format_RGBA8888);
    profiled.setPixelColor(0, 0, QColor(128, 128, 128, 255));
    profiled.setColorSpace(QColorSpace(QColorSpace::AdobeRgb));
    const ColorPipeline::WorkingImage convertedProfile =
        ColorPipeline::fromSourceImage(profiled, &error);
    if (!check(!convertedProfile.isNull(),
               "an embedded non-sRGB profile should convert to working space"))
        return 1;
    if (!check(convertedProfile.sourceProfile ==
                   QColorSpace(QColorSpace::AdobeRgb).description(),
               "embedded profile provenance should be retained"))
        return 1;
    const QImage profiledRoundTrip = ColorPipeline::toSrgb(
        convertedProfile, ColorPipeline::OutputFormat::Preview8Bit, &error);
    if (!check(!profiledRoundTrip.isNull() &&
                   std::abs(profiledRoundTrip.pixelColor(0, 0).red() - 128) <= 2,
               "profile conversion should preserve neutral gray"))
        return 1;

    // A negative sample (below the black, signed development) keeps its extended range.
    ipr::Image rawPixel = imagetest::filledWith({1, 1}, {0.5f, 0.25f, -0.01f});
    const ColorPipeline::WorkingImage raw = ColorPipeline::fromLinearSrgb(rawPixel, &error);
    if (!check(!raw.isNull(), "RAW linear RGB should convert to working space"))
        return 1;
    const ipr::Vec4f rawLinear = imagetest::at<ipr::Vec4f>(raw.linearRgba, 0, 0);
    const ipr::Vec3f expectedRaw(WorkingColor::fromSrgb() * ipr::Vec3d(0.5, 0.25, -0.01));
    if (!check(ipr::length(ipr::Vec3f(rawLinear[0], rawLinear[1], rawLinear[2]) - expectedRaw) < 1e-6 &&
                   raw.colorSpace == ColorPipeline::workingColorSpace(),
               "RAW linear sRGB samples must be converted, not relabelled Rec.2020"))
        return 1;
    if (!check(raw.sourceProfile.contains(QStringLiteral("RAW")) &&
                   ColorPipeline::fromLinearSrgb(ipr::Image::zeros({1, 1}, ipr::Depth::U16, 3), &error).isNull(),
               "RAW input keeps its provenance; integer input is refused"))
        return 1;
    for (const float bad : {std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity(),
                            -std::numeric_limits<float>::infinity()}) {
        ipr::Image malformed = imagetest::filledWith({2, 1}, {0.5f, bad, 0.25f});
        if (!check(ColorPipeline::fromLinearSrgb(malformed, &error).isNull(),
                   "NaN and infinite RAW samples are refused"))
            return 1;
    }
    if (!check(!ColorPipeline::fromLinearSrgb(imagetest::filledWith({1, 1}, {1.3f, -0.2f, 0.f}), &error).isNull(),
               "values above 1 and below 0 stay accepted"))
        return 1;

    ipr::Image neutralRgb = imagetest::filledWith({1, 1}, {0.25f, 0.5f, 0.75f});
    WorkingColor::transform(neutralRgb, WorkingColor::fromSrgb());
    const ipr::Image originalNeutral = neutralRgb.clone();
    const auto control = [](const ipr::Image &pixels) {
        return ipr::Vec3f(WorkingColor::toSrgb() * ipr::Vec3d(imagetest::at<ipr::Vec3f>(pixels, 0,0)));
    };
    if (!check(ColorPipeline::applyTemperatureTint(neutralRgb, 6500, 6500.0, 0, &error),
               "neutral temperature and tint adjustments should succeed"))
        return 1;
    if (!check(ipr::largestDifference(neutralRgb, originalNeutral) == 0.0,
               "zero temperature and tint should leave pixels unchanged"))
        return 1;

    ipr::Image warmRgb = originalNeutral.clone();
    if (!check(ColorPipeline::applyTemperatureTint(warmRgb, 50000, 6500.0, 0, &error),
               "warm adjustment should succeed"))
        return 1;
    if (!check(control(warmRgb)[0] > control(originalNeutral)[0] &&
                   control(warmRgb)[2] < control(originalNeutral)[2],
               "positive temperature should warm the image"))
        return 1;

    ipr::Image coolRgb = originalNeutral.clone();
    if (!check(ColorPipeline::applyTemperatureTint(coolRgb, 2000, 6500.0, 0, &error),
               "cool adjustment should succeed"))
        return 1;
    if (!check(control(coolRgb)[0] < control(originalNeutral)[0] &&
                   control(coolRgb)[2] > control(originalNeutral)[2],
               "low color temperature should cool the image"))
        return 1;

    ipr::Image mediumCoolRgb = originalNeutral.clone();
    if (!check(ColorPipeline::applyTemperatureTint(mediumCoolRgb, 4000, 6500.0, 0, &error),
               "intermediate cool adjustment should succeed"))
        return 1;
    if (!check(control(coolRgb)[0] < control(mediumCoolRgb)[0] &&
                   control(coolRgb)[2] > control(mediumCoolRgb)[2],
               "cold calibration should strengthen progressively toward 2000 K"))
        return 1;

    ipr::Image magentaRgb = originalNeutral.clone();
    if (!check(ColorPipeline::applyTemperatureTint(magentaRgb, 6500, 6500.0, 150, &error),
               "magenta tint adjustment should succeed"))
        return 1;
    if (!check(control(magentaRgb)[0] > control(originalNeutral)[0] &&
                   control(magentaRgb)[1] < control(originalNeutral)[1] &&
                   control(magentaRgb)[2] > control(originalNeutral)[2],
               "positive tint should shift green toward magenta"))
        return 1;

    ipr::Image neutralGrey = imagetest::filledWith({1, 1}, {0.5f, 0.5f, 0.5f});
    if (!check(ColorPipeline::applyTemperatureTint(neutralGrey, 6500, 6500.0, -150, &error),
               "green tint adjustment should succeed"))
        return 1;
    const ipr::Vec3f tintedGrey = imagetest::at<ipr::Vec3f>(neutralGrey, 0, 0);
    const float tintedGreyLuminance = WorkingColor::luminance(tintedGrey);
    if (!check(std::abs(tintedGreyLuminance - 0.5f) < 0.0001f,
               "tint should preserve the luminance of a neutral grey"))
        return 1;

    if (!check(!ColorPipeline::applyTemperatureTint(neutralRgb, 1999, 6500.0, 0, &error),
               "temperature outside the supported range should be rejected"))
        return 1;
    if (!check(!ColorPipeline::applyTemperatureTint(neutralRgb, 6500, 6500.0, 151, &error),
               "tint outside the supported range should be rejected"))
        return 1;
    if (!check(!ColorPipeline::applyTemperatureTint(neutralRgb, 6500, 1999.0, 0, &error),
               "reference temperature outside the supported range should be rejected"))
        return 1;

    const QImage highBit = ColorPipeline::toSrgb(
        raw, ColorPipeline::OutputFormat::HighBitDepth, &error);
    if (!check(!highBit.isNull() && highBit.format() == QImage::Format_RGBA64,
               "high-bit output should remain RGBA64"))
        return 1;
    if (!check(highBit.colorSpace() == QColorSpace(QColorSpace::SRgb),
               "encoded output should be tagged sRGB"))
        return 1;
    const QImage rawPreview = ColorPipeline::toSrgb(
        raw, ColorPipeline::OutputFormat::Preview8Bit, &error);
    const QColor previewRawColor = rawPreview.pixelColor(0, 0);
    const QColor highBitRawColor = highBit.pixelColor(0, 0);
    if (!check(!rawPreview.isNull() &&
                   std::abs(previewRawColor.red() - highBitRawColor.red()) <= 1 &&
                   std::abs(previewRawColor.green() - highBitRawColor.green()) <= 1 &&
                   std::abs(previewRawColor.blue() - highBitRawColor.blue()) <= 1,
               "preview and high-bit export should use the same sRGB transform"))
        return 1;

    QByteArray pngData;
    QBuffer pngBuffer(&pngData);
    if (!check(pngBuffer.open(QIODevice::WriteOnly), "PNG buffer should open"))
        return 1;
    QImageWriter pngWriter(&pngBuffer, "png");
    if (!check(pngWriter.write(highBit), "16-bit PNG should encode"))
        return 1;
    pngBuffer.close();
    if (!check(pngBuffer.open(QIODevice::ReadOnly), "PNG buffer should reopen"))
        return 1;
    QImageReader pngReader(&pngBuffer, "png");
    const QImage decodedPng = pngReader.read();
    if (!check(!decodedPng.isNull(), "encoded PNG should decode"))
        return 1;
    if (!check(decodedPng.colorSpace().isValid() &&
                   decodedPng.colorSpace() == QColorSpace(QColorSpace::SRgb),
               "PNG should retain its sRGB profile"))
        return 1;

    const QImage jpeg = ColorPipeline::toSrgb(
        raw, ColorPipeline::OutputFormat::Jpeg8Bit, &error);
    if (!check(!jpeg.isNull() && jpeg.format() == QImage::Format_RGB888,
               "JPEG output should be 8-bit RGB without alpha"))
        return 1;

    QByteArray jpegData;
    QBuffer jpegBuffer(&jpegData);
    if (!check(jpegBuffer.open(QIODevice::WriteOnly), "JPEG buffer should open"))
        return 1;
    QImageWriter jpegWriter(&jpegBuffer, "jpeg");
    jpegWriter.setQuality(95);
    if (!check(jpegWriter.write(jpeg), "JPEG output should encode"))
        return 1;
    jpegBuffer.close();
    if (!check(jpegBuffer.open(QIODevice::ReadOnly), "JPEG buffer should reopen"))
        return 1;
    QImageReader jpegReader(&jpegBuffer, "jpeg");
    const QImage decodedJpeg = jpegReader.read();
    if (!check(!decodedJpeg.isNull(), "encoded JPEG should decode"))
        return 1;
    if (!check(decodedJpeg.colorSpace().isValid() &&
                   decodedJpeg.colorSpace() == QColorSpace(QColorSpace::SRgb),
               "JPEG should retain its sRGB profile"))
        return 1;

    const QList<QByteArray> supportedFormats = QImageWriter::supportedImageFormats();
    if (supportedFormats.contains("tiff") || supportedFormats.contains("tif")) {
        QByteArray tiffData;
        QBuffer tiffBuffer(&tiffData);
        if (!check(tiffBuffer.open(QIODevice::WriteOnly), "TIFF buffer should open"))
            return 1;
        QImageWriter tiffWriter(&tiffBuffer, "tiff");
        if (!check(tiffWriter.write(highBit), "16-bit TIFF should encode"))
            return 1;
        tiffBuffer.close();
        if (!check(tiffBuffer.open(QIODevice::ReadOnly), "TIFF buffer should reopen"))
            return 1;
        QImageReader tiffReader(&tiffBuffer, "tiff");
        const QImage decodedTiff = tiffReader.read();
        if (!check(!decodedTiff.isNull(), "encoded TIFF should decode"))
            return 1;
        if (!check(decodedTiff.colorSpace().isValid() &&
                       decodedTiff.colorSpace() == QColorSpace(QColorSpace::SRgb),
                   "TIFF should retain its sRGB profile"))
            return 1;
    }

    QImage untagged(1, 1, QImage::Format_RGBA8888);
    untagged.setPixelColor(0, 0, QColor(128, 128, 128, 255));
    const ColorPipeline::WorkingImage assumedSrgb =
        ColorPipeline::fromSourceImage(untagged, &error);
    if (!check(!assumedSrgb.isNull() &&
                   assumedSrgb.sourceProfile.contains(QStringLiteral("supposé")),
               "an untagged image should use and report the documented sRGB fallback"))
        return 1;
    if (!check(std::abs(imagetest::at<ipr::Vec4f>(assumedSrgb.linearRgba, 0, 0)[0] -
                        gray[0]) < 0.002f,
               "untagged input should be interpreted as sRGB"))
        return 1;

    ColorPipeline::WorkingImage outOfGamut;
    outOfGamut.linearRgba = ipr::Image::create({1, 1}, ipr::Depth::F32, 4);
    imagetest::at<ipr::Vec4f>(outOfGamut.linearRgba, 0, 0) =
        ipr::Vec4f(1.20f, 0.70f, 0.40f, 1.0f);
    WorkingColor::transform(outOfGamut.linearRgba, WorkingColor::fromSrgb());
    const ColorPipeline::WorkingImage gamutMapped =
        ColorPipeline::mapToSrgbGamut(outOfGamut, &error);
    const ipr::Vec4f mapped = imagetest::at<ipr::Vec4f>(gamutMapped.linearRgba, 0, 0);
    // In Oklab (#93): the hue of the colour kept, where clipping the red channel would turn it.
    const auto hueOf = [](const ipr::Vec3d &rgb) {
        const ipr::Vec3d lab = WorkingColor::toOklab(rgb);
        return std::atan2(lab[2], lab[1]) * 180.0 / 3.14159265358979;
    };
    const double sourceHue = hueOf({1.20, 0.70, 0.40});
    const double mappedHue = hueOf({mapped[0], mapped[1], mapped[2]});
    const double clippedHue = hueOf({1.0, 0.70, 0.40});
    if (!check(!gamutMapped.isNull() && mapped[0] <= 1.0f && mapped[0] >= 0.0f && mapped[1] >= 0.0f &&
                   mapped[1] <= 1.0f && mapped[2] >= 0.0f && mapped[2] <= 1.0f,
               "gamut mapping should bring the colour inside sRGB"))
        return 1;
    if (!check(std::abs(mappedHue - sourceHue) < 0.5 && std::abs(clippedHue - sourceHue) > 2.0,
               "gamut mapping should keep the hue instead of clipping channels"))
        return 1;
    // A colour of the gamut, its primaries included, comes out unchanged.
    ColorPipeline::WorkingImage primaries;
    primaries.linearRgba = ipr::Image::create({4, 1}, ipr::Depth::F32, 4);
    const ipr::Vec4f inGamut[4] = {{1, 0, 0, 1}, {0, 1, 0, 1}, {0, 0, 1, 1}, {0.3f, 0.5f, 0.2f, 1}};
    for (int x = 0; x < 4; ++x)
        imagetest::at<ipr::Vec4f>(primaries.linearRgba, 0, x) = inGamut[x];
    WorkingColor::transform(primaries.linearRgba, WorkingColor::fromSrgb());
    const ColorPipeline::WorkingImage kept = ColorPipeline::mapToSrgbGamut(primaries, &error);
    bool unchanged = !kept.isNull();
    for (int x = 0; unchanged && x < 4; ++x)
        for (int c = 0; c < 3; ++c)
            unchanged = unchanged && std::abs(imagetest::at<ipr::Vec4f>(kept.linearRgba, 0, x)[c] - inGamut[x][c]) < 1e-4f;
    if (!check(unchanged, "gamut mapping should leave the colours of sRGB as they are"))
        return 1;

    QImage translucent(1, 1, QImage::Format_RGBA8888);
    translucent.setPixelColor(0, 0, QColor(64, 100, 150, 96));
    translucent.setColorSpace(QColorSpace(QColorSpace::SRgb));
    const ColorPipeline::WorkingImage alphaInput =
        ColorPipeline::fromSourceImage(translucent, &error);
    const QImage alphaOutput = ColorPipeline::toSrgb(
        alphaInput, ColorPipeline::OutputFormat::Preview8Bit, &error);
    if (!check(!alphaOutput.isNull() &&
                   std::abs(alphaOutput.pixelColor(0, 0).alpha() - 96) <= 1,
               "straight alpha should be preserved by input and output conversion"))
        return 1;

    ColorPipeline::WorkingImage invalidType = ColorPipeline::sharedCopy(linear);
    invalidType.linearRgba = ipr::filled({1, 1}, ipr::Depth::F32, 3, 0.5);
    if (!check(ColorPipeline::toSrgb(
                   invalidType, ColorPipeline::OutputFormat::Preview8Bit,
                   &error).isNull(),
               "invalid working pixel layout should be rejected"))
        return 1;

    ColorPipeline::WorkingImage invalidValues = ColorPipeline::sharedCopy(linear);
    invalidValues.linearRgba = linear.linearRgba.clone();
    imagetest::at<ipr::Vec4f>(invalidValues.linearRgba, 0, 0)[0] =
        std::numeric_limits<float>::quiet_NaN();
    if (!check(ColorPipeline::toSrgb(
                   invalidValues, ColorPipeline::OutputFormat::Preview8Bit,
                   &error).isNull(),
               "non-finite working pixels should be rejected"))
        return 1;

    return 0;
}
