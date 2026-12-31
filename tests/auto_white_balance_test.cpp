#include "AutoWhiteBalance.h"
#include "CameraProfileEngine.h"
#include "patience.h"
#include "synthetic_dcp.h"

#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QTemporaryDir>

#include <cmath>
#include <iostream>

// The Auto button inverts the renderer's own white balance: a grey lit by another light than
// the as-shot one must give back that light's temperature and tint, colours must not move the
// estimate, and a scene without greys keeps the as-shot balance.
namespace {

bool check(bool condition, const char *message)
{
    if (!condition)
        std::cerr << "FAILED: " << message << '\n';
    return condition;
}

// A grey of the given reflectance, lit so that the settings (temperature, tint) render it neutral.
ipr::Vec3f greyUnder(const ipr::Vec3d &gains, float level)
{
    return {float(level / gains[0]), float(level / gains[1]), float(level / gains[2])};
}

void paint(ipr::Image &image, int firstRow, int lastRow, const ipr::Vec3f &value)
{
    for (int y = firstRow; y < lastRow; ++y) {
        auto *row = image.mutableRow<ipr::Vec3f>(y);
        for (int x = 0; x < image.width(); ++x)
            row[x] = value;
    }
}

} // namespace

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    QTemporaryDir directory;
    const QString path = QDir(directory.path()).filePath(QStringLiteral("WB.dcp"));
    QFile file(path);
    const QByteArray bytes = SyntheticDcp::make(true, false, false, false, 0, 0, 0, 0, 1, .8f, true);
    if (!check(directory.isValid() && file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size(),
               "synthetic profile written")) return 1;
    file.close();
    CameraProfileEngine::DcpWorkingContext context;
    context.profilePath = path;
    context.sourceKelvin = 5200.25;
    context.cameraNeutral = ipr::Vec3d(.95, 1, 1.08);

    // Without a usable signal, nothing is estimated and the reason is told.
    QString error;
    if (!check(!AutoWhiteBalance::estimate(context, &error) && !error.isEmpty(),
               "no camera signal, no estimate")) return 1;

    for (const auto &[temperature, tint] : {std::pair{3200, 0}, std::pair{5200, 0}, std::pair{7500, 12},
                                            std::pair{4300, -20}, std::pair{2600, 30}}) {
        ipr::Vec3d gains;
        if (!check(CameraProfileEngine::whiteBalanceGains(context, temperature, tint, gains, &error),
                   "the profile gives gains")) return 1;
        // Half the frame grey at three levels, the rest strong colours and clipped highlights.
        context.cameraRgb = ipr::Image::create({256, 240}, ipr::Depth::F32, 3);
        paint(context.cameraRgb, 0, 40, greyUnder(gains, .05f));
        paint(context.cameraRgb, 40, 80, greyUnder(gains, .18f));
        paint(context.cameraRgb, 80, 120, greyUnder(gains, .4f));
        paint(context.cameraRgb, 120, 160, {.35f, .05f, .03f});
        paint(context.cameraRgb, 160, 200, {.02f, .06f, .3f});
        paint(context.cameraRgb, 200, 240, {1.f, 1.f, .9f});   // clipped: brightest of the frame
        QElapsedTimer timer;
        timer.start();
        const auto found = AutoWhiteBalance::estimate(context, &error);
        const qint64 elapsed = timer.elapsed();
        if (!check(found.has_value(), "a scene with greys gives an estimate")) return 1;
        const double miredError = std::abs(1.0e6 / found->temperature - 1.0e6 / temperature);
        std::cout << temperature << " K " << tint << " -> " << found->temperature << " K " << found->tint
                  << " (" << elapsed << " ms)\n";
        if (!check(miredError <= 1.0 && std::abs(found->tint - tint) <= 1,
                   "the estimate is the light of the greys, within a mired and a tint unit")) return 1;
        if (!check(elapsed < 2000 * Patience, "the estimate answers at once")) return 1;
    }

    // Only saturated colours: no grey to measure, the as-shot balance stays.
    context.cameraRgb = ipr::Image::create({128, 128}, ipr::Depth::F32, 3);
    paint(context.cameraRgb, 0, 64, {.4f, .02f, .01f});
    paint(context.cameraRgb, 64, 128, {.01f, .03f, .45f});
    error.clear();
    if (!check(!AutoWhiteBalance::estimate(context, &error) && !error.isEmpty(),
               "a scene without greys keeps the as-shot balance")) return 1;

    // Too small or empty signals, and invalid neutrals, are refused rather than guessed.
    context.cameraRgb = ipr::Image::create({8, 8}, ipr::Depth::F32, 3);
    paint(context.cameraRgb, 0, 8, {.2f, .2f, .2f});
    if (!check(!AutoWhiteBalance::sceneNeutral(context.cameraRgb), "too few pixels to tell")) return 1;
    if (!check(!AutoWhiteBalance::settingsFor(context, ipr::Vec3d(0, 1, 1), &error) &&
                   !AutoWhiteBalance::settingsFor(context, ipr::Vec3d(NAN, 1, 1), &error),
               "an invalid neutral gives no setting")) return 1;
    CameraProfileEngine::DcpWorkingContext missing = CameraProfileEngine::sharedCopy(context);
    missing.profilePath = QDir(directory.path()).filePath(QStringLiteral("absent.dcp"));
    error.clear();
    if (!check(!AutoWhiteBalance::settingsFor(missing, ipr::Vec3d(1, 1, 1), &error) && !error.isEmpty(),
               "a missing profile gives no setting and says why")) return 1;
    std::cout << "Auto white balance: inverse, colours, clipping, refusals passed.\n";
    return 0;
}
