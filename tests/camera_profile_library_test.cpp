#include "CameraProfileEngine.h"
#include "CameraProfileLibrary.h"
#include "Pixels.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QStandardPaths>
#include <QTemporaryDir>

#include <algorithm>
#include <cmath>
#include <iostream>

// The profiles as the user knows them: short names and origins, imported files, variants of IPR's
// styles and what the engine renders with them.
namespace {

using namespace CameraProfileLibrary;

const QString Make = QStringLiteral("Canon"), Model = QStringLiteral("EOS 60D");

bool check(bool condition, const char *message)
{
    if (!condition)
        std::cerr << "FAILED: " << message << '\n';
    return condition;
}

bool write(const QString &path, const QByteArray &bytes)
{
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size();
}

QByteArray contents(const QString &path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

QString nameOf(const QString &path) { return described({path}).front().name; }

// A patch of camera signal through a profile.
ipr::Vec3f rendered(const QString &profile, const ipr::Vec3f &camera)
{
    ipr::Image image = ipr::Image::create({4, 4}, ipr::Depth::F32, 3);
    for (int y = 0; y < 4; ++y)
        std::fill_n(image.mutableRow<ipr::Vec3f>(y), 4, camera);
    QString error;
    if (!check(CameraProfileEngine::applyDcp(profile, image, 6500, &error), "a variant is applied"))
        std::cerr << error.toStdString() << '\n';
    return image.row<ipr::Vec3f>(1)[1];
}

double light(const ipr::Vec3f &c) { return 0.2627 * c[0] + 0.6780 * c[1] + 0.0593 * c[2]; }
double spread(const ipr::Vec3f &c) { return std::max({c[0], c[1], c[2]}) - std::min({c[0], c[1], c[2]}); }

bool theCurveIsSound()
{
    bool good = true;
    for (const int contrast : {-100, -35, 0, 20, 100}) {
        double before = -1;
        for (int i = 0; i <= 1000; ++i) {
            const double value = contrasted(i / 1000.0, contrast);
            good = good && value > before && value >= 0 && value <= 1;
            before = value;
        }
        good = good && contrasted(0, contrast) == 0 && contrasted(1, contrast) == 1 && std::abs(contrasted(0.18, contrast) - 0.18) < 1e-9 &&
               std::abs(contrasted(contrasted(0.4, contrast), -contrast) - 0.4) < 1e-9;
    }
    return check(good, "the curve rises, keeps black, grey and white, and undoes itself") &&
           check(contrasted(0.05, 50) < 0.05 && contrasted(0.5, 50) > 0.5 && contrasted(0.05, -50) > 0.05, "its direction");
}

bool namesAndOrigins(const QString &styles)
{
    const QString neutral = styles + QStringLiteral("/Canon EOS 60D IPR Neutral.dcp");
    const auto one = described({neutral});
    bool good = check(one.size() == 1 && one[0].name == QLatin1String("IPR Neutral") && one[0].origin == Origin::Ipr && one[0].style, "a style of IPR");
    QTemporaryDir other;
    const QString copy = other.filePath(QStringLiteral("Canon EOS 60D second.dcp")), damaged = other.filePath(QStringLiteral("damaged.dcp"));
    write(copy, contents(neutral));
    write(damaged, "IIRC");
    const auto three = described({neutral, copy, damaged});
    good = check(three[0].name != three[1].name && three[1].name.contains("second") && three[2].name == QLatin1String("damaged") && !three[2].style,
                 "two profiles of one name are told apart, a damaged one has its file's") && good;
    // The camera a profile names goes before the beginning of its file name.
    QByteArray other60 = contents(neutral);
    other60.replace("Canon EOS 60D", "Canon EOS 60d");
    const QString lower = other.filePath(QStringLiteral("Canon EOS 60D a.dcp"));
    write(lower, other60);
    QByteArray cousin = contents(neutral);
    cousin.replace("Canon EOS 60D", "Canon EOS 6D2");
    const QString second = other.filePath(QStringLiteral("Canon EOS 60D b.dcp"));
    write(second, cousin);
    return check(CameraProfileEngine::dcpMatchesCamera(lower, Make, Model) && !CameraProfileEngine::dcpMatchesCamera(second, Make, Model),
                 "the profile of another camera is not this one's, whatever its file is called") && good;
}

bool variants(const QString &styles)
{
    const QString neutral = styles + QStringLiteral("/Canon EOS 60D IPR Neutral.dcp"), vivid = styles + QStringLiteral("/Canon EOS 60D IPR Vivid.dcp");
    QString error;
    const auto refused = [&](const QString &style, const QString &name) {
        error.clear();
        return create(style, {name, 10, 10}, Make, Model, &error).isEmpty() && !error.isEmpty();
    };
    bool good = check(refused(neutral, QString()) && refused(neutral, QStringLiteral("   ")) && refused(neutral, QStringLiteral("a/b")) &&
                      refused(neutral, QString(41, QLatin1Char('a'))) && refused(neutral, QStringLiteral("日本")) &&
                      refused(styles + QStringLiteral("/absent.dcp"), QStringLiteral("Doux")), "names and styles that cannot be used");
    error.clear();
    const QString same = create(neutral, {QStringLiteral("Doux été"), 0, 0}, Make, Model, &error);
    const QString strong = create(neutral, {QStringLiteral("Fort"), 60, 80}, Make, Model, &error);
    const QString grey = create(vivid, {QStringLiteral("Noir et blanc"), 0, -100}, Make, Model, &error);
    if (!check(!same.isEmpty() && !strong.isEmpty() && !grey.isEmpty() && error.isEmpty(), "variants are written")) {
        std::cerr << error.toStdString() << '\n';
        return false;
    }
    good = check(nameOf(same) == QStringLiteral("Doux été") && described({same})[0].origin == Origin::Own && described({same})[0].style &&
                 refused(neutral, QStringLiteral("fort")), "its name, its place, and no second one of that name") && good;
    const QStringList mine = own(Make, Model);
    good = check(mine.size() == 3 && mine.contains(same) && own(Make, QStringLiteral("EOS R6 Mark III")).isEmpty(), "the user's own for this camera only") && good;

    const ipr::Vec3f dark{0.01f, 0.02f, 0.015f}, bright{0.3f, 0.5f, 0.35f}, colour{0.12f, 0.10f, 0.03f};
    good = check(spread(rendered(same, colour)) == spread(rendered(neutral, colour)) && light(rendered(same, dark)) == light(rendered(neutral, dark)),
                 "nothing changed renders as the style") && good;
    good = check(light(rendered(strong, dark)) < light(rendered(neutral, dark)) && light(rendered(strong, bright)) > light(rendered(neutral, bright)),
                 "more contrast") && good;
    const ipr::Vec3f vividColour = rendered(vivid, colour), greyColour = rendered(grey, colour);
    good = check(spread(vividColour) > 0.02 && spread(greyColour) < 0.02 * spread(vividColour), "no saturation is grey") && good;
    const QString more = create(neutral, {QStringLiteral("Coloré"), 0, 60}, Make, Model, &error);
    good = check(spread(rendered(more, colour)) > 1.05 * spread(rendered(neutral, colour)), "more saturation") && good;
    // A variant of a variant.
    good = check(!create(strong, {QStringLiteral("Plus fort"), 20, 0}, Make, Model, &error).isEmpty(), "a variant of a variant") && good;

    good = check(!remove(neutral) && QFile::exists(neutral) && !remove(styles + QStringLiteral("/../dcp/Canon EOS 60D IPR Neutral.dcp")),
                 "a profile that is not the user's is never removed") && good;
    if (remove(strong))   // a system without a bin keeps the file
        good = check(!QFile::exists(strong) && !own(Make, Model).contains(strong), "a removed one leaves the list") && good;
    return good;
}

bool imports(const QString &styles)
{
    QTemporaryDir outside;
    const QString plain = outside.filePath(QStringLiteral("from a friend.dcp")), text = outside.filePath(QStringLiteral("text.dcp"));
    QByteArray bytes = contents(styles + QStringLiteral("/Canon EOS 60D IPR Neutral.dcp"));
    bytes.replace("IPR Neutral", "Ami Neutre ").replace("IPR contributors", "Un photographe  ");
    write(plain, bytes);
    write(text, "a profile");
    QString error;
    const QString added = add(plain, Make, Model, &error);
    bool good = check(!added.isEmpty() && error.isEmpty() && nameOf(added) == QLatin1String("Ami Neutre") && described({added})[0].origin == Origin::Own &&
                      !described({added})[0].style && contents(added) == bytes && QFile::exists(plain), "a file of any name is copied as it is");
    good = check(add(plain, Make, Model, &error) == added, "twice the same is one") && good;
    const auto refused = [&](const QString &file, const QString &model) {
        error.clear();
        return add(file, Make, model, &error).isEmpty() && !error.isEmpty();
    };
    return check(refused(plain, QStringLiteral("EOS R6 Mark III")) && refused(text, Model) && refused(outside.filePath("absent.dcp"), Model),
                 "another camera's, another kind of file, no file") && good;
}

} // namespace

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    QCoreApplication::setOrganizationName(QStringLiteral("IPR-tests"));
    QCoreApplication::setApplicationName(QStringLiteral("camera-profile-library-%1").arg(QCoreApplication::applicationPid()));
    QStandardPaths::setTestModeEnabled(true);
    QTemporaryDir adobe;
    qputenv("IPR_ADOBE_CAMERARAW_DIR", adobe.path().toUtf8());
    if (!check(argc > 1 && !folder().isEmpty(), "folder of the styles")) return 1;
    const QString styles = QString::fromLocal8Bit(argv[1]);
    bool good = theCurveIsSound();
    good = namesAndOrigins(styles) && good;
    good = variants(styles) && good;
    good = imports(styles) && good;
    QDir(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)).removeRecursively();
    if (!good) return 1;
    std::cout << "camera profile library: OK\n";
    return 0;
}
