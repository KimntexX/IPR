#include "CameraProfileEngine.h"
#include "LensSource.h"
#include "LensSourceService.h"
#include "LensfunCalibration.h"
#include "LensfunDatabase.h"
#include "LensfunProfiles.h"
#include "Pixels.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTimer>
#include <QUrl>

#include <cmath>
#include <functional>
#include <iostream>

// Where the lens profiles come from: the pinned list, the installation of Lensfun from a folder in
// place of the network, the choice between the sources and the profile a photo keeps.
namespace {

bool check(bool condition, const char *message)
{
    if (!condition)
        std::cerr << "FAILED: " << message << '\n';
    return condition;
}

bool waitFor(const std::function<bool()> &done, int milliseconds = 20'000)
{
    QEventLoop loop;
    QTimer poll;
    QObject::connect(&poll, &QTimer::timeout, &loop, [&] { if (done()) loop.quit(); });
    QTimer::singleShot(milliseconds, &loop, &QEventLoop::quit);
    poll.start(5);
    if (!done()) loop.exec();
    return done();
}

bool write(const QString &path, const QByteArray &bytes)
{
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size();
}

QString sha256(const QByteArray &bytes) { return QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex()); }

// A release served from a folder: what the network would send.
LensfunDatabase::Release releaseIn(const QDir &folder, const QString &commit, const std::vector<std::pair<QString, QByteArray>> &files)
{
    LensfunDatabase::Release release;
    release.commit = commit;
    release.date = QStringLiteral("2026-12-03");
    release.url = QUrl::fromLocalFile(folder.path()).toString() + QStringLiteral("/%1");
    release.licence = QStringLiteral("CC BY-SA 3.0");
    release.credit = QStringLiteral("Lensfun contributors");
    for (const auto &[name, bytes] : files) {
        write(folder.filePath(name), bytes);
        release.files.push_back({name, bytes.size(), sha256(bytes)});
        release.bytes += bytes.size();
    }
    return release;
}

bool theShippedListIsSound()
{
    const LensfunDatabase::Release &shipped = LensfunDatabase::release();
    bool good = check(shipped.valid() && shipped.files.size() > 40 && shipped.bytes > 4'000'000 && shipped.url.startsWith("https://") &&
                      shipped.url.contains(shipped.commit), "the list IPR ships");
    QFile file(QStringLiteral(":/config/lensfun-database.json"));
    if (!check(file.open(QIODevice::ReadOnly), "list resource")) return false;
    const QByteArray json = file.readAll();
    const auto refused = [&](const char *from, const char *to) {
        QByteArray changed = json;
        changed.replace(changed.indexOf(from), qsizetype(qstrlen(from)), to);
        return changed != json && !LensfunDatabase::parse(changed).valid();
    };
    good = check(refused("https://", "http://"), "a list without a secure address") && good;
    good = check(refused("\"6x6.xml\"", "\"../6x6.xml\""), "a name that leaves the folder") && good;
    good = check(refused("\"6x6.xml\"", "\"6x6.exe\""), "a file that is not XML") && good;
    good = check(refused("\"schema\": 1", "\"schema\": 2"), "a list of a later form") && good;
    return check(!LensfunDatabase::parse("{").valid() && !LensfunDatabase::parse({}).valid(), "a damaged list") && good;
}

// The brands chosen in the Windows installer (#89), beside the program in lensfun/<commit>.
bool theInstallersFilesServe()
{
    QTemporaryDir program;
    if (!check(program.isValid(), "program folder")) return false;
    const QString commit = LensfunDatabase::release().commit;
    bool good = check(LensfunDatabase::shipped(program.path()).isEmpty() && LensfunDatabase::shipped({}).isEmpty(),
                      "no files beside the program");
    const QDir folder(program.filePath(QStringLiteral("lensfun/") + commit));
    QDir().mkpath(folder.path());
    good = check(LensfunDatabase::shipped(program.path()).isEmpty(), "an empty folder is none") && good;
    QDir().mkpath(program.filePath(QStringLiteral("lensfun/") + QString(40, QLatin1Char('d'))));
    write(program.filePath(QStringLiteral("lensfun/") + QString(40, QLatin1Char('d')) + QStringLiteral("/slr-canon.xml")), "<lensdatabase/>");
    good = check(LensfunDatabase::shipped(program.path()).isEmpty(), "another release's files are not this IPR's") && good;
    write(folder.filePath(QStringLiteral("slr-canon.xml")), "<lensdatabase/>");
    return check(LensfunDatabase::shipped(program.path()) == folder.absolutePath(), "the chosen brands serve") && good;
}

bool lensfunIsInstalled(const QByteArray &xml)
{
    QTemporaryDir served, place;
    LensfunDatabase::setRootForTests(place.filePath(QStringLiteral("lensfun")));
    const QString first(40, QLatin1Char('a')), second(40, QLatin1Char('b'));
    const QByteArray other = "<lensdatabase version=\"2\"></lensdatabase>";
    const LensfunDatabase::Release release = releaseIn(QDir(served.path()), first, {{"a.xml", xml}, {"b.xml", other}});

    bool good = true;
    {   // A file that is not the pinned one, of the same size then larger: nothing is installed.
        for (const QByteArray &wrong : {QByteArray(other).replace('2', '3'), other + QByteArray(100'000, ' ')}) {
            write(served.filePath(QStringLiteral("b.xml")), wrong);
            LensSourceService service({release, {}, {}});
            service.installLensfun();
            good = check(service.task() == QLatin1String("lensfun"), "the download is on") && good;
            good = check(waitFor([&] { return service.task().isEmpty(); }) && !service.lensfunInstalled() && !service.message().isEmpty() &&
                         LensfunDatabase::installed().isEmpty(), "a file that differs stops the installation") && good;
        }
        write(served.filePath(QStringLiteral("b.xml")), other);
    }
    {   // Absent, as without a network.
        LensfunDatabase::Release missing = release;
        missing.url += QStringLiteral(".absent");
        LensSourceService service({missing, {}, {}});
        service.installLensfun();
        good = check(waitFor([&] { return service.task().isEmpty(); }) && !service.lensfunInstalled() && !service.message().isEmpty(),
                     "a download that fails is told") && good;
    }
    {   // Cancelled, then started again at once; and left running when the window closes.
        auto service = std::make_unique<LensSourceService>(LensSourceService::Setup{release, {}, {}});
        service->installLensfun();
        service->cancel();
        good = check(service->task().isEmpty() && !service->lensfunInstalled(), "cancelled") && good;
        service->installLensfun();
        service.reset();
        good = check(LensfunDatabase::installed().isEmpty(), "closing IPR during a download installs nothing") && good;
    }
    LensSourceService service({release, {}, {}});
    const QString before = LensSource::cacheToken();
    service.installLensfun();
    good = check(waitFor([&] { return service.task().isEmpty(); }) && service.lensfunInstalled() && !service.lensfunOutdated() &&
                 service.progress() == 1.0, "installed") && good;
    good = check(LensSource::cacheToken() != before, "the decoded images kept for later are no longer those of the new source") && good;
    const QDir databases(LensfunDatabase::root());
    good = check(LensfunDatabase::installedCommit() == first && QFile::exists(databases.filePath(first + "/LENSFUN.txt")) &&
                 databases.entryList(QDir::Dirs | QDir::NoDotAndDotDot) == QStringList{first}, "one complete folder, with its credit") && good;
    good = check(!LensfunDatabase::install(release, {xml}) && !LensfunDatabase::install(release, {other, xml}) &&
                 LensfunDatabase::installedCommit() == first, "wrong contents leave the installed database") && good;

    // A later IPR offers another release: the first serves until it is replaced.
    LensSourceService later({releaseIn(QDir(served.path()), second, {{"a.xml", xml}}), {}, {}});
    good = check(later.lensfunInstalled() && later.lensfunOutdated(), "an update is offered") && good;
    later.installLensfun();
    good = check(waitFor([&] { return later.task().isEmpty(); }) && !later.lensfunOutdated() && LensfunDatabase::installedCommit() == second &&
                 databases.entryList(QDir::Dirs | QDir::NoDotAndDotDot) == QStringList{second}, "the update replaces the first") && good;
    return good;
}

bool adobeIsInstalled()
{
    QTemporaryDir adobe;
    qputenv("IPR_ADOBE_CAMERARAW_DIR", adobe.path().toUtf8());
    const QString program = QCoreApplication::applicationFilePath();
    bool good = true;
    {
        LensSourceService service({{}, {program + QStringLiteral(".absent")}, {}});
        good = check(!service.adobeInstalled(), "no Adobe profile yet") && good;
        service.installAdobe();
        good = check(waitFor([&] { return service.task().isEmpty(); }) && !service.message().isEmpty(), "an installer that does not start is told") && good;
    }
    {
        LensSourceService service({{}, {program, QStringLiteral("--as-installer"), QString()}, {}});
        service.installAdobe();
        good = check(service.task() == QLatin1String("adobe"), "the installer runs") && good;
        good = check(waitFor([&] { return service.task().isEmpty(); }) && !service.adobeInstalled() && !service.message().isEmpty(),
                     "an installer that brings no profile is told") && good;
    }
    {
        LensSourceService service({{}, {program, QStringLiteral("--as-installer"), adobe.path()}, {}});
        service.installAdobe();
        good = check(waitFor([&] { return service.task().isEmpty(); }) && service.adobeInstalled(), "the profiles it brings are seen") && good;
    }
    return good;
}

// What the test plays when the service starts it as an installer.
int asInstaller(const QString &folder)
{
    if (folder.isEmpty()) return 3;
    return QDir(folder).mkpath(QStringLiteral("LensProfiles/1.0")) && write(folder + QStringLiteral("/LensProfiles/1.0/any.lcp"), "x") ? 0 : 4;
}

// The real download, on request: it checks the list IPR ships after scripts/pin_lensfun.py.
int download(const QString &folder)
{
    LensfunDatabase::setRootForTests(folder);
    LensSourceService service;
    service.installLensfun();
    const bool done = waitFor([&] { return service.task().isEmpty(); }, 300'000) && service.lensfunInstalled() && !service.lensfunOutdated();
    std::cout << service.message().toStdString() << std::endl << LensfunDatabase::installed().toStdString() << std::endl;
    return done ? 0 : 1;
}

bool theSourceIsChosen(const QByteArray &xml)
{
    using LensSource::Source;
    QTemporaryDir served, place;
    LensfunDatabase::setRootForTests(place.path());
    const QString adobe = QStringLiteral("C:/adobe/lens.lcp"), make = QStringLiteral("Canon"), camera = QStringLiteral("EOS R6 Mark III"),
                  lens = QStringLiteral("70-200mm F2.8 DG OS HSM | Sports 018"), maker = QStringLiteral("Sigma");
    const auto chosen = [&](Source source, const QString &found, const QString &lensModel) {
        LensSource::setPreferred(source);
        return LensSource::profileFor(found, make, camera, maker, lensModel);
    };
    bool good = check(chosen(Source::Automatic, {}, lens).isEmpty() && chosen(Source::Automatic, adobe, lens) == adobe &&
                      chosen(Source::Lensfun, adobe, lens).isEmpty(), "without the database, Adobe's profile or none");
    const LensfunDatabase::Release release = releaseIn(QDir(served.path()), QString(40, QLatin1Char('c')), {{"a.xml", xml}});
    if (!check(LensfunDatabase::install(release, {xml}), "database installed")) return false;
    const QString profile = chosen(Source::Lensfun, adobe, lens);
    good = check(LensfunProfiles::isProfile(profile) && QFile::exists(profile) && profile.contains("Lensfun") && profile.contains("70-200mm"),
                 "Lensfun's profile is written") && good;
    good = check(chosen(Source::Automatic, adobe, lens) == adobe && chosen(Source::Automatic, {}, lens) == profile &&
                 chosen(Source::Adobe, {}, lens).isEmpty() && chosen(Source::Adobe, adobe, lens) == adobe, "the order of the sources") && good;
    good = check(chosen(Source::Lensfun, adobe, QStringLiteral("8mm f/3.5 EX DG Circular")).isEmpty() &&
                 chosen(Source::Lensfun, adobe, QStringLiteral("Unknown 35mm")).isEmpty() && chosen(Source::Lensfun, adobe, {}).isEmpty(),
                 "a fisheye, an unknown lens or no lens has none") && good;
    for (const Source source : {Source::Automatic, Source::Adobe, Source::Lensfun})
        good = check(LensSource::fromName(LensSource::name(source)) == source, "the names of the preference") && good;
    good = check(LensSource::fromName(QStringLiteral("other")) == Source::Automatic, "an unknown name is automatic") && good;

    // Where the profile cannot be written, nothing is remembered: the next photo may have it.
    {
        QTemporaryDir blocked;
        LensfunDatabase::setRootForTests(blocked.path());
        QFile inTheWay(blocked.filePath(QStringLiteral("profiles")));   // a file where the folder must be
        good = check(LensfunDatabase::install(release, {xml}) && inTheWay.open(QIODevice::WriteOnly), "a blocked folder") && good;
        inTheWay.close();
        good = check(chosen(Source::Lensfun, {}, lens).isEmpty() && inTheWay.remove() && !chosen(Source::Lensfun, {}, lens).isEmpty(), "tried again once it can") && good;
        // Installed again over itself, nothing is left aside.
        good = check(LensfunDatabase::install(release, {xml}) && LensfunDatabase::installedCommit() == release.commit &&
                     QDir(blocked.path()).entryList(QDir::Dirs | QDir::NoDotAndDotDot) == QStringList({release.commit, QStringLiteral("profiles")}), "installed again") && good;
        LensfunDatabase::setRootForTests(place.path());
    }

    // The profile stands alone: the database may go.
    QDir(LensfunDatabase::installed()).removeRecursively();
    good = check(CameraProfileEngine::lcpMatchesLens(profile, make, camera, maker, lens) &&
                 !CameraProfileEngine::lcpMatchesLens(profile, make, QStringLiteral("EOS 60D"), maker, lens) &&
                 !CameraProfileEngine::lcpMatchesLens(profile, make, camera, {}, QStringLiteral("EF50mm f/1.8 STM")) &&
                 CameraProfileEngine::laterLcpVersion(profile).isEmpty(), "it is this camera's and this lens's") && good;

    // A ring on a grey frame, at the wide end: brightened towards the corners, its colours realigned,
    // the frame filled.
    const int width = 1200, height = 800;
    ipr::Image photo = ipr::Image::create({width, height}, ipr::Depth::F32, 3);
    for (int y = 0; y < height; ++y)
        for (int x = 0; x < width; ++x)
            photo.mutableRow<ipr::Vec3f>(y)[x] = ipr::Vec3f(0.25f, 0.25f, 0.25f);
    CameraProfileEngine::CaptureSettings capture;
    capture.focalLengthMm = 70;
    capture.aperture = 2.8;
    const auto applied = [&](bool corrections, bool fringes, CameraProfileEngine::LcpApplied *report) {
        ipr::Image image = photo.clone();
        QString error;
        check(CameraProfileEngine::applyLcp(profile, image, capture, &error, {corrections, fringes}, report), "applied");
        return image;
    };
    CameraProfileEngine::LcpApplied all, none, light;
    const ipr::Image corrected = applied(true, true, &all), untouched = applied(false, false, &none), only = applied(true, false, &light);
    good = check(all.geometry && all.vignetting && all.chromaticAberration && all.zoom > 0.9 && all.zoom < 1.2 && light.geometry &&
                 !light.chromaticAberration && !none.geometry && !none.vignetting && !none.chromaticAberration && none.zoom == 1.0,
                 "what was applied is told") && good;
    const auto at = [](const ipr::Image &image, int x, int y) { return image.row<ipr::Vec3f>(y)[x][1]; };
    good = check(std::abs(at(corrected, width / 2, height / 2) - 0.25f) < 0.001f && at(corrected, 2, 2) > 0.3f && at(corrected, 2, 2) < 1.f &&
                 at(untouched, 2, 2) == 0.25f && std::abs(at(only, 2, 2) - at(corrected, 2, 2)) < 1e-5f, "the corners are brightened") && good;

    // The crop mode of a full-frame camera: the photo is the middle of the same lens's image.
    {
        const auto edge = [&](double sensorWidth) {
            CameraProfileEngine::CaptureSettings part = capture;
            part.sensorWidthMm = sensorWidth;
            ipr::Image image = photo.clone();
            CameraProfileEngine::applyLcp(profile, image, part, nullptr, {true, false});
            return at(image, 2, 2);
        };
        const LensfunCalibration::Capture shot{70, 2.8, 0};
        LensfunCalibration::Database whole;
        LensfunCalibration::read(xml, 0, whole);
        const auto found = LensfunCalibration::match(whole, make, camera, maker, lens);
        LensfunCalibration::Camera cropped = *found.camera;
        cropped.crop = 1.6;
        const LensfunCalibration::Optics optics(LensfunCalibration::combined(found.lenses), cropped, shot, {width, height});
        const double corner = std::hypot(width, height) / 2, wanted = 0.25 / optics.transmission(corner);
        good = check(std::abs(edge(36.0) - edge(35.9)) < 1e-4 && edge(36.0) > edge(22.5) + 0.05 && std::abs(edge(22.5) - wanted) < 0.01, "the part of the sensor used") && good;
    }

    ipr::Image wrong = ipr::Image::create({10, 10}, ipr::Depth::F32, 1);
    QString error;
    good = check(!CameraProfileEngine::applyLcp(profile, wrong, capture, &error) && !error.isEmpty(), "an image of another kind is refused") && good;
    write(profile, "<lensdatabase");
    error.clear();
    ipr::Image image = photo.clone();
    good = check(!CameraProfileEngine::applyLcp(profile, image, capture, &error) && !error.isEmpty() &&
                 !CameraProfileEngine::lcpMatchesLens(profile, make, camera, maker, lens), "a damaged profile is refused") && good;
    return good;
}

} // namespace

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    QStandardPaths::setTestModeEnabled(true);   // the remembered searches of the user stay
    if (argc > 2 && qstrcmp(argv[1], "--as-installer") == 0)
        return asInstaller(QString::fromLocal8Bit(argv[2]));
    if (argc > 2 && qstrcmp(argv[1], "--download") == 0)
        return download(QString::fromLocal8Bit(argv[2]));
    QFile file(argc > 1 ? QString::fromLocal8Bit(argv[1]) : QString());
    if (!check(file.open(QIODevice::ReadOnly), "fixture path")) return 1;
    const QByteArray xml = QJsonDocument::fromJson(file.readAll()).object().value("xml").toString().toUtf8();
    bool good = theShippedListIsSound();
    good = theInstallersFilesServe() && good;
    good = lensfunIsInstalled(xml) && good;
    good = adobeIsInstalled() && good;
    good = theSourceIsChosen(xml) && good;
    if (!good) return 1;
    std::cout << "lens sources: OK\n";
    return 0;
}
