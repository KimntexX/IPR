#include "imageeditor.h"
#include "image_testing.h"
#include "RenderChain.h"
#include "CameraSignal.h"
#include "RecipeCodec.h"
#include "RenderStageCache.h"
#include "Sidecar.h"
#include "MaskAssets.h"
#include "controlled_memory.h"
#include "imageprovider.h"
#include "synthetic_dcp.h"
#include "Pixels.h"
#include "Resize.h"

#include <QCoreApplication>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QElapsedTimer>
#include <QTemporaryDir>
#include <QTimer>

#include <cmath>
#include <functional>
#include <iostream>
#include <limits>
#include <random>

// Friend of ImageEditor, as in the other tests of its private render.
class IprTestImageGenerator
{
public:
    using Settings = ImageEditor::Settings;
    static ColorPipeline::WorkingImage render(const ColorPipeline::WorkingImage &source, const Settings &settings,
                                              double pixelScale = 1.0, RenderStageCache *cache = nullptr)
    {
        return RenderChain::workingImage(source, settings, pixelScale, cache);
    }
};

namespace {

using Settings = IprTestImageGenerator::Settings;
using namespace LocalAdjustments;

bool passed = true;

void check(bool condition, const char *message)
{
    if (!condition) {
        std::cerr << "FAILED: " << message << '\n';
        passed = false;
    }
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

ipr::Image noisyRgb(const ipr::Size &size)
{
    ipr::Image rgb = ipr::Image::create(size, ipr::Depth::F32, 3);
    std::mt19937 random(5);
    std::normal_distribution<float> common(0.0f, 0.01f), own(0.0f, 0.006f);
    for (int y = 0; y < rgb.height(); ++y)
        for (int x = 0; x < rgb.width(); ++x) {
            const float shared = common(random);
            const float u = float(x) / float(rgb.width()), v = float(y) / float(rgb.height());
            const float r = own(random), g = own(random), b = own(random);
            imagetest::at<ipr::Vec3f>(rgb, y, x) = ipr::Vec3f(std::max(0.002f, 0.05f + 0.6f * u + shared + r),
                                                std::max(0.002f, 0.06f + 0.5f * v + shared + g),
                                                std::max(0.002f, 0.30f - 0.2f * u + shared + b));
        }
    return rgb;
}

ColorPipeline::WorkingImage rasterSource(const ipr::Size &size)
{
    ColorPipeline::WorkingImage image;
    image.linearRgba = ipr::opaque(noisyRgb(size));
    image.referenceWhiteBalanceKelvin = 5200.0;
    return image;
}

ColorPipeline::WorkingImage cameraSource(const ipr::Size &size, const QString &profile)
{
    CameraSignal::Source signal;
    signal.rgb = noisyRgb(size);
    signal.cameraMake = QStringLiteral("Canon");
    signal.cameraModel = QStringLiteral("EOS R6 Mark III");
    signal.whiteBalanceKelvin = 5200.0;
    signal.whiteBalanceApplied = true;
    signal.cameraNeutral = ipr::Vec3d(0.6, 1.0, 0.8);
    QString error;
    ColorPipeline::WorkingImage image = CameraSignal::render(std::move(signal), profile, {}, &error);
    if (image.isNull())
        std::cerr << "camera source: " << error.toStdString() << '\n';
    image.referenceWhiteBalanceKelvin = 5200.0;
    return image;
}

Shape wholeShape()
{
    Shape shape;
    shape.kind = Kind::Radial;
    shape.radiusX = 4.0f;
    shape.radiusY = 4.0f;
    shape.feather = 0.0f;
    return shape;
}

Mask wholeMask(LocalValues::Parameter parameter, float value)
{
    Mask mask;
    mask.shapes.push_back(wholeShape());
    mask.values[size_t(parameter)] = value;
    return mask;
}

double worstDifference(const ColorPipeline::WorkingImage &a, const ColorPipeline::WorkingImage &b)
{
    if (a.isNull() || b.isNull() || a.linearRgba.size() != b.linearRgba.size())
        return std::numeric_limits<double>::infinity();
    return ipr::largestDifference(a.linearRgba, b.linearRgba);
}

bool sameBytes(const ColorPipeline::WorkingImage &a, const ColorPipeline::WorkingImage &b)
{
    return worstDifference(a, b) == 0.0;
}

// A whole-zone mask at +X renders as the global setting at +X: the ADR's promise.
void sameAsGlobal(const ColorPipeline::WorkingImage &source, const char *name)
{
    struct Case
    {
        const char *name;
        LocalValues::Parameter parameter;
        float value;
        std::function<void(Settings &)> global;
        double tolerance;
    };
    const std::vector<Case> cases{
        {"exposure", LocalValues::Exposure, 1.0f, [](Settings &s) { s.brightness = 1.0f; }, 1e-4},
        {"contrast", LocalValues::Contrast, 40.0f, [](Settings &s) { s.contrast = 40; }, 1e-4},
        {"temperature", LocalValues::Temperature, 800.0f, [](Settings &s) { s.temperature = 6000; }, 1e-3},
        {"tint", LocalValues::Tint, 30.0f, [](Settings &s) { s.tint = 30; }, 1e-3},
        {"saturation", LocalValues::Saturation, 40.0f, [](Settings &s) { s.saturation = 40; }, 1e-3},
        {"vibrance", LocalValues::Vibrance, 40.0f, [](Settings &s) { s.vibrance = 40; }, 1e-3},
        {"shadows", LocalValues::Shadows, 50.0f, [](Settings &s) { s.shadows = 50; }, 1e-3},
        {"blacks", LocalValues::Blacks, -40.0f, [](Settings &s) { s.blacks = -40; }, 1e-3},
        {"highlights", LocalValues::Highlights, -50.0f, [](Settings &s) { s.highlights = -50; }, 1e-3},
        {"whites", LocalValues::Whites, 40.0f, [](Settings &s) { s.whites = 40; }, 1e-3},
        {"texture", LocalValues::Texture, 50.0f, [](Settings &s) { s.texture = 50; }, 1e-3},
        {"clarity", LocalValues::Clarity, 50.0f, [](Settings &s) { s.clarity = 50; }, 1e-3},
        {"dehaze", LocalValues::Dehaze, 40.0f, [](Settings &s) { s.dehaze = 40; }, 1e-3},
        {"denoise luminance", LocalValues::DenoiseLuminance, 40.0f, [](Settings &s) { s.denoiseLuminance = 40; }, 1e-3},
        {"denoise colour", LocalValues::DenoiseChrominance, 40.0f, [](Settings &s) { s.denoiseChrominance = 40; }, 1e-3},
        {"sharpening", LocalValues::Sharpening, 60.0f, [](Settings &s) { s.sharpeningAmount = 60; }, 1e-3},
    };
    for (const Case &entry : cases) {
        Settings global;
        entry.global(global);
        Settings local;
        local.localMasks.push_back(wholeMask(entry.parameter, entry.value));
        const double worst = worstDifference(IprTestImageGenerator::render(source, global), IprTestImageGenerator::render(source, local));
        if (!(worst <= entry.tolerance))
            std::cerr << name << ' ' << entry.name << ": worst " << worst << '\n';
        check(worst <= entry.tolerance, "a whole mask renders as the global setting");
    }
}

void rendering(const ColorPipeline::WorkingImage &source, const char *name)
{
    std::cerr << "-- " << name << '\n';
    const Settings neutral;
    const ColorPipeline::WorkingImage plain = IprTestImageGenerator::render(source, neutral);

    // Without an active mask, the render does not change by a bit.
    for (const std::function<void(Mask &)> &change : std::vector<std::function<void(Mask &)>>{
             [](Mask &m) { m.visible = false; }, [](Mask &m) { m.opacity = 0.0f; }, [](Mask &m) { m.values = {}; }, [](Mask &m) { m.shapes.clear(); }}) {
        Settings idle;
        Mask mask = wholeMask(LocalValues::Exposure, 1.0f);
        change(mask);
        idle.localMasks.push_back(mask);
        check(sameBytes(plain, IprTestImageGenerator::render(source, idle)), "an idle mask changes no bit");
    }

    sameAsGlobal(source, name);

    // Opacity weighs the value.
    Settings half;
    half.localMasks.push_back(wholeMask(LocalValues::Exposure, 1.0f));
    half.localMasks[0].opacity = 0.5f;
    Settings globalHalf;
    globalHalf.brightness = 0.5f;
    check(worstDifference(IprTestImageGenerator::render(source, half), IprTestImageGenerator::render(source, globalHalf)) <= 1e-4, "an opacity of half is half the value");

    // Masks add up: two of 0.5 EV are one of 1 EV; the order changes nothing.
    Settings two;
    two.localMasks = {wholeMask(LocalValues::Exposure, 0.5f), wholeMask(LocalValues::Exposure, 0.5f)};
    Settings one;
    one.brightness = 1.0f;
    check(worstDifference(IprTestImageGenerator::render(source, two), IprTestImageGenerator::render(source, one)) <= 1e-4, "masks add up");
    Settings withGlobal;
    withGlobal.brightness = 0.25f;
    withGlobal.localMasks = {wholeMask(LocalValues::Exposure, 0.75f)};
    check(worstDifference(IprTestImageGenerator::render(source, withGlobal), IprTestImageGenerator::render(source, one)) <= 1e-4, "and add to the global value");

    Settings ab, ba;
    Mask a = wholeMask(LocalValues::Exposure, 0.4f), b = wholeMask(LocalValues::Contrast, 30.0f);
    a.shapes[0].radiusX = a.shapes[0].radiusY = 0.3f;
    a.shapes[0].feather = 0.5f;
    ab.localMasks = {a, b};
    ba.localMasks = {b, a};
    check(sameBytes(IprTestImageGenerator::render(source, ab), IprTestImageGenerator::render(source, ba)), "their order changes nothing");

    // A zone acts in it and only there: the top half here, away from its soft edge.
    Settings zone;
    Mask top;
    Shape gradient;
    gradient.kind = Kind::Linear;
    gradient.start = {0.5f, 0.45f};
    gradient.end = {0.5f, 0.55f};
    top.shapes.push_back(gradient);
    top.values[size_t(LocalValues::Exposure)] = 1.0f;
    zone.localMasks.push_back(top);
    Settings oneEv;
    oneEv.brightness = 1.0f;
    const ColorPipeline::WorkingImage zoned = IprTestImageGenerator::render(source, zone);
    const ColorPipeline::WorkingImage lifted = IprTestImageGenerator::render(source, oneEv);
    const int rows = zoned.linearRgba.height(), cols = zoned.linearRgba.width();
    const ipr::Recti upper(0, 0, cols, rows * 2 / 5), lower(0, rows * 3 / 5, cols, rows - rows * 3 / 5);
    check(ipr::largestDifference(zoned.linearRgba.copy(upper), lifted.linearRgba.copy(upper)) <= 1e-4,
          "inside its zone, the whole effect");
    check(ipr::largestDifference(zoned.linearRgba.copy(lower), plain.linearRgba.copy(lower)) <= 1e-4, "outside it, nothing");

    // A cached render resumes rightly: a change of mask is never served from the cache. The
    // cache keeps the tones' stage first: the mask must change a value that lies in it.
    RenderStageCache cache;
    Settings first;
    first.localMasks = {wholeMask(LocalValues::Exposure, 1.0f)};
    Settings second = first;
    second.localMasks[0].values[size_t(LocalValues::Exposure)] = -1.0f;
    IprTestImageGenerator::render(source, first, 1.0, &cache);
    const ColorPipeline::WorkingImage cached = IprTestImageGenerator::render(source, second, 1.0, &cache);
    check(sameBytes(cached, IprTestImageGenerator::render(source, second)), "a changed mask is not served from the cache");
    const ColorPipeline::WorkingImage again = IprTestImageGenerator::render(source, second, 1.0, &cache);
    check(sameBytes(again, cached), "and a same one renders the same from it");
    Settings removed;
    check(sameBytes(IprTestImageGenerator::render(source, removed, 1.0, &cache), plain), "removing it comes back to the plain render");

    // Maps kept for the masks do not outlive what they depend on: the frame, or another slider's render.
    RenderStageCache framed;
    Settings straight;
    straight.localMasks = {top};
    Settings turned = straight;
    turned.geometry.quarterTurns = 1;
    Settings moved = straight;
    moved.contrast = 20;
    IprTestImageGenerator::render(source, straight, 1.0, &framed);
    check(sameBytes(IprTestImageGenerator::render(source, turned, 1.0, &framed), IprTestImageGenerator::render(source, turned)), "a turn draws the masks again");
    IprTestImageGenerator::render(source, straight, 1.0, &framed);
    check(sameBytes(IprTestImageGenerator::render(source, moved, 1.0, &framed), IprTestImageGenerator::render(source, moved)), "another slider renders rightly with kept maps");
}

void withRange(const ColorPipeline::WorkingImage &source)
{
    // The whole range is the whole image, and acts as the global setting.
    Settings all;
    Shape every;
    every.kind = Kind::LuminanceRange;
    Mask mask;
    mask.shapes.push_back(every);
    mask.values[size_t(LocalValues::Exposure)] = 1.0f;
    all.localMasks.push_back(mask);
    Settings global;
    global.brightness = 1.0f;
    check(worstDifference(IprTestImageGenerator::render(source, all), IprTestImageGenerator::render(source, global)) <= 1e-4, "a whole range acts as the global setting");

    // A range of dark tones leaves the bright ones, and follows the image through a turn.
    Settings dark;
    mask.shapes[0].rangeLow = 0.0f;
    mask.shapes[0].rangeHigh = 0.4f;
    mask.shapes[0].rangeFeather = 0.02f;
    dark.localMasks.push_back(mask);
    dark.geometry.quarterTurns = 1;
    Settings plainTurned;
    plainTurned.geometry.quarterTurns = 1;
    const ColorPipeline::WorkingImage plain = IprTestImageGenerator::render(source, plainTurned);
    const ColorPipeline::WorkingImage lifted = IprTestImageGenerator::render(source, dark);
    const ipr::Image luminance = rangeLuminance(ipr::withoutAlpha(plain.linearRgba));
    int darkRaised = 0, darkTotal = 0, brightKept = 0, brightTotal = 0;
    for (int y = 0; y < plain.linearRgba.height(); ++y)
        for (int x = 0; x < plain.linearRgba.width(); ++x) {
            const float tone = imagetest::at<float>(luminance, y, x);
            const float before = imagetest::at<ipr::Vec4f>(plain.linearRgba, y, x)[1], after = imagetest::at<ipr::Vec4f>(lifted.linearRgba, y, x)[1];
            if (tone < 0.35f) {
                ++darkTotal;
                // A profile can leave a dark colour below zero: an exposure scales it all the same.
                darkRaised += std::abs(after) > std::abs(before) * 1.2f;
            } else if (tone > 0.5f) {
                ++brightTotal;
                brightKept += std::abs(after - before) < 1e-4f;
            }
        }
    if (darkRaised < darkTotal * 95 / 100 || brightKept < brightTotal * 95 / 100)
        std::cerr << "dark " << darkRaised << '/' << darkTotal << " bright " << brightKept << '/' << brightTotal << '\n';
    check(darkTotal > 0 && darkRaised >= darkTotal * 95 / 100, "the dark tones are lifted");
    check(brightTotal > 0 && brightKept >= brightTotal * 95 / 100, "the bright ones are not");
}

void withGeometry(const ColorPipeline::WorkingImage &source)
{
    // Masks live on the canvas: a mask on its top stays there, whatever the transform,
    // including for the settings that act on the camera signal before the geometry.
    for (const std::function<void(Geometry::Settings &)> &transform : std::vector<std::function<void(Geometry::Settings &)>>{
             [](Geometry::Settings &g) { g.rotation = 6.0f; }, [](Geometry::Settings &g) { g.quarterTurns = 1; },
             [](Geometry::Settings &g) { g.flipVertical = true; }, [](Geometry::Settings &g) { g.vertical = 20; }}) {
        Settings framed;
        transform(framed.geometry);
        const ColorPipeline::WorkingImage plain = IprTestImageGenerator::render(source, framed);
        Settings masked = framed;
        Mask top;
        top.frame = framed.geometry; // created on this already transformed canvas
        Shape gradient;
        gradient.kind = Kind::Linear;
        gradient.start = {0.5f, 0.45f};
        gradient.end = {0.5f, 0.55f};
        top.shapes.push_back(gradient);
        top.values[size_t(LocalValues::Exposure)] = 1.0f;
        masked.localMasks.push_back(top);
        const ColorPipeline::WorkingImage zoned = IprTestImageGenerator::render(source, masked);
        check(zoned.linearRgba.size() == plain.linearRgba.size(), "the canvas stays the same");
        const int rows = plain.linearRgba.height(), cols = plain.linearRgba.width();
        const auto meanOf = [](const ipr::Image &image, const ipr::Recti &area) {
            const std::vector<double> mean = ipr::meanOf(image.copy(area));
            return (mean[0] + mean[1] + mean[2]) / 3.0;
        };
        // Inside the image, away from the zones a transform empties.
        const ipr::Recti upper(cols / 4, rows / 8, cols / 2, rows / 4), lower(cols / 4, rows * 5 / 8, cols / 2, rows / 4);
        const double gain = meanOf(zoned.linearRgba, upper) / std::max(1e-6, meanOf(plain.linearRgba, upper));
        const double unchanged = meanOf(zoned.linearRgba, lower) / std::max(1e-6, meanOf(plain.linearRgba, lower));
        if (gain < 1.3 || std::abs(unchanged - 1.0) > 0.002)
            std::cerr << "gain " << gain << " unchanged " << unchanged << '\n';
        check(gain >= 1.3, "the canvas's top is lifted");
        check(std::abs(unchanged - 1.0) <= 0.002, "and its bottom is not");
    }
}

void resolutions(const ColorPipeline::WorkingImage &source)
{
    // A preview shows at its size what the export shows at its own: same zone, same effect.
    Settings settings;
    Mask mask;
    Shape round;
    round.kind = Kind::Radial;
    round.center = {0.4f, 0.6f};
    round.radiusX = 0.3f;
    round.radiusY = 0.3f;
    round.feather = 0.7f;
    mask.shapes.push_back(round);
    mask.values[size_t(LocalValues::Exposure)] = 1.0f;
    settings.localMasks.push_back(mask);
    ColorPipeline::WorkingImage small = ColorPipeline::sharedCopy(source);
    small.linearRgba = ipr::resizedBy(source.linearRgba, 0.5, 0.5, ipr::Interpolation::Area);
    const ColorPipeline::WorkingImage full = IprTestImageGenerator::render(source, settings);
    const ColorPipeline::WorkingImage preview = IprTestImageGenerator::render(small, settings, 0.5);
    const double worst = ipr::largestDifference(ipr::resized(full.linearRgba, preview.linearRgba.size(), ipr::Interpolation::Area),
                                                preview.linearRgba);
    if (worst > 0.02)
        std::cerr << "resolution worst " << worst << '\n';
    check(worst <= 0.02, "the zone is the same at both resolutions");
}

void codec()
{
    Settings settings;
    Mask mask;
    mask.name = QStringLiteral("Ciel é");
    mask.opacity = 0.75f;
    mask.visible = false;
    Shape radial;
    radial.kind = Kind::Radial;
    radial.center = {0.3f, 0.7f};
    radial.radiusX = 0.2f;
    radial.radiusY = 0.4f;
    radial.angle = 30.0f;
    radial.feather = 0.6f;
    radial.inverted = true;
    Shape stroked;
    stroked.kind = Kind::Brush;
    stroked.combine = Combine::Subtract;
    BrushStroke stroke;
    stroke.points = {{0.1f, 0.2f}, {0.3f, 0.4f}, {0.5f, 0.6f}};
    stroke.size = 0.08f;
    stroke.feather = 0.3f;
    stroke.flow = 0.9f;
    stroked.strokes.push_back(stroke);
    Shape linear;
    linear.combine = Combine::Intersect;
    linear.start = {-0.5f, 0.1f};
    linear.end = {1.5f, 0.9f};
    Shape range;
    range.kind = Kind::LuminanceRange;
    range.combine = Combine::Intersect;
    range.rangeLow = 0.2f;
    range.rangeHigh = 0.6f;
    range.rangeFeather = 0.05f;
    mask.shapes = {radial, stroked, linear, range};
    mask.values[size_t(LocalValues::Exposure)] = 0.5f;
    mask.values[size_t(LocalValues::Sharpening)] = 60.0f;
    settings.localMasks.push_back(mask);

    const QCborMap map = RecipeCodec::encodeSettings(settings);
    Settings read;
    read.localMasks.push_back(Mask{});
    check(RecipeCodec::decodeSettings(map, read), "a recipe with masks reads back");
    check(read.localMasks.size() == 1 && read.localMasks[0] == mask, "the same masks");

    // Through bytes: CBOR keeps floats exactly enough for a same render.
    const QByteArray bytes = QCborValue(map).toCbor();
    Settings throughBytes;
    check(RecipeCodec::decodeSettings(QCborValue::fromCbor(bytes).toMap(), throughBytes) && throughBytes.localMasks == settings.localMasks, "through bytes too");

    // A recipe without masks: no section, and reading one clears what was there.
    const QCborMap plain = RecipeCodec::encodeSettings(Settings{});
    check(!plain.contains(QStringLiteral("localMasks")), "no masks write nothing");
    Settings cleared;
    cleared.localMasks.push_back(mask);
    check(RecipeCodec::decodeSettings(plain, cleared) && cleared.localMasks.empty(), "an older recipe has no masks");

    // What cannot be masks is refused, not guessed; a setting from a later version is skipped.
    QCborMap broken = map;
    broken.insert(QStringLiteral("localMasks"), QCborArray{QStringLiteral("not a mask")});
    Settings refused;
    check(!RecipeCodec::decodeSettings(broken, refused), "a mask of the wrong type is refused");
    QCborMap unknownKind = RecipeCodec::encodeSettings(settings);
    QCborArray masks = unknownKind.value(QStringLiteral("localMasks")).toArray();
    QCborMap first = masks.at(0).toMap();
    QCborArray shapes = first.value(QStringLiteral("shapes")).toArray();
    QCborMap shape = shapes.at(0).toMap();
    shape.insert(QStringLiteral("kind"), QStringLiteral("hexagon"));
    shapes[0] = shape;
    first.insert(QStringLiteral("shapes"), shapes);
    QCborMap values = first.value(QStringLiteral("values")).toMap();
    values.insert(QStringLiteral("fromTheFuture"), 3.0);
    first.insert(QStringLiteral("values"), values);
    masks[0] = first;
    unknownKind.insert(QStringLiteral("localMasks"), masks);
    check(!RecipeCodec::decodeSettings(unknownKind, refused), "an unknown shape is refused");
    shape.insert(QStringLiteral("kind"), QStringLiteral("radial"));
    shapes[0] = shape;
    first.insert(QStringLiteral("shapes"), shapes);
    masks[0] = first;
    unknownKind.insert(QStringLiteral("localMasks"), masks);
    Settings future;
    check(RecipeCodec::decodeSettings(unknownKind, future) && future.localMasks.size() == 1, "an unknown setting is skipped");
    check(future.localMasks[0].values[size_t(LocalValues::Exposure)] == 0.5f, "the others stay");
}

QString writePng(const QString &directory, const QString &name, int width, int height)
{
    QImage image(width, height, QImage::Format_RGBA8888);
    for (int y = 0; y < height; ++y)
        for (int x = 0; x < width; ++x)
            image.setPixelColor(x, y, QColor(60 + 100 * x / width, 60 + 100 * y / height, 110, 255));
    const QString path = QDir(directory).filePath(name);
    return image.save(path, "PNG") ? QFileInfo(path).canonicalFilePath() : QString();
}

void anchoredRotation(const ColorPipeline::WorkingImage &source)
{
    Settings settings;
    Mask cone;
    Shape shape; shape.kind = Kind::Triangle; shape.diffusion = .7f;
    cone.shapes.push_back(shape); cone.values[size_t(LocalValues::Exposure)] = 1;
    settings.localMasks.push_back(cone);
    Mask round;
    shape.kind = Kind::Radial; shape.center = {.3f,.4f};
    round.shapes.push_back(shape); round.values[size_t(LocalValues::Shadows)] = 25;
    settings.localMasks.push_back(round);
    RenderStageCache cache;
    RenderStageCache fastCache;
    const auto gestureSource = RenderChain::editProxy(source, 512);
    QElapsedTimer timer;
    // The warm-up pays for camera development once, as opening the masked photo does.
    check(!RenderChain::workingImage(source, settings, .5, &cache).isNull(), "masked camera warm-up");
    check(!RenderChain::workingImage(gestureSource, settings, .25, &fastCache).isNull(), "gesture proxy warm-up");
    for (int angle : {2,4,6,8}) {
        settings.geometry.rotation = float(angle);
        timer.start();
        const auto reused = RenderChain::workingImage(source,settings,.5,&cache);
        const double cachedMs = double(timer.nsecsElapsed())/1e6;
        timer.restart();
        const auto fresh = RenderChain::workingImage(source,settings,.5);
        const double freshMs = double(timer.nsecsElapsed())/1e6;
        check(!fresh.isNull() && !reused.isNull() && ipr::largestDifference(fresh.linearRgba,reused.linearRgba) == 0,
              "camera reuse is bit identical after a masked rotation");
        timer.restart();
        const auto gesture = RenderChain::workingImage(gestureSource,settings,.25,&fastCache);
        const double gestureMs = double(timer.nsecsElapsed())/1e6;
        check(!gesture.isNull() && gesture.linearRgba.width() == 512, "geometry gesture uses the explicit reduced proxy");
        std::cout << "mask-rotation angle=" << angle << " cached_ms=" << cachedMs << " uncached_ms=" << freshMs
                  << " gesture_ms=" << gestureMs << '\n';
    }
    settings.localMasks[0].values[size_t(LocalValues::Exposure)] = -.5f;
    auto changed = RenderChain::workingImage(source,settings,.5,&cache);
    auto plain = RenderChain::workingImage(source,settings,.5);
    check(!changed.isNull() && !plain.isNull() && ipr::largestDifference(changed.linearRgba,plain.linearRgba) == 0,
          "changing mask exposure invalidates the pre-geometry camera cache");
}

void reordering(const QDir &folder)
{
    const QString photo = writePng(folder.path(), QStringLiteral("order.png"), 120, 80);
    ImageProvider provider;
    ImageEditor editor(&provider, nullptr, nullptr, controlledMemory);
    editor.loadImage(QUrl::fromLocalFile(photo));
    const auto settled = [&] { return waitFor([&] { return editor.hasImage() && !editor.busy(); }); };
    const bool loaded = settled();
    check(loaded, "reorder source loads");
    if (!loaded) return;
    for (const QString &kind : {QStringLiteral("radial"), QStringLiteral("triangle"), QStringLiteral("trapezoid")}) {
        check(editor.maskControls()->add(kind) >= 0 && settled(), "reorder mask added");
    }
    editor.maskControls()->setValue(1, QStringLiteral("exposure"), 0.5);
    check(settled(), "reorder value recorded");
    const QVariantList original = editor.maskControls()->items();
    const qsizetype steps = editor.historySteps().size();
    check(!editor.maskControls()->move(-1, 0) && !editor.maskControls()->move(0, 3), "invalid moves refused");
    check(editor.maskControls()->move(1, 1) && settled() && editor.historySteps().size() == steps,
          "same-position move leaves history alone");
    check(editor.maskControls()->move(2, 0) && settled(), "move to the front");
    check(editor.maskControls()->items() == QVariantList{original[2], original[0], original[1]}, "all mask data follows order");
    check(editor.historySteps().size() == steps + 1, "one move is one history step");
    editor.undo();
    check(settled() && editor.maskControls()->items() == original, "undo restores exact mask list");
    editor.redo();
    check(settled() && editor.maskControls()->items()[0] == original[2], "redo restores order");
    editor.saveCurrentAdjustments();
    const auto saved = Sidecar::read(photo);
    check(saved && LocalAdjustments::describeOnCanvas(saved->settings.localMasks, saved->settings.geometry, {120,80}) == editor.maskControls()->items(), "sidecar retains order");
    check(editor.maskControls()->move(0, 2) && settled() && editor.maskControls()->items() == original, "move back to the end");
    {
        // Names stay apart: a removal frees no number still shown, and a copy says it is one.
        const auto names = [&] {
            QStringList list;
            for (const QVariant &item : editor.maskControls()->items())
                list << item.toMap().value(QStringLiteral("name")).toString();
            return list;
        };
        editor.maskControls()->remove(1);
        check(settled() && names() == QStringList{QStringLiteral("Masque 1"), QStringLiteral("Masque 3")}, "a mask removed");
        const int made = editor.maskControls()->add(QStringLiteral("radial"));
        check(made == 2 && settled() && names().at(2) == QStringLiteral("Masque 4"), "a new mask takes a number not in use");
        check(editor.maskControls()->duplicate(2) == 3 && settled() && editor.maskControls()->duplicate(2) == 3 && settled() &&
              names() == QStringList{QStringLiteral("Masque 1"), QStringLiteral("Masque 3"), QStringLiteral("Masque 4"),
                                     QStringLiteral("Masque 4 (copie 2)"), QStringLiteral("Masque 4 (copie)")},
              "each copy has a name of its own");
        for (int i = 0; i < 4; ++i)
            editor.undo();
        check(settled() && editor.maskControls()->items() == original, "undo brings the three masks back");
    }
    editor.geometryControls()->setValue(QStringLiteral("rotation"), 19);
    check(settled(), "anchored geometry change renders");
    editor.saveCurrentAdjustments();
    const auto rotated = Sidecar::read(photo);
    check(rotated && rotated->settings.geometry.rotation == 19 && rotated->settings.localMasks[0].frame.rotation == 0,
          "rotation keeps the original creation frame in the saved recipe");
    editor.undo();
    check(settled() && editor.geometryControls()->values().value("rotation").toDouble() == 0 && editor.maskControls()->items() == original,
          "one undo restores geometry and mask projection together");
}

// An object mask reopens with its pixels from .ipr-data; a lost asset is reported, not fatal.
void objectAssets(const QDir &folder)
{
    const QString photo = writePng(folder.path(), QStringLiteral("object.png"), 120, 80);
    ipr::Image pixels = ipr::Image::zeros({60, 40}, ipr::Depth::U8, 1);
    for (int y = 10; y < 30; ++y)
        for (int x = 10; x < 40; ++x)
            pixels.mutableRow<std::uint8_t>(y)[x] = 255;
    LocalAdjustments::Shape object;
    object.kind = LocalAdjustments::Kind::Object;
    object.objectAsset = MaskAssets::store(photo, pixels);
    object.objectClicks = {{{0.4f, 0.5f}, true}};
    LocalAdjustments::Mask mask;
    mask.values[0] = 1.0f;
    mask.shapes.push_back(object);
    Sidecar::Document document;
    document.settings.localMasks.push_back(mask);
    check(LocalAdjustments::validAssetName(object.objectAsset) && Sidecar::write(photo, document), "object sidecar written");
    const auto shapeOf = [](ImageEditor &editor) {
        const QVariantList masks = editor.maskControls()->items();
        return masks.isEmpty() ? QVariantMap{} : masks[0].toMap().value(QStringLiteral("shapes")).toList().value(0).toMap();
    };
    {
        ImageProvider provider;
        ImageEditor editor(&provider, nullptr, nullptr, controlledMemory);
        editor.loadImage(QUrl::fromLocalFile(photo));
        check(waitFor([&] { return editor.hasImage() && !editor.busy(); }), "object photo loads");
        const QVariantMap shape = shapeOf(editor);
        check(shape.value(QStringLiteral("kind")).toString() == QStringLiteral("object") &&
              !shape.value(QStringLiteral("missing")).toBool() && shape.value(QStringLiteral("clicks")).toInt() == 1,
              "the object reopens with its pixels");
        editor.maskControls()->setValue(0, QStringLiteral("exposure"), 0.5);
        check(waitFor([&] { return !editor.busy(); }), "an edit after reopening");
        editor.undo();
        check(waitFor([&] { return !editor.busy(); }) && !shapeOf(editor).value(QStringLiteral("missing")).toBool(),
              "an undo keeps the object's pixels");
    }
    check(QDir(MaskAssets::folder(photo)).removeRecursively(), "asset folder removed");
    {
        ImageProvider provider;
        ImageEditor editor(&provider, nullptr, nullptr, controlledMemory);
        editor.loadImage(QUrl::fromLocalFile(photo));
        check(waitFor([&] { return editor.hasImage() && !editor.busy(); }), "photo loads without its asset");
        check(shapeOf(editor).value(QStringLiteral("missing")).toBool() &&
              editor.statusMessage().contains(QStringLiteral("introuvable")), "a lost asset is reported, the recipe kept");
    }
}

void commands(const QDir &folder)
{
    const QString photo = writePng(folder.path(), QStringLiteral("photo.png"), 120, 80);
    const QString other = writePng(folder.path(), QStringLiteral("other.png"), 120, 80);
    ImageProvider provider;
    ImageEditor editor(&provider, nullptr, nullptr, controlledMemory);
    const auto settled = [&] { return waitFor([&] { return !editor.busy(); }); };
    const auto load = [&](const QString &path) {
        editor.loadImage(QUrl::fromLocalFile(path));
        return waitFor([&] { return editor.hasImage() && !editor.busy() && editor.imageSource().size() > 0; });
    };

    // Before any photo, nothing can be added.
    check(editor.maskControls()->add(QStringLiteral("radial")) == -1, "no photo, no mask");
    check(load(photo), "the photo loads");
    check(editor.maskControls()->items().isEmpty(), "it starts without masks");
    const QImage before = provider.image();

    // A mask without a value changes nothing on the image.
    check(editor.maskControls()->add(QStringLiteral("hexagon")) == -1, "an unknown kind is refused");
    const int mask = editor.maskControls()->add(QStringLiteral("radial"));
    check(mask == 0 && editor.maskControls()->items().size() == 1, "a mask is added");
    check(settled(), "it settles");
    check(provider.image() == before, "without a value it changes no pixel");

    // Its value acts in its zone.
    editor.maskControls()->setValue(mask, QStringLiteral("exposure"), 1.0);
    check(settled(), "the value renders");
    QImage lifted = provider.image();
    check(qRed(lifted.pixel(60, 40)) > qRed(before.pixel(60, 40)) + 10, "the centre is lifted");
    check(qRed(lifted.pixel(2, 2)) == qRed(before.pixel(2, 2)), "outside the zone, nothing");

    // Each command can be undone, as one step of the history.
    const qsizetype steps = editor.historySteps().size();
    editor.maskControls()->setVisible(mask, false);
    check(settled() && provider.image() == before, "a hidden mask does not act");
    check(editor.historySteps().size() == steps + 1, "hiding it is one step");
    editor.undo();
    check(settled() && editor.maskControls()->items().at(0).toMap().value(QStringLiteral("visible")).toBool(), "an undo brings it back");
    check(provider.image() == lifted, "with its effect");

    // A long press on a mask's slider holds its value, or the whole mask, off the view only.
    const qsizetype stepsBeforeHold = editor.historySteps().size();
    editor.suspendAdjustments({QStringLiteral("mask/0/exposure")}, true);
    check(settled() && provider.image() == before, "a mask value held off does not act");
    editor.suspendAdjustments({QStringLiteral("mask/0/exposure")}, false);
    check(settled() && provider.image() == lifted, "the release gives it back");
    editor.suspendAdjustments({QStringLiteral("mask/0")}, true);
    check(settled() && provider.image() == before, "a whole mask held off does not act");
    editor.suspendAdjustments({QStringLiteral("mask/0")}, false);
    check(settled() && provider.image() == lifted, "the release gives the mask back");
    check(editor.historySteps().size() == stepsBeforeHold &&
          editor.maskControls()->items().at(0).toMap().value(QStringLiteral("visible")).toBool(),
          "holding a mask off records nothing and changes no mask");
    editor.suspendAdjustments({QStringLiteral("mask/3")}, true);
    check(!editor.busy(), "a mask that does not exist cannot be held off");

    // Shape fields, bounded, and refused when they are not what they should be.
    editor.maskControls()->setShape(mask, 0, {{QStringLiteral("center"), QVariantList{0.1, 0.1}}, {QStringLiteral("radiusX"), 0.1}, {QStringLiteral("feather"), 5.0}});
    check(settled(), "a moved shape renders");
    const QVariantMap moved = editor.maskControls()->items().at(0).toMap().value(QStringLiteral("shapes")).toList().at(0).toMap();
    check(moved.value(QStringLiteral("feather")).toDouble() == 1.0, "a value out of range is bounded");
    check(moved.value(QStringLiteral("center")).toList().at(0).toDouble() < 0.11, "the shape has moved");
    editor.maskControls()->setShape(mask, 0, {{QStringLiteral("center"), QStringLiteral("nowhere")}});
    editor.maskControls()->setShape(mask, 0, {{QStringLiteral("nothing"), 1}});
    check(editor.maskControls()->items().at(0).toMap().value(QStringLiteral("shapes")).toList().at(0).toMap().value(QStringLiteral("center")).toList().at(0).toDouble() < 0.11, "a wrong field changes nothing");

    // Bad indexes and values do nothing.
    const QVariantList unchanged = editor.maskControls()->items();
    editor.maskControls()->setValue(7, QStringLiteral("exposure"), 1.0);
    editor.maskControls()->setValue(mask, QStringLiteral("nothing"), 1.0);
    editor.maskControls()->setValue(mask, QStringLiteral("exposure"), std::numeric_limits<double>::quiet_NaN());
    editor.maskControls()->setOpacity(-1, 0.5);
    editor.maskControls()->setOpacity(mask, std::numeric_limits<double>::infinity());
    editor.maskControls()->remove(9);
    editor.maskControls()->removeShape(mask, 9);
    editor.maskControls()->setShape(mask, 9, {{QStringLiteral("radiusX"), 0.2}});
    check(editor.maskControls()->items() == unchanged, "bad commands change nothing");
    check(editor.maskControls()->duplicate(9) == -1 && editor.maskControls()->addShape(9, QStringLiteral("radial"), QStringLiteral("add")) == -1, "and add nothing");
    check(editor.maskControls()->addShape(mask, QStringLiteral("radial"), QStringLiteral("nothing")) == -1, "an unknown combination is refused");

    // A brush: strokes on its shape only; a stroke is one step.
    const int brush = editor.maskControls()->add(QStringLiteral("brush"));
    check(brush == 1, "a second mask");
    editor.maskControls()->setValue(brush, QStringLiteral("contrast"), 30.0);
    settled();
    const qsizetype beforeStroke = editor.historySteps().size();
    editor.maskControls()->addStroke(brush, 0, {0.2, 0.2, 0.8, 0.8}, 0.1, 0.5, 1.0);
    check(settled() && editor.historySteps().size() == beforeStroke + 1, "a stroke is one step");
    check(editor.maskControls()->items().at(brush).toMap().value(QStringLiteral("shapes")).toList().at(0).toMap().value(QStringLiteral("strokes")).toInt() == 1, "the stroke is kept");
    editor.maskControls()->addStroke(brush, 0, {0.2, 0.2, 0.8}, 0.1, 0.5, 1.0);
    editor.maskControls()->addStroke(brush, 0, {}, 0.1, 0.5, 1.0);
    editor.maskControls()->addStroke(mask, 0, {0.5, 0.5}, 0.1, 0.5, 1.0);
    check(editor.maskControls()->items().at(brush).toMap().value(QStringLiteral("shapes")).toList().at(0).toMap().value(QStringLiteral("strokes")).toInt() == 1, "malformed points add none");
    check(editor.maskControls()->items().at(mask).toMap().value(QStringLiteral("shapes")).toList().at(0).toMap().value(QStringLiteral("strokes")).toInt() == 0, "nor a radial shape");

    // A duplicate, then a shape added to it, removed again.
    const int copy = editor.maskControls()->duplicate(brush);
    check(copy == 2 && editor.maskControls()->items().size() == 3, "a mask can be duplicated");
    const int added = editor.maskControls()->addShape(copy, QStringLiteral("linear"), QStringLiteral("subtract"));
    check(added == 1, "a shape can be added");
    editor.maskControls()->removeShape(copy, added);
    editor.maskControls()->remove(copy);
    check(settled() && editor.maskControls()->items().size() == 2, "and removed");
    editor.maskControls()->setName(brush, QStringLiteral("Visage"));
    check(editor.maskControls()->items().at(brush).toMap().value(QStringLiteral("name")).toString() == QStringLiteral("Visage"), "a mask can be named");

    // Saved with the photo, and back when it reopens; the other photo has its own.
    check(settled(), "the render settles");
    editor.saveCurrentAdjustments();
    const auto saved = Sidecar::read(photo);
    check(saved && saved->settings.localMasks.size() == 2, "the masks are saved in the sidecar");
    check(load(other) && editor.maskControls()->items().isEmpty(), "another photo has its own");
    editor.setAdjustment(QStringLiteral("contrast"), 25);
    check(settled(), "the other photo renders");
    editor.copyAdjustments();
    check(load(photo) && editor.maskControls()->items().size() == 2, "reopening a photo restores its masks");

    // Pasting edits keeps the target's zones, drawn for it.
    editor.pasteAdjustments();
    check(settled() && editor.maskControls()->items().size() == 2 && editor.adjustmentValue(QStringLiteral("contrast")) == 25, "a paste keeps the target's masks");

    // Its zone can be shown in the preview: colour inside, grey outside; it is never kept.
    const int shown = editor.maskControls()->add(QStringLiteral("radial"));
    editor.maskControls()->setValue(shown, QStringLiteral("saturation"), 1.0);
    check(settled(), "a mask to show");
    const QImage plainView = provider.image();
    editor.maskControls()->setOverlay(shown);
    check(editor.maskControls()->overlay() == shown, "its zone is asked for");
    check(settled(), "the overlay renders");
    const QImage overlaid = provider.image();
    const auto greyAt = [&](int x, int y) {
        const QRgb pixel = overlaid.pixel(x, y);
        return qAbs(qRed(pixel) - qGreen(pixel)) <= 2 && qAbs(qGreen(pixel) - qBlue(pixel)) <= 2;
    };
    // Beside the middle: the chart is a neutral grey at its very centre.
    check(!greyAt(72, 40), "colour inside the zone");
    check(greyAt(2, 2), "grey outside it");
    editor.saveCurrentAdjustments();
    check(Sidecar::read(photo) && !QCborValue(RecipeCodec::encodeSettings(Sidecar::read(photo)->settings)).toCbor().contains("overlay"), "nothing of it is saved");
    const QString exported = folder.filePath(QStringLiteral("overlay.png"));
    editor.exportImage(QUrl::fromLocalFile(exported), QStringLiteral("PNG"), 100);
    check(waitFor([&] { return QFile::exists(exported) && !editor.busy(); }), "an export runs");
    const QImage written(exported);
    check(!written.isNull() && qAbs(qBlue(written.pixel(2, 2)) - qRed(written.pixel(2, 2))) > 20, "and an export shows no overlay");
    editor.maskControls()->setOverlay(99);
    check(settled() && provider.image() == plainView, "an index out of range shows nothing");
    editor.maskControls()->setOverlay(-1);
    check(settled() && provider.image() == plainView, "removing it brings the image back");
    editor.maskControls()->remove(shown);
    check(settled(), "the mask goes");

    // The general reset removes them, like the other edits.
    editor.resetAdjustments();
    check(settled() && editor.maskControls()->items().isEmpty(), "a reset clears them");
    check(provider.image() == before, "and the first image is back");
    editor.undo();
    check(settled() && editor.maskControls()->items().size() == 2, "an undo restores them");
}

void refinement(const QDir &folder)
{
    const auto path = folder.filePath(QStringLiteral("refinement.png"));
    const auto other = folder.filePath(QStringLiteral("refinement-other.png"));
    QImage photo(128, 84, QImage::Format_RGB888);
    for (int y = 0; y < photo.height(); ++y) {
        for (int x = 0; x < photo.width(); ++x)
            photo.setPixelColor(x, y, x < 64 ? QColor(20, 30, 40) : QColor(130, 155, 190));
    }
    check(photo.save(path) && photo.save(other), "edge fixtures are saved");
    ImageProvider provider;
    ImageEditor editor(&provider, nullptr, nullptr, controlledMemory);
    const auto load = [&](const QString &file) {
        editor.loadImage(QUrl::fromLocalFile(file));
        return waitFor([&] { return editor.hasImage() && !editor.busy() && !editor.imageSource().isEmpty(); }, 10000);
    };
    const auto settled = [&] { return waitFor([&] { return !editor.busy() && !editor.maskRefinementBusy(); }, 10000); };
    if (!load(path)) {
        check(false, "refinement photo opens");
        return;
    }
    const int mask = editor.maskControls()->add(QStringLiteral("polygon"));
    check(mask == 0 && !editor.canRefineLocalMask(mask), "empty contour is ineligible");
    editor.maskControls()->setContour(mask, 0, {62.0 / 128, 0.0, 1.0, 0.0, 1.0, 1.0, 62.0 / 128, 1.0});
    editor.maskControls()->setValue(mask, QStringLiteral("exposure"), 0.5);
    check(settled() && editor.canRefineLocalMask(mask), "closed contour is eligible");
    const auto originalMasks = editor.maskControls()->items();
    const auto originalPreview = provider.image();
    const auto originalHistory = editor.historySteps().size();
    editor.refineLocalMask(mask);
    check(settled() && editor.maskRefinementPreview() == mask, "native correction appears as a preview");
    check(provider.image() != originalPreview && editor.maskControls()->items() == originalMasks &&
          editor.historySteps().size() == originalHistory, "preview is visible and stays outside the recipe");
    const auto proposed = provider.image();
    editor.addMaskRefinementClick(0.9, 0.5, true);
    check(settled() && editor.maskRefinementClicks().isEmpty() && provider.image() == proposed,
          "clicks guide the detection model only, not the edge refinement");
    editor.saveCurrentAdjustments();
    auto saved = Sidecar::read(path);
    check(saved && saved->settings.localMasks.size() == 1 && saved->settings.localMasks[0].shapes.size() == 1,
          "pending preview is not saved");
    editor.cancelLocalMaskRefinement();
    check(settled() && editor.maskRefinementPreview() < 0 && provider.image() == originalPreview,
          "cancelling restores the original preview");

    editor.refineLocalMask(mask);
    editor.cancelLocalMaskRefinement();
    check(settled() && editor.maskRefinementPreview() < 0 && editor.maskControls()->items() == originalMasks,
          "cancelling a running task cannot publish a result");
    editor.refineLocalMask(mask);
    check(settled() && editor.applyLocalMaskRefinement() && settled(), "the proposal is applied");
    check(editor.historySteps().size() == originalHistory + 1, "apply creates one history step");
    const auto refinedPreview = provider.image();
    check(refinedPreview != originalPreview, "the committed correction affects the local edit");
    editor.saveCurrentAdjustments();
    saved = Sidecar::read(path);
    if (!saved || saved->settings.localMasks.empty() || saved->settings.localMasks[0].shapes.size() != 2) {
        check(false, "committed correction persisted");
        return;
    }
    const auto &stored = saved->settings.localMasks[0];
    check(stored.shapes[0].kind == Kind::Polygon && stored.shapes[1].kind == Kind::RasterCorrection &&
          MaskRaster::valid(stored.shapes[1].raster), "polygon and raster survive serialization");
    const ipr::Size size(photo.width(), photo.height());
    const auto native = canvasCoverage(stored, {}, size);
    check(!native.empty() && native.row<float>(40)[62] == 0.0f && native.row<float>(40)[64] == 1.0f,
          "the guide edge moves from x=62 to within one pixel of the image edge at x=64");
    Geometry::Settings rotated;
    rotated.quarterTurns = 1;
    const auto rotatedMask = canvasCoverage(stored, rotated, size);
    const auto expected = Geometry::warpCoverage(native.share(), rotated, Geometry::Quality::Preview);
    check(!rotatedMask.empty() && ipr::largestDifference(rotatedMask, expected) == 0,
          "the correction follows rotation");
    editor.undo();
    check(settled() && provider.image() == originalPreview, "undo restores the original selection");
    editor.redo();
    check(settled() && provider.image() == refinedPreview, "redo restores the correction");
    editor.saveCurrentAdjustments();
    check(load(other) && editor.maskControls()->items().isEmpty(), "the correction belongs to the first photo");
    check(load(path) && provider.image() == refinedPreview, "reopen restores the refined mask without calculation");
}

} // namespace

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    QTemporaryDir directory;
    check(directory.isValid(), "a temporary folder");
    const QDir folder(directory.path());
    const QString dcp = folder.filePath(QStringLiteral("R6.dcp"));
    QFile file(dcp);
    check(file.open(QIODevice::WriteOnly) && file.write(SyntheticDcp::make(true)) > 0, "a synthetic profile");
    file.close();

    const ipr::Size size(240, 160);
    const ColorPipeline::WorkingImage raster = rasterSource(size);
    rendering(raster, "raster");
    withRange(raster);
    withGeometry(raster);
    resolutions(raster);
    const ColorPipeline::WorkingImage camera = cameraSource(size, dcp);
    check(!camera.isNull() && camera.dcpContext != nullptr, "a source with a camera signal");
    if (!camera.isNull()) {
        anchoredRotation(cameraSource({1024,682}, dcp));
        rendering(camera, "camera");
        withRange(camera);
        withGeometry(camera);
    }
    codec();
    commands(folder);
    reordering(folder);
    objectAssets(folder);
    refinement(folder);
    if (passed)
        std::cout << "editor masks: ok\n";
    return passed ? 0 : 1;
}
