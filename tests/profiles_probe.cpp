// Every profile of a folder, as Adobe installs them: no crash on any, best seen with IPR_SANITIZERS.
//   profilesProbe FOLDER [ROUNDS]
// A lens profile is applied at the two ends and in the middle of its own focal lengths, and those whose
// geometry is left out, as folding the photo, are named. A camera profile is applied at two temperatures.
#include "CameraProfileEngine.h"
#include "Pixels.h"

#include <QCoreApplication>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>

#include <algorithm>
#include <cmath>
#include <iostream>

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    const QRegularExpression focal(QStringLiteral("FocalLength=\"([0-9.]+)")), factor(QStringLiteral("SensorFormatFactor=\"([0-9.]+)"));
    const int rounds = std::max(1, app.arguments().value(2, QStringLiteral("1")).toInt());
    for (int round = 0; round < rounds; ++round) {
        int cameras = 0, unread = 0;
        for (QDirIterator found(app.arguments().value(1), {QStringLiteral("*.dcp")}, QDir::Files, QDirIterator::Subdirectories); found.hasNext();) {
            const QString path = found.next();
            std::cerr << '\r' << ++cameras << ' ' << QFileInfo(path).fileName().toStdString() << std::flush;
            CameraProfileEngine::dcpCameraData(path);
            CameraProfileEngine::dcpMatchesCamera(path, QStringLiteral("Canon"), QStringLiteral("EOS 60D"));
            bool applied = true;
            for (const double kelvin : {2500.0, 7000.0}) {
                ipr::Image image = ipr::Image::create({24, 16}, ipr::Depth::F32, 3);
                for (int y = 0; y < 16; ++y)
                    for (int x = 0; x < 24; ++x)
                        image.mutableRow<ipr::Vec3f>(y)[x] = ipr::Vec3f(float(x) / 12.f, float(y) / 16.f, 0.3f - 0.02f * float(x));
                applied = CameraProfileEngine::applyDcp(path, image, kelvin) && applied;
                CameraProfileEngine::autoBlackSceneLuminance(path, image, kelvin);
            }
            unread += !applied;
        }
        std::cout << cameras << " camera profiles, " << unread << " not applied" << std::endl;
        int files = 0, tries = 0, refused = 0;
        for (QDirIterator found(app.arguments().value(1), {QStringLiteral("*.lcp")}, QDir::Files, QDirIterator::Subdirectories); found.hasNext();) {
            const QString path = found.next();
            QFile file(path);
            if (!file.open(QIODevice::ReadOnly)) continue;
            const QString text = QString::fromUtf8(file.readAll());
            double low = 1e9, high = 0;
            for (auto match = focal.globalMatch(text); match.hasNext();)
                if (const double value = match.next().captured(1).toDouble(); value > 0) {
                    low = std::min(low, value);
                    high = std::max(high, value);
                }
            const double crop = factor.match(text).captured(1).toDouble();
            ++files;
            if (high <= 0 || !text.contains(QLatin1String("RadialDistortParam1"))) continue;
            std::cerr << '\r' << files << ' ' << QFileInfo(path).fileName().toStdString() << std::flush;
            for (const double value : {low, std::sqrt(low * high), high}) {
                CameraProfileEngine::CaptureSettings capture;
                capture.focalLengthMm = value;
                capture.aperture = 5.6;
                capture.sensorWidthMm = 36.0 / (crop > 0 ? crop : 1.0);
                ipr::Image image = ipr::Image::create({72, 48}, ipr::Depth::F32, 3);
                ipr::fill(image, {0.2, 0.2, 0.2});
                CameraProfileEngine::LcpApplied applied;
                CameraProfileEngine::applyLcp(path, image, capture, nullptr, {true, true}, &applied);
                ++tries;
                if (applied.geometry) continue;
                ++refused;
                if (round == 0) std::cout << "left out at " << value << " mm: " << QFileInfo(path).fileName().toStdString() << std::endl;
            }
        }
        std::cout << files << " lens profiles, " << tries << " tries, " << refused << " geometries left out" << std::endl;
    }
    return 0;
}
