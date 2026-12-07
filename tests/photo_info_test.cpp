// What the interface tells of a photo: the line under the image and the information panel, from
// what was read of the file, with the unknown values said as such.
#include "PhotoInfo.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QLocale>
#include <QTemporaryDir>

#include <iostream>
#include <limits>

namespace {

bool check(bool condition, const char *message)
{
    if (!condition)
        std::cerr << "FAILED: " << message << '\n';
    return condition;
}

} // namespace

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    QLocale::setDefault(QLocale::c());

    // Exposure and focal length, in the locale; nothing for an unknown or absurd value.
    if (!check(PhotoInfo::exposureTime(1.0 / 250.0) == QStringLiteral("1/250 s") &&
                   PhotoInfo::exposureTime(2.0) == QStringLiteral("2 s") &&
                   PhotoInfo::exposureTime(2.5) == QStringLiteral("2.5 s") &&
                   PhotoInfo::exposureTime(30.0) == QStringLiteral("30 s"),
               "exposure times")) return 1;
    if (!check(PhotoInfo::exposureTime(0.0).isEmpty() && PhotoInfo::exposureTime(-1.0).isEmpty() &&
                   PhotoInfo::exposureTime(std::numeric_limits<double>::quiet_NaN()).isEmpty() &&
                   PhotoInfo::exposureTime(std::numeric_limits<double>::infinity()).isEmpty(),
               "no exposure time when unknown")) return 1;
    if (!check(PhotoInfo::focalLength(70.0) == QStringLiteral("70 mm") &&
                   PhotoInfo::focalLength(70.02) == QStringLiteral("70 mm") &&
                   PhotoInfo::focalLength(70.5) == QStringLiteral("70.5 mm") &&
                   PhotoInfo::focalLength(0.0).isEmpty() &&
                   PhotoInfo::focalLength(std::numeric_limits<double>::quiet_NaN()).isEmpty(),
               "focal lengths")) return 1;

    QTemporaryDir directory;
    if (!check(directory.isValid(), "temporary directory")) return 1;
    const QString file = QDir(directory.path()).filePath(QStringLiteral("IMG_0001.CR2"));
    {
        QFile raw(file);
        if (!check(raw.open(QIODevice::WriteOnly) && raw.write("raw bytes") == 9, "photo written")) return 1;
    }

    // Nothing open: nothing to tell.
    PhotoInfo::Facts facts;
    if (!check(PhotoInfo::summary(facts).isEmpty() && PhotoInfo::details(facts).isEmpty(), "nothing without a photo")) return 1;

    // A photo being opened: the panel tells the file, the line waits for the image.
    facts.file = file;
    facts.displayedFile = QDir(directory.path()).filePath(QStringLiteral("IMG_0000.CR2"));
    QVariantMap details = PhotoInfo::details(facts);
    if (!check(PhotoInfo::summary(facts).isEmpty() && details.value("name").toString() == QStringLiteral("IMG_0001.CR2") &&
                   details.value("dimensions").toString().isEmpty() &&
                   details.value("brand").toString() == QStringLiteral("Non renseignée") &&
                   details.value("lens").toString() == QStringLiteral("Non renseigné") &&
                   details.value("location").toString() == QStringLiteral("Non renseigné") &&
                   details.value("rating").toString() == QStringLiteral("Non renseignée") &&
                   details.value("colorLabel").toString() == QStringLiteral("Aucun") &&
                   details.value("iso").toString().isEmpty() && !details.value("date").toString().isEmpty(),
               "unknown values are said as such")) return 1;

    // The developed photo: the line names the photo shown, its camera, lens and profiles.
    facts.fullSize = QSize(5184, 3456);
    facts.metadata.cameraMake = QStringLiteral("Canon");
    facts.metadata.cameraModel = QStringLiteral("Canon EOS 60D");
    facts.metadata.lensModel = QStringLiteral("70-200mm");
    facts.metadata.dcpProfile = QStringLiteral("Canon EOS 60D Camera Neutral");
    facts.metadata.lcpProfile = QStringLiteral("Sigma 70-200");
    facts.metadata.iso = 800;
    facts.metadata.focalLengthMm = 70.0;
    facts.metadata.exposureSeconds = 1.0 / 250.0;
    facts.metadata.format = QStringLiteral("cr2");
    facts.metadata.opticalBlackLevelEstimated = true;
    facts.cameraProfileName = QStringLiteral("Neutre");
    facts.rating = 4;
    facts.colorLabel = QStringLiteral("red");
    facts.flagged = true;
    const QString line = PhotoInfo::summary(facts);
    if (!check(line.startsWith(QStringLiteral("5184 × 3456 px — IMG_0000.CR2 — Canon EOS 60D / 70-200mm — DCP: Neutre — LCP: Sigma 70-200")) &&
                   line.endsWith(QStringLiteral("niveau noir estimé")) && !line.contains(QStringLiteral("Couleur")),
               "the line names the photo shown, its camera and its profiles")) return 1;
    details = PhotoInfo::details(facts);
    if (!check(details.value("brand").toString() == QStringLiteral("Canon Canon EOS 60D") &&
                   details.value("iso").toString() == QStringLiteral("ISO 800") &&
                   details.value("focalLength").toString() == QStringLiteral("70 mm") &&
                   details.value("exposureTime").toString() == QStringLiteral("1/250 s") &&
                   details.value("format").toString() == QStringLiteral("CR2") &&
                   details.value("dimensions").toString() == QStringLiteral("5184 × 3456 px") &&
                   details.value("rating").toString() == QStringLiteral("4 / 5") &&
                   details.value("colorLabel").toString() == QStringLiteral("Rouge") && details.value("flagged").toBool() &&
                   details.value("storage").toString() == QFileInfo(file).absolutePath(),
               "the panel tells what was read and what the user gave")) return 1;
    std::cout << "photo info tests passed\n";
    return 0;
}
