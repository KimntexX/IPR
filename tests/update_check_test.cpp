#include "InstalledComponents.h"
#include "UiPreferences.h"
#include "UpdateCheck.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QTemporaryDir>
#include <QUrl>

#include <functional>
#include <iostream>

// The update check of #36 and the record of the Windows installer's components (#89): what the
// site's latest.json says, when a check is due, what IPR offers, and what the installer installed.
namespace {

int failures = 0;

bool check(bool condition, const char *message)
{
    if (!condition) {
        std::cerr << "FAILED: " << message << '\n';
        ++failures;
    }
    return condition;
}

bool write(const QString &path, const QByteArray &bytes)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size();
}

QByteArray feed(const QString &version, const QString &page = QStringLiteral("https://ipr.drive-photo.fr/fr/telecharger/"))
{
    return QStringLiteral(R"({"schema": 1, "generated": "2026-12-31T10:00:00Z", "channels": {
        "stable": {"version": "%1", "tag": "release-v%1", "notes_url": "https://github.com/KimntexX/IPR/releases/tag/release-v%1",
                   "download_page": {"fr": "%2", "en": "https://ipr.drive-photo.fr/en/download/"}, "packages": []},
        "beta": null}})").arg(version, page).toUtf8();
}

bool waitFor(const std::function<bool()> &done)
{
    QElapsedTimer clock;
    clock.start();
    while (!done() && clock.elapsed() < 10000)
        QCoreApplication::processEvents(QEventLoop::AllEvents, 50);
    return done();
}

void testParse()
{
    const auto offer = UpdateCheck::parse(feed(QStringLiteral("1.5.250")), QStringLiteral("stable"));
    check(offer && offer->version == QStringLiteral("1.5.250"), "the stable release is read");
    check(offer && offer->notes.toString().endsWith(QStringLiteral("release-v1.5.250")), "its notes");
    check(offer && offer->downloadFrench.toString() == QStringLiteral("https://ipr.drive-photo.fr/fr/telecharger/")
              && offer->downloadEnglish.toString() == QStringLiteral("https://ipr.drive-photo.fr/en/download/"),
          "both download pages");
    QString error;
    check(!UpdateCheck::parse(feed(QStringLiteral("1.5.250")), QStringLiteral("beta"), &error) && !error.isEmpty(),
          "a channel without a release offers nothing");
    check(!UpdateCheck::parse("{", QStringLiteral("stable")), "a damaged file offers nothing");
    check(!UpdateCheck::parse(QByteArray(feed(QStringLiteral("1.5.250"))).replace("\"schema\": 1", "\"schema\": 2"),
                              QStringLiteral("stable")), "an unknown schema offers nothing");
    check(!UpdateCheck::parse(feed(QStringLiteral("latest")), QStringLiteral("stable")), "a version that is not one");
    const auto plain = UpdateCheck::parse(feed(QStringLiteral("1.5.250"), QStringLiteral("http://example.com/")),
                                          QStringLiteral("stable"));
    check(plain && plain->downloadFrench.scheme() == QStringLiteral("https"),
          "a page that is not https is not kept: the other language's serves");
}

void testVersions()
{
    check(UpdateCheck::release(QStringLiteral("1.4.244")) == QList<int>({1, 4, 244}), "a release");
    check(UpdateCheck::release(QStringLiteral("v0.9.211-beta")) == QList<int>({0, 9, 211}), "a beta tag");
    check(UpdateCheck::release(QStringLiteral("1.4.244+dev.3")) == QList<int>({1, 4, 244}), "a development build");
    check(!UpdateCheck::release(QStringLiteral("1.4")) && !UpdateCheck::release(QStringLiteral("1.4.x"))
              && !UpdateCheck::release(QStringLiteral(" ; rm")), "anything else");
    check(UpdateCheck::newer(QStringLiteral("1.10.0"), QStringLiteral("1.9.300")), "numbers, not text");
    check(!UpdateCheck::newer(QStringLiteral("1.4.244"), QStringLiteral("1.4.244")), "the same release");
    check(!UpdateCheck::newer(QStringLiteral("1.4.243"), QStringLiteral("1.4.244")), "an older one");
    check(!UpdateCheck::newer(QStringLiteral("2.0.0"), QStringLiteral("unknown")), "an unknown running version");
    const QDateTime now = QDateTime::fromString(QStringLiteral("2026-12-31T12:00:00Z"), Qt::ISODate);
    check(UpdateCheck::due({}, now), "never checked");
    check(!UpdateCheck::due(now.addSecs(-3600), now), "an hour ago");
    check(UpdateCheck::due(now.addDays(-1), now), "a day ago");
    check(UpdateCheck::due(now.addDays(2), now), "a date in the future, a clock that moved back");
}

void testInstalledComponents()
{
    QTemporaryDir folder;
    if (!check(folder.isValid(), "temporary folder"))
        return;
    const QString installation = folder.filePath(QStringLiteral("IPR"));
    const QString bin = installation + QStringLiteral("/bin");
    QDir().mkpath(bin);
    check(InstalledComponents::installationFolder(bin) == QDir(installation).absolutePath(), "the folder above bin");
    check(!InstalledComponents::read(installation), "a ZIP has no record");
    check(InstalledComponents::maintenanceTool(installation).isEmpty(), "nor a maintenance tool");
    check(InstalledComponents::addHint(bin).contains(QStringLiteral("installateur")), "the hint names the installer");
    // As the Qt Installer Framework writes it.
    check(write(installation + QStringLiteral("/components.xml"), R"(<?xml version="1.0"?>
<Packages>
    <ApplicationName>IPR - Image Processing Room</ApplicationName>
    <ApplicationVersion>1.5.250</ApplicationVersion>
    <Package>
        <Name>ipr.app</Name>
        <Title>IPR</Title>
        <Version>1.5.250</Version>
    </Package>
    <Package>
        <Name>ipr.profiles.adobe</Name>
        <Title>Adobe</Title>
    </Package>
</Packages>
)"), "record written");
    const auto names = InstalledComponents::read(installation);
    check(names && *names == QStringList({"ipr.app", "ipr.profiles.adobe"}), "the chosen components, not the titles");
    check(write(installation + QStringLiteral("/components.xml"), "<Packages><Package><Name>ipr.app</Name>"),
          "damaged record written");
    check(!InstalledComponents::read(installation), "a damaged record is none");
#ifdef Q_OS_WIN
    check(write(installation + QStringLiteral("/maintenancetool.exe"), "MZ"), "tool written");
    check(!InstalledComponents::maintenanceTool(installation).isEmpty(), "the maintenance tool is found");
    check(InstalledComponents::addHint(bin).contains(QStringLiteral("Composants et mises à jour")),
          "the hint names the Help menu entry");
#endif
}

void testService()
{
    QTemporaryDir folder;
    if (!check(folder.isValid(), "temporary folder"))
        return;
    UiPreferences preferences(folder.filePath(QStringLiteral("ipr-ui.ini")));
    const QString bin = folder.filePath(QStringLiteral("IPR/bin"));
    QDir().mkpath(bin);
    const QString served = folder.filePath(QStringLiteral("latest.json"));
    check(write(served, feed(QStringLiteral("1.5.250"))), "feed written");
    UpdateService service(preferences, bin, QStringLiteral("1.4.244"), QUrl::fromLocalFile(served));
    check(!service.enabled() && !service.asked() && !service.managed() && !service.adobeRequested(),
          "off and unasked until the first start's answer");

    // Off: the start-up check reads nothing.
    service.checkIfDue();
    check(!service.checking() && preferences.value(QStringLiteral("updates/lastCheck")).toString().isEmpty(),
          "nothing is read while the user has not agreed");

    QList<bool> finished;   // one entry per ended check: whether the user asked for it
    QObject::connect(&service, &UpdateService::checkFinished, [&finished](bool manual) { finished.append(manual); });
    service.setEnabled(true);
    check(service.enabled() && service.asked(), "the answer is kept");
    service.checkIfDue();
    check(waitFor([&] { return finished.size() == 1; }), "the daily check ends");
    check(service.available() && service.latestVersion() == QStringLiteral("1.5.250"), "a newer release is offered");
    check(finished.size() == 1 && !finished.at(0), "as the start-up check");
    check(!preferences.value(QStringLiteral("updates/lastCheck")).toString().isEmpty(), "its time is kept");

    service.checkIfDue();
    check(!service.checking(), "once a day");

    check(write(served, feed(QStringLiteral("1.4.244"))), "feed rewritten");
    service.check();
    check(waitFor([&] { return finished.size() == 2; }), "a check on demand ends");
    check(!service.available() && service.message().contains(QStringLiteral("1.4.244")), "up to date");
    check(finished.at(1), "as a manual check");

    check(write(served, "not json"), "damaged feed");
    service.check();
    check(waitFor([&] { return finished.size() == 3; }), "a damaged file ends the check");
    check(!service.available() && !service.message().isEmpty(), "and says it failed, without stopping IPR");

    QFile::remove(served);
    service.check();
    check(waitFor([&] { return finished.size() == 4; }), "a missing file ends the check");

    // Without the maintenance tool nothing starts it; the download page needs an offer.
    check(!service.manageComponents() && !service.message().isEmpty(), "no maintenance tool, a message");
}

void testAdobeRequest()
{
    QTemporaryDir folder;
    if (!check(folder.isValid(), "temporary folder"))
        return;
    UiPreferences preferences(folder.filePath(QStringLiteral("ipr-ui.ini")));
    const QString installation = folder.filePath(QStringLiteral("IPR"));
    QDir().mkpath(installation + QStringLiteral("/bin"));
    check(write(installation + QStringLiteral("/components.xml"),
                "<Packages><Package><Name>ipr.app</Name></Package><Package><Name>ipr.profiles.adobe</Name></Package></Packages>"),
          "record written");
    UpdateService service(preferences, installation + QStringLiteral("/bin"), QStringLiteral("1.4.244"),
                          QUrl::fromLocalFile(folder.filePath(QStringLiteral("none.json"))));
    check(service.adobeRequested(), "Adobe chosen in the installer is offered");
    service.dismissAdobe();
    check(!service.adobeRequested(), "once");
}

}

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    testParse();
    testVersions();
    testInstalledComponents();
    testService();
    testAdobeRequest();
    if (failures == 0)
        std::cout << "updateCheckTests: all checks passed\n";
    return failures == 0 ? 0 : 1;
}
