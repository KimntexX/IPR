#include "ApplicationInfo.h"
#include "DisplayColor.h"
#include "DisplayColorManager.h"
#include "ExportDestinations.h"
#include "LensSourceService.h"
#include "UiPreferences.h"
#include "imageeditor.h"
#include "controlled_memory.h"
#include "imageprovider.h"

#include <QColorSpace>
#include <QFile>
#include <QCryptographicHash>
#include <QGuiApplication>
#include <QFont>
#include <QFontDatabase>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QImage>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QDir>
#include <QFileInfo>
#include <QQuickItem>
#include <QQuickWindow>
#include <QTimer>
#include <QQmlComponent>
#include <QQmlContext>
#include <QQmlEngine>
#include <QScopedPointer>
#include <QSettings>
#include <QTemporaryDir>
#include <QUrl>
#include <QWindow>
#include <QtQml>
#include <functional>
#include <iostream>
#include <cmath>

namespace {
double luminance(const QColor &colour)
{
    const auto linear = [](double c) { return c <= .04045 ? c / 12.92 : std::pow((c + .055) / 1.055, 2.4); };
    return .2126 * linear(colour.redF()) + .7152 * linear(colour.greenF()) + .0722 * linear(colour.blueF());
}
double contrast(const QColor &a, const QColor &b)
{
    const double x = luminance(a), y = luminance(b);
    return (std::max(x, y) + .05) / (std::min(x, y) + .05);
}
bool check(bool condition, const char *message)
{
    if (!condition) std::cerr << "FAILED: " << message << '\n';
    return condition;
}
QQuickItem *visualItem(QQuickItem *root, const QString &name)
{
    if (root->objectName() == name) return root;
    for (auto *child : root->childItems())
        if (auto *found = visualItem(child, name)) return found;
    return nullptr;
}
QVariantList listValue(const QVariant &value)
{
    return value.metaType() == QMetaType::fromType<QJSValue>()
        ? value.value<QJSValue>().toVariant().toList() : value.toList();
}
void settleEditor(ImageEditor &editor)
{
    QElapsedTimer timer;
    timer.start();
    do {
        QEventLoop loop;
        QTimer::singleShot(10, &loop, &QEventLoop::quit);
        loop.exec();
    } while (editor.busy() && timer.elapsed() < 5000);
}
bool captureReview(QWindow *window, const QString &name)
{
    const QString directory = qEnvironmentVariable("IPR_UI_CAPTURE_DIRECTORY");
    if (directory.isEmpty()) return true;
    auto *quickWindow = qobject_cast<QQuickWindow *>(window);
    if (!quickWindow || !QDir().mkpath(directory)) return false;
    QEventLoop loop;
    QTimer::singleShot(100, &loop, &QEventLoop::quit);
    loop.exec();
    return quickWindow->grabWindow().save(QDir(directory).filePath(name + ".png"));
}
QObject *withProperty(QObject *root, const char *property)
{
    for (QObject *child : root->findChildren<QObject *>())
        if (child->property(property).isValid()) return child;
    return nullptr;
}
QObject *qualityControl(QObject *root)
{
    for (QObject *child : root->findChildren<QObject *>())
        if (child->property("label").toString() == QStringLiteral("Qualité JPEG")) return child;
    return nullptr;
}

bool checkDriveReview(QQmlEngine &engine)
{
    const QString samples = QStringLiteral(IPR_QML_DIRECTORY "/../../docs/validation/raw/");
    QQmlComponent fixture(&engine);
    fixture.setData(R"QML(
import QtQuick
import QtQuick.Controls

ApplicationWindow {
    id: window
    objectName: "driveReviewFixture"
    width: 1280
    height: 820
    visible: true
    // IPR's interface palettes (InterfacePaletteSelector), applied as Main.qml applies them.
    property var theme: ({ background: "#20242b", panel: "#2a3039", text: "#edf2f8" })
    property string samples: ""
    color: theme.background
    palette.window: theme.panel
    palette.windowText: theme.text
    palette.text: theme.text
    palette.buttonText: theme.text
    palette.base: Qt.darker(theme.panel, 1.10)
    palette.button: Qt.darker(theme.panel, 1.10)
    palette.mid: Qt.tint(theme.panel, Qt.rgba(Qt.color(theme.text).r, Qt.color(theme.text).g, Qt.color(theme.text).b, 0.25))

    QtObject {
        id: editor
        readonly property bool hasImage: false
        function thumbnailSource(url) { return url }
    }
    QtObject {
        id: destination
        objectName: "driveReviewDestination"
        readonly property var accounts: [
            { label: "drive-photo · Camille", key: "drive-photo" },
            { label: "Studio · Camille", key: "studio" }
        ]
        readonly property string selectedAccount: "studio"
        readonly property var folders: [
            { id: "portfolio", label: "Portfolio" },
            { id: "prints", label: "Tirages" },
            { id: "shared", label: "À partager" },
            { id: "archives", label: "Archives / Décembre" }
        ]
        property var selectedFolders: ["portfolio"]
        readonly property var photos: [
            { name: "6V1A0112.CR3", url: window.samples + "extraits-bruit-v2-6V1A0112-2026-10-05.png" },
            { name: "6V1A9421.CR3", url: window.samples + "extraits-bruit-v2-6V1A9421-2026-10-05.png" },
            { name: "IMG_8677.jpg", url: "" },
            { name: "IMG_8709.jpg", url: "" }
        ]
        readonly property bool busy: false
        readonly property bool finished: false
        readonly property bool loading: false
        readonly property int total: photos.length
        readonly property string message: ""
        readonly property var folderLinks: []
        function setFolderSelected(key, selected) {
            selectedFolders = selected ? selectedFolders.concat([key])
                                       : selectedFolders.filter(folder => folder !== key)
        }
    }

    DriveExportDialog {
        id: review
        objectName: "driveReview"
        anchors.centerIn: Overlay.overlay
        width: Math.min(window.width - 64, 1240)
        height: Math.min(window.height - 48, 780)
        destinations: destination
        editor: editor
        // The preferences' theme as UiPreferences gives it: colours, not strings.
        preferences: QtObject {
            readonly property var theme: ({ background: Qt.color(window.theme.background),
                                            panel: Qt.color(window.theme.panel), text: Qt.color(window.theme.text) })
        }
        Component.onCompleted: open()
    }
}
)QML", QUrl::fromLocalFile(QStringLiteral(IPR_QML_DIRECTORY "/test-drive-review.qml")));
    QScopedPointer<QObject> object(fixture.create());
    if (!object)
        std::cerr << fixture.errorString().toStdString() << '\n';
    auto *window = qobject_cast<QQuickWindow *>(object.data());
    if (!check(window, "drive review fixture opens"))
        return false;
    window->setProperty("samples", QUrl::fromLocalFile(QDir::cleanPath(samples) + QLatin1Char('/')).toString());
    const auto settle = [](int milliseconds) {
        QEventLoop frame;
        QTimer::singleShot(milliseconds, &frame, &QEventLoop::quit);
        frame.exec();
    };
    settle(70);

    auto *review = object->findChild<QObject *>("driveReview");
    auto *destination = object->findChild<QObject *>("driveReviewDestination");
    auto *pick = visualItem(window->contentItem(), "drivePicker");
    auto *folders = visualItem(window->contentItem(), "driveFolderList");
    auto *photos = visualItem(window->contentItem(), "drivePhotoList");
    auto *row = visualItem(window->contentItem(), "driveFolderRow_prints");
    auto *first = visualItem(window->contentItem(), "driveFolderRow_portfolio");
    auto *all = visualItem(window->contentItem(), "driveSelectAll");
    auto *none = visualItem(window->contentItem(), "driveSelectNone");
    auto *summary = visualItem(window->contentItem(), "driveSendSummary");
    auto *send = visualItem(window->contentItem(), "driveSendButton");
    if (!check(review && destination && pick && folders && photos && row && first && all && none && summary && send,
               "drive review exposes the drive, the folders, the photos and the selection shortcuts"))
        return false;
    if (!check(review->property("width").toInt() >= 1200 && pick->property("count").toInt() == 2
               && pick->property("currentValue").toString() == QStringLiteral("studio")
               && folders->mapToItem(nullptr, QPointF()).x() < photos->mapToItem(nullptr, QPointF()).x()
               && photos->property("count").toInt() == 4 && row->height() >= 56,
               "large review shows tall folder cards beside the four photos"))
        return false;
    const auto selected = [&] { return listValue(destination->property("selectedFolders")).size(); };
    const auto click = [&](QQuickItem *item, QPointF at) {
        const auto point = item->mapToItem(nullptr, at);
        for (const auto type : {QEvent::MouseButtonPress, QEvent::MouseButtonRelease}) {
            QMouseEvent event(type, point, QPointF(window->mapToGlobal(point.toPoint())), Qt::LeftButton,
                              type == QEvent::MouseButtonPress ? Qt::LeftButton : Qt::NoButton, Qt::NoModifier);
            QCoreApplication::sendEvent(window, &event);
        }
        QCoreApplication::processEvents();
    };
    const auto clickRowEnd = [&] { click(row, QPointF(row->width() - 12, row->height() / 2)); };
    clickRowEnd();
    if (!check(row->property("selected").toBool() && selected() == 2,
               "a click at the far end of the card adds that folder")
        || !check(summary->property("text").toString().contains(QStringLiteral("2")), "the summary counts the folders"))
        return false;

    // Contrast on every palette IPR offers: text on the cards, the selection and the card
    // borders against the panel (WCAG 1.4.3 and 1.4.11).
    struct Palette { const char *name; const char *background; const char *panel; const char *text; };
    const Palette palettes[] = {
        {"drive-review-dark", "#20242b", "#2a3039", "#edf2f8"},
        {"drive-review-light", "#e6e1d7", "#f4f0e6", "#292823"},
        {"drive-review-navy", "#111c2b", "#1b2d45", "#eaf1fc"},
        {"drive-review-burgundy", "#291a20", "#42252e", "#faeef1"},
        {"drive-review-black", "#111214", "#1c1e21", "#ececee"},
    };
    for (const auto &palette : palettes) {
        window->setProperty("theme", QVariantMap{{QStringLiteral("background"), QString::fromLatin1(palette.background)},
                                                 {QStringLiteral("panel"), QString::fromLatin1(palette.panel)},
                                                 {QStringLiteral("text"), QString::fromLatin1(palette.text)}});
        QCoreApplication::processEvents();
        const QColor panel(QString::fromLatin1(palette.panel));
        const auto color = [&](QObject *from, const char *property) { return from->property(property).value<QColor>(); };
        const std::string name = palette.name;
        if (!check(contrast(color(row, "rowBackground"), color(row, "rowText")) >= 4.5, (name + ": selected text").c_str())
            || !check(contrast(color(review, "selectedBackground"), panel) >= 3.0, (name + ": selection on the panel").c_str())
            || !check(contrast(color(review, "cardBorder"), panel) >= 3.0, (name + ": card border on the panel").c_str())
            || !check(contrast(color(review, "cardBorder"), color(review, "cardBackground")) >= 3.0,
                      (name + ": card border on the card").c_str()))
            return false;
        auto *other = visualItem(window->contentItem(), "driveFolderRow_shared");
        if (!check(other && !other->property("selected").toBool()
                   && contrast(color(other, "rowBackground"), color(other, "rowText")) >= 4.5,
                   (name + ": unselected text").c_str()))
            return false;
        if (QString::fromLatin1(palette.name).endsWith(QStringLiteral("dark"))
            || QString::fromLatin1(palette.name).endsWith(QStringLiteral("light"))
            || QString::fromLatin1(palette.name).endsWith(QStringLiteral("navy"))) {
            settle(150);
            if (!check(captureReview(window, QString::fromLatin1(palette.name)), (name + " capture").c_str()))
                return false;
        }
    }

    click(none, QPointF(none->width() / 2, none->height() / 2));
    if (!check(selected() == 0 && !send->property("enabled").toBool(), "« Aucun » clears the folders and disables sending"))
        return false;
    click(all, QPointF(all->width() / 2, all->height() / 2));
    if (!check(selected() == 4 && send->property("enabled").toBool(), "« Tout sélectionner » checks the four folders"))
        return false;
    clickRowEnd();
    return check(!row->property("selected").toBool() && selected() == 3,
                 "clicking the same card again removes that folder");
}
}

int main(int argc, char **argv)
{
    QGuiApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
    QGuiApplication app(argc, argv);
    if (!qEnvironmentVariableIsEmpty("IPR_UI_CAPTURE_DIRECTORY")) {
#ifdef Q_OS_WIN
        // The offscreen backend does not enumerate Windows fonts automatically.
        QFontDatabase::addApplicationFont(qEnvironmentVariable("WINDIR", "C:/Windows") + "/Fonts/segoeui.ttf");
#endif
        app.setFont(QFont(QStringLiteral("Segoe UI")));
    }
    qmlRegisterModule("IPR", 1, 0); // Local QML files provide the same component types.
    QTemporaryDir directory;
    const QString path = directory.filePath(QStringLiteral("ipr-ui.ini"));
    ImageProvider provider;
    ImageEditor editor(&provider, nullptr, nullptr, controlledMemory);
    const auto accountPath = directory.filePath(QStringLiteral("remote.ini"));
    {
        QSettings settings(accountPath, QSettings::IniFormat);
        // Metadata only: this account has no vault entry and cannot make a network request.
        settings.setValue(QStringLiteral("accounts"), QByteArray(R"([{
            "id":"test-drive","name":"Test Drive","protocol":"ipr-v1","auth":"token",
            "base_url":"https://example.invalid/api/v1/","user_id":7,"user_name":"Test","persisted":false
        }])"));
    }
    ExportDestinations destinations(editor, accountPath);
    QQmlEngine engine;
    QQmlComponent component(&engine,
        QUrl::fromLocalFile(QStringLiteral(IPR_QML_DIRECTORY "/Setting.qml")));
    {
        UiPreferences preferences(path);
        preferences.setSectionExpanded("light", false);
        preferences.setSectionExpanded("denoise", true);
        preferences.setSectionExpanded("export", true);
        preferences.setValue("selection/toneCurveChannel", 3);
        preferences.setValue("selection/mixerBand", 7);
        preferences.setValue("selection/gradingZone", 3);
        preferences.setValue("export/format", "TIFF");
        preferences.setValue("export/quality", 83);
        QScopedPointer<QObject> root(component.createWithInitialProperties({
            {QStringLiteral("editor"), QVariant::fromValue(&editor)},
            {QStringLiteral("preferences"), QVariant::fromValue(&preferences)}}));
        if (!root) { std::cerr << component.errorString().toStdString(); return 1; }
        QObject *light = root->findChild<QObject *>(QStringLiteral("lightSection"));
        QObject *noise = root->findChild<QObject *>(QStringLiteral("denoiseSection"));
        QObject *exportGroup = root->findChild<QObject *>(QStringLiteral("exportSection"));
        QObject *format = root->findChild<QObject *>(QStringLiteral("exportFormat"));
        QObject *quality = qualityControl(root.data());
        QObject *mixer = withProperty(root.data(), "band");
        QObject *grading = withProperty(root.data(), "zone");
        if (!check(light && noise && exportGroup && format && quality && mixer && grading,
                   "settings should expose all persisted controls")) return 1;
        if (!check(!light->property("expanded").toBool() && noise->property("expanded").toBool() &&
                   exportGroup->property("expanded").toBool() &&
                   root->property("activeCurve").toInt() == 3 &&
                   mixer->property("band").toInt() == 7 && grading->property("zone").toInt() == 3 &&
                   format->property("currentText").toString() == "TIFF" &&
                   quality->property("value").toInt() == 83,
                   "stored state should override QML defaults without startup writes")) return 1;
        light->setProperty("expanded", true);
        noise->setProperty("expanded", false);
        format->setProperty("currentIndex", 1); // PNG
        quality->setProperty("value", 76);
        root->setProperty("activeCurve", 2);
        QMetaObject::invokeMethod(mixer, "selectBand", Q_ARG(QVariant, 1));
        QMetaObject::invokeMethod(grading, "selectZone", Q_ARG(QVariant, 1));
        preferences.setValue("theme/text", "#abcdef");
        if (!check(preferences.sectionExpanded("light") && !preferences.sectionExpanded("denoise") &&
                   preferences.value("export/format").toString() == "PNG" &&
                   preferences.value("export/quality").toInt() == 76 &&
                   preferences.value("selection/mixerBand").toInt() == 1 &&
                   preferences.value("selection/gradingZone").toInt() == 1 &&
                   root->property("textColor").value<QColor>() == QColor("#abcdef") &&
                   editor.colorMixerValue(1, 0) == 0 && editor.colorMixerValue(1, 1) == 0,
                   "UI interactions should update global preferences without changing photo adjustments")) return 1;
        preferences.sync();
    }
    {
        UiPreferences restored(path);
        QScopedPointer<QObject> root(component.createWithInitialProperties({
            {QStringLiteral("editor"), QVariant::fromValue(&editor)},
            {QStringLiteral("preferences"), QVariant::fromValue(&restored)}}));
        if (!root) { std::cerr << component.errorString().toStdString(); return 1; }
        if (!check(root->findChild<QObject *>(QStringLiteral("lightSection"))->property("expanded").toBool() &&
                   !root->findChild<QObject *>(QStringLiteral("denoiseSection"))->property("expanded").toBool() &&
                   root->property("activeCurve").toInt() == 2 &&
                   root->findChild<QObject *>(QStringLiteral("exportFormat"))->property("currentText").toString() == "PNG" &&
                   qualityControl(root.data())->property("value").toInt() == 76 &&
                   withProperty(root.data(), "band")->property("band").toInt() == 1,
                   "a recreated settings panel should restore the last UI state")) return 1;
    }
    {
        // Exercise the actual window/context wiring without touching user preferences.
        UiPreferences preferences(path);
        preferences.setValue("layout/showImageInfo", false);
        preferences.setValue("layout/showHistogram", false);
        preferences.setValue("layout/showFilmstrip", false);
        preferences.setValue("theme/background", "#112233");
        // Neither source on this computer; Lensfun served from a folder.
        QTemporaryDir lenses;
        qputenv("IPR_ADOBE_CAMERARAW_DIR", lenses.filePath("adobe").toUtf8());
        LensfunDatabase::setRootForTests(lenses.filePath("lensfun"));
        const QByteArray database = "<lensdatabase version=\"2\"></lensdatabase>";
        QFile served(lenses.filePath("a.xml"));
        if (!check(served.open(QIODevice::WriteOnly) && served.write(database) == database.size() && served.flush(), "Lensfun served")) return 1;
        LensfunDatabase::Release release;
        release.commit = QString(40, QLatin1Char('a'));
        release.date = QStringLiteral("2026-12-03");
        release.url = QUrl::fromLocalFile(lenses.path()).toString() + QStringLiteral("/%1");
        release.credit = QStringLiteral("Lensfun contributors");
        release.licence = QStringLiteral("CC BY-SA 3.0");
        release.bytes = database.size();
        release.files.push_back({QStringLiteral("a.xml"), database.size(),
                                 QString::fromLatin1(QCryptographicHash::hash(database, QCryptographicHash::Sha256).toHex())});
        LensSourceService lensSources({release, {}, {}});
        engine.rootContext()->setContextProperty("lensSources", &lensSources);
        // Every monitor reports a Display P3 profile.
        const QByteArray p3 = QColorSpace(QColorSpace::DisplayP3).iccProfile();
        DisplayColorManager displayColor(preferences, [p3](QScreen *) {
            MonitorProfiles::SystemProfile profile;
            profile.icc = p3;
            profile.origin = QStringLiteral("p3.icc");
            return profile;
        });
        engine.rootContext()->setContextProperty("displayColor", &displayColor);
        engine.rootContext()->setContextProperty("imageEditor", &editor);
        engine.rootContext()->setContextProperty("exportDestinations", &destinations);
        engine.rootContext()->setContextProperty("uiPreferences", &preferences);
        // An installed program: its licence texts beside it, in share/IPR/licenses.
        QTemporaryDir installed;
        if (!check(installed.isValid() && QDir(installed.path()).mkpath(QStringLiteral("bin")) &&
                   QDir(installed.path()).mkpath(QStringLiteral("share/IPR/licenses")), "an installed layout")) return 1;
        if (!check(ApplicationInfo::licencesFolder(QString()).isEmpty() &&
                   ApplicationInfo::licencesFolder(installed.path()).isEmpty() &&
                   ApplicationInfo::licencesFolder(installed.filePath(QStringLiteral("bin"))) ==
                       QFileInfo(installed.filePath(QStringLiteral("share/IPR/licenses"))).canonicalFilePath(),
                   "the licence folder is found beside an installed program, and only there")) return 1;
        const QString licences = installed.filePath(QStringLiteral("share/IPR/licenses"));
        {
            QDir(licences).mkpath(QStringLiteral("onnxruntime"));
            QFile mit(licences + QStringLiteral("/MIT.txt"));
            QFile onnx(licences + QStringLiteral("/onnxruntime/LICENSE"));
            QFile image(licences + QStringLiteral("/logo.png"));
            QFile outside(installed.filePath(QStringLiteral("share/IPR/secret.txt")));
            if (!check(mit.open(QIODevice::WriteOnly) && mit.write("Permission is hereby granted, gratuitement.") > 0 &&
                       onnx.open(QIODevice::WriteOnly) && onnx.write("MIT License") > 0 &&
                       image.open(QIODevice::WriteOnly) && outside.open(QIODevice::WriteOnly),
                       "licence fixtures")) return 1;
        }
        if (!check(ApplicationInfo::licenceFiles(licences) == QStringList({"MIT.txt", "onnxruntime/LICENSE"}) &&
                   ApplicationInfo::licenceText(licences, QStringLiteral("MIT.txt")).value_or(QString()) ==
                       QStringLiteral("Permission is hereby granted, gratuitement.") &&
                   !ApplicationInfo::licenceText(licences, QStringLiteral("../secret.txt")) &&
                   !ApplicationInfo::licenceText(licences, installed.filePath(QStringLiteral("share/IPR/secret.txt"))) &&
                   !ApplicationInfo::licenceText(licences, QStringLiteral("missing.txt")) &&
                   ApplicationInfo::licenceFiles(QString()).isEmpty(),
                   "the licence texts are listed and read inside their folder only")) return 1;
        if (!check(ApplicationInfo::reportPage(QStringLiteral("fr_FR")) == QUrl("https://ipr.drive-photo.fr/fr/signaler/") &&
                   ApplicationInfo::reportPage(QStringLiteral("en_US")) == QUrl("https://ipr.drive-photo.fr/en/report/"),
                   "a report goes to the site's form, in the language of the interface")) return 1;
        QCoreApplication::setApplicationVersion(QStringLiteral("1.0.0-test"));
        ApplicationInfoObject applicationInfo(installed.filePath(QStringLiteral("bin")), installed.filePath(QStringLiteral("logs")));
        if (!check(applicationInfo.logFolder() == QUrl::fromLocalFile(installed.filePath(QStringLiteral("logs"))) &&
                   ApplicationInfoObject(installed.filePath(QStringLiteral("bin"))).logFolder().isEmpty(),
                   "the log folder is offered only when the log is on")) return 1;
        engine.rootContext()->setContextProperty("appInfo", &applicationInfo);
        QQmlComponent mainComponent(&engine, QUrl(QStringLiteral("qrc:/IPR/Main.qml")));
        QScopedPointer<QObject> root(mainComponent.create());
        if (!root) { std::cerr << mainComponent.errorString().toStdString(); return 1; }
        auto *window = qobject_cast<QWindow *>(root.data());
        const auto shortcut = [&](int key, Qt::KeyboardModifiers modifiers, const QString &text) {
            window->requestActivate();
            QCoreApplication::processEvents();
            QKeyEvent press(QEvent::KeyPress, key, modifiers, text);
            QKeyEvent release(QEvent::KeyRelease, key, modifiers, text);
            QCoreApplication::sendEvent(window, &press);
            QCoreApplication::sendEvent(window, &release);
            QCoreApplication::processEvents();
        };
        QObject *info = root->findChild<QObject *>(QStringLiteral("imageInfoPanel"));
        QObject *ribbon = root->findChild<QObject *>(QStringLiteral("thumbnailRibbon"));
        QObject *histogram = root->findChild<QObject *>(QStringLiteral("histogramModule"));
        QObject *dialog = root->findChild<QObject *>(QStringLiteral("preferencesDialog"));
        if (!check(window && window->isVisible() && info && ribbon && histogram && dialog &&
                   !info->property("visible").toBool() && !ribbon->property("visible").toBool() &&
                   !histogram->property("visible").toBool() &&
                   root->property("color").value<QColor>() == QColor("#112233"),
                   "Main should restore the window, theme and hidden panels")) return 1;
        const auto *infoBar = info->findChild<QObject *>(QStringLiteral("imageInfoScrollBar"));
        if (!check(infoBar && infoBar->property("x").toDouble() > 100,
                   "the information panel's scroll bar leaves its text readable")) return 1;
        auto *footer = root->property("footer").value<QObject *>();
        if (!check(footer && footer->property("font").value<QFont>().pointSize() == 12,
                   "the message area is written at 12 points")) return 1;

        // A failed command shows where the user acted, two seconds, then fades.
        auto *errorPopup = root->findChild<QObject *>(QStringLiteral("commandErrorPopup"));
        if (!check(errorPopup != nullptr, "the window has its error message")) return 1;
        const auto settle = [](int milliseconds) {
            QEventLoop loop;
            QTimer::singleShot(milliseconds, &loop, &QEventLoop::quit);
            loop.exec();
        };
        const auto until = [&](const std::function<bool()> &done, int milliseconds) {
            QElapsedTimer clock;
            clock.start();
            while (!done() && clock.elapsed() < milliseconds)
                settle(5);
            return done();
        };
        // Without a click, above the footer, and no button touched.
        emit editor.errorReported(QStringLiteral("no button"));
        if (!check(until([&] { return errorPopup->property("opened").toBool(); }, 1000) &&
                   errorPopup->property("shownOn").value<QObject *>() == nullptr &&
                   errorPopup->property("detail").toString() == QStringLiteral("no button"),
                   "an error without a click shows by itself")) return 1;
        QMetaObject::invokeMethod(errorPopup, "close");
        if (!check(until([&] { return !errorPopup->property("visible").toBool(); }, 2000), "it can be closed")) return 1;

        QQmlComponent buttonComponent(&engine, QUrl(QStringLiteral("qrc:/IPR/PreferenceButton.qml")));
        auto *probeWindow = qobject_cast<QQuickWindow *>(window);
        QScopedPointer<QObject> buttonObject(buttonComponent.createWithInitialProperties(
            {{QStringLiteral("width"), 120}, {QStringLiteral("x"), 200}, {QStringLiteral("y"), 200}}));
        auto *probeButton = qobject_cast<QQuickItem *>(buttonObject.data());
        if (!check(probeWindow && probeButton, "a button to press")) return 1;
        probeButton->setParentItem(probeWindow->contentItem());
        probeButton->setZ(1000);
        const QPointF inside = probeButton->mapToScene(QPointF(60, 15));
        const auto press = [&](QEvent::Type type, const QPointF &point) {
            QMouseEvent event(type, point, QPointF(probeWindow->mapToGlobal(point.toPoint())), Qt::LeftButton,
                              type == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::MouseButtons(Qt::LeftButton),
                              Qt::NoModifier);
            QCoreApplication::sendEvent(probeWindow, &event);
            QCoreApplication::processEvents();
        };
        settle(50);
        press(QEvent::MouseButtonPress, inside);
        press(QEvent::MouseButtonRelease, inside);
        emit editor.errorReported(QStringLiteral("this button"));
        QElapsedTimer shown;
        shown.start();
        if (!check(until([&] { return errorPopup->property("opened").toBool(); }, 1000) &&
                   errorPopup->property("shownOn").value<QObject *>() == probeButton &&
                   probeButton->property("errorShown").toBool(), "the error shows on the button just released")) return 1;
        if (!check(until([&] { return probeButton->scale() > 1.05; }, 1000), "the button grows")) return 1;
        if (!check(errorPopup->property("y").toReal() >= inside.y(), "the message is under the button")) return 1;
        settle(1000);
        if (!check(errorPopup->property("opened").toBool() && errorPopup->property("opacity").toReal() == 1.0,
                   "it stays fully visible for the first second")) return 1;
        if (!check(until([&] { const qreal o = errorPopup->property("opacity").toReal(); return o > 0.0 && o < 1.0; }, 2500),
                   "then it fades")) return 1;
        if (!check(shown.elapsed() >= 1900, "not before two seconds")) return 1;
        if (!check(!probeButton->property("errorShown").toBool(), "the button lets go as it fades")) return 1;
        if (!check(until([&] { return !errorPopup->property("visible").toBool(); }, 1500), "and it leaves by itself")) return 1;
        if (!check(until([&] { return probeButton->scale() == 1.0; }, 1000), "the button returns to its size")) return 1;

        // A release long ago does not answer for a later failure, and a press elsewhere takes it away.
        press(QEvent::MouseButtonPress, inside);
        press(QEvent::MouseButtonRelease, inside);
        settle(1100);
        emit editor.errorReported(QStringLiteral("much later"));
        if (!check(until([&] { return errorPopup->property("opened").toBool(); }, 1000) &&
                   errorPopup->property("shownOn").value<QObject *>() == nullptr &&
                   !probeButton->property("errorShown").toBool(), "a late failure is not the button's")) return 1;
        press(QEvent::MouseButtonPress, inside);
        press(QEvent::MouseButtonRelease, inside);
        if (!check(until([&] { return !errorPopup->property("visible").toBool(); }, 1500), "a press takes it away")) return 1;
        // A button that goes away while its error shows leaves nothing behind.
        press(QEvent::MouseButtonPress, inside);
        press(QEvent::MouseButtonRelease, inside);
        emit editor.errorReported(QStringLiteral("gone"));
        if (!check(until([&] { return errorPopup->property("shownOn").value<QObject *>() == probeButton; }, 1000), "shown on it")) return 1;
        buttonObject.reset();
        if (!check(errorPopup->property("shownOn").value<QObject *>() == nullptr, "the message forgets a button that left")) return 1;
        QMetaObject::invokeMethod(errorPopup, "close");
        if (!check(until([&] { return !errorPopup->property("visible").toBool(); }, 1500), "and closes")) return 1;
        preferences.setValue("layout/showImageInfo", true);
        preferences.setValue("layout/showHistogram", true);
        preferences.setValue("layout/showFilmstrip", true);
        auto *applicationActions = root->findChild<QObject *>("applicationActions");
        if (!check(applicationActions && !root->findChild<QObject *>("saveAdjustmentsAction")->property("enabled").toBool() &&
                   !root->findChild<QObject *>("duplicateImageAction")->property("enabled").toBool() &&
                   !root->findChild<QObject *>("exportImageAction")->property("enabled").toBool(),
                   "file actions must guard unavailable engine APIs and missing images")) return 1;
        auto *openPhotoButton = root->findChild<QQuickItem *>("openImageButton");
        auto *openFolderButton = root->findChild<QQuickItem *>("openFolderButton");
        auto *guide = root->findChild<QQuickItem *>("gettingStartedGuide");
        if (!check(openPhotoButton && openPhotoButton->isVisible() &&
                   openPhotoButton->property("action").value<QObject *>() == root->findChild<QObject *>("openImageAction") &&
                   openFolderButton && openFolderButton->isVisible() &&
                   openFolderButton->property("action").value<QObject *>() == root->findChild<QObject *>("openFolderAction") &&
                   guide && !guide->isVisible(), "welcome offers distinct photo and folder actions")) return 1;
        if (!check(captureReview(window, "first-use-welcome"), "welcome capture should save")) return 1;
        qobject_cast<QQuickWindow *>(window)->contentItem()->forceActiveFocus();
        shortcut(Qt::Key_O, Qt::ControlModifier, "o");
        QObject *openDialog = root->findChild<QObject *>("openImageDialog");
        if (!check(openDialog && openDialog->property("visible").toBool(), "Ctrl O must open the image chooser")) return 1;
        QMetaObject::invokeMethod(openDialog, "close");
        QCoreApplication::processEvents();
        shortcut(Qt::Key_O, Qt::ControlModifier | Qt::ShiftModifier, "O");
        QObject *folderChooser = root->findChild<QObject *>("openFolderDialog");
        if (!check(folderChooser && folderChooser->property("visible").toBool(), "Ctrl Shift O must open the folder chooser")) return 1;
        QMetaObject::invokeMethod(folderChooser, "close");
        {
            QEventLoop closingDialogs;
            QTimer::singleShot(250, &closingDialogs, &QEventLoop::quit);
            closingDialogs.exec();
        }
        window->requestActivate();
        QMetaObject::invokeMethod(dialog, "open");
        QCoreApplication::processEvents();
        if (!check(info->property("visible").toBool() && ribbon->property("visible").toBool() &&
                   histogram->property("visible").toBool() && dialog->property("visible").toBool(),
                   "panel visibility and preferences dialog should react at runtime")) return 1;
        QObject *tabs = dialog->findChild<QObject *>("preferencesTabs");
        const QStringList pages{"interfacePreferencesPage", "appearancePreferencesPage", "advancedRawPreferencesPage",
                                "displayPreferencesPage", "opticsPreferencesPage", "shortcutsPreferencesPage"};
        if (!check(tabs && tabs->property("count").toInt() == 6,
                   "preferences must provide six independent navigation tabs")) return 1;
        for (int index = 0; index < pages.size(); ++index) {
            tabs->setProperty("currentIndex", index);
            QCoreApplication::processEvents();
            auto *page = dialog->findChild<QQuickItem *>(pages[index]);
            if (!check(page && page->isVisible() && page->height() > 0 &&
                       page->property("contentWidth").toDouble() <= page->width() &&
                       page->findChild<QObject *>("preferenceScrollBar")->property("width").toDouble() == 6,
                       "each preferences page must fit and use a slim scrollbar")) return 1;
        }
        // For a visual review: each page of the window saved where IPR_PREFERENCES_GRAB says.
        if (const QString grab = qEnvironmentVariable("IPR_PREFERENCES_GRAB"); !grab.isEmpty()) {
            for (int index = 0; index < pages.size(); ++index) {
                tabs->setProperty("currentIndex", index);
                QEventLoop drawn;
                QTimer::singleShot(300, &drawn, &QEventLoop::quit);
                drawn.exec();
                if (auto *quick = qobject_cast<QQuickWindow *>(window))
                    quick->grabWindow().save(QStringLiteral("%1-%2.png").arg(grab).arg(index));
            }
        }
        // The monitor's profile (#94): shown, then plain sRGB to compare, then back.
        {
            tabs->setProperty("currentIndex", 3);
            QCoreApplication::processEvents();
            const auto text = [&](const char *name) {
                QObject *item = dialog->findChild<QObject *>(QString::fromLatin1(name));
                return item ? item->property("text").toString() : QString();
            };
            QObject *managed = dialog->findChild<QObject *>("displayColorManagementCheckBox");
            if (!check(managed && managed->property("checked").toBool() && text("activeDisplayProfile").contains("P3") &&
                       displayColor.profile() && !displayColor.profile()->isSrgb() &&
                       displayColor.screens().size() == QGuiApplication::screens().size(),
                       "the monitor's profile is followed and shown")) return 1;
            managed->setProperty("checked", false);
            QMetaObject::invokeMethod(managed, "toggled");
            if (!check(preferences.value("display/colorManagement").toBool() == false && displayColor.profile()->isSrgb() &&
                       text("activeDisplayProfile").contains("sRGB"),
                       "unchecked, the preview compares with plain sRGB")) return 1;
            managed->setProperty("checked", true);
            QMetaObject::invokeMethod(managed, "toggled");
            if (!check(!displayColor.profile()->isSrgb(), "checked again, the monitor's profile is back")) return 1;
            // An ICC file that cannot serve is refused, the system's profile kept.
            QTemporaryDir icc;
            QFile broken(icc.filePath(QStringLiteral("broken.icc")));
            if (!check(broken.open(QIODevice::WriteOnly) && broken.write("not a profile") > 0, "a broken file")) return 1;
            broken.close();
            const QString refused = displayColor.chooseFile(QUrl::fromLocalFile(broken.fileName()));
            if (!check(!refused.isEmpty() && preferences.value("display/profile").toString().isEmpty(),
                       "a broken ICC file is refused")) return 1;
            QFile adobe(icc.filePath(QStringLiteral("adobe.icc")));
            if (!check(adobe.open(QIODevice::WriteOnly) && adobe.write(QColorSpace(QColorSpace::AdobeRgb).iccProfile()) > 0,
                       "an Adobe RGB file")) return 1;
            adobe.close();
            displayColor.chooseFile(QUrl::fromLocalFile(adobe.fileName()));
            QCoreApplication::processEvents();
            if (!check(preferences.value("display/profile").toString() == adobe.fileName() &&
                       displayColor.status().contains(QStringLiteral("préférences")) && !displayColor.profile()->isSrgb() &&
                       dialog->findChild<QObject *>("systemDisplayProfileButton")->property("visible").toBool(),
                       "a chosen ICC file replaces the system's")) return 1;
            QMetaObject::invokeMethod(dialog->findChild<QObject *>("systemDisplayProfileButton"), "clicked");
            if (!check(preferences.value("display/profile").toString().isEmpty() && text("activeDisplayProfile").contains("P3"),
                       "back to the system's profile")) return 1;
        }
        // The lens sources: one is chosen, then Lensfun is installed from its button.
        {
            tabs->setProperty("currentIndex", 4);
            QCoreApplication::processEvents();
            const auto shown = [&](const char *name) {
                QObject *item = dialog->findChild<QObject *>(QString::fromLatin1(name));
                return item && item->property("visible").toBool();
            };
            QObject *source = dialog->findChild<QObject *>("lensSourceSelector");
            if (!check(source && source->property("currentIndex").toInt() == 0, "the source is automatic at first")) return 1;
            QMetaObject::invokeMethod(source, "activated", Q_ARG(int, 2));
            if (!check(preferences.value("lens/source").toString() == QLatin1String("lensfun") &&
                       !preferences.setValue("lens/source", "other"),
                       "the chosen source is kept, another word is not")) return 1;
            if (!check(shown("installLensfunButton") && shown("installAdobeButton") && !shown("cancelLensfunButton") && !shown("lensSourceMessage"),
                       "both missing sources offer their installation")) return 1;
            QMetaObject::invokeMethod(dialog->findChild<QObject *>("installLensfunButton"), "clicked");
            if (!check(shown("cancelLensfunButton") && shown("lensfunProgress") && !shown("installLensfunButton") &&
                       !dialog->findChild<QObject *>("installAdobeButton")->property("enabled").toBool(), "one installation at a time")) return 1;
            for (int waited = 0; waited < 500 && !lensSources.task().isEmpty(); ++waited) settle(10);
            if (!check(lensSources.lensfunInstalled() && !shown("installLensfunButton") && !shown("cancelLensfunButton") && shown("lensSourceMessage"),
                       "the page follows the installation")) return 1;
        }
        // A shortcut is typed into its field, then works: Ctrl+H hides the histogram.
        {
            tabs->setProperty("currentIndex", 5);
            QCoreApplication::processEvents();
            const std::function<QQuickItem *(QQuickItem *, const QString &)> item =
                [&](QQuickItem *from, const QString &name) -> QQuickItem * {
                if (!from) return nullptr;
                if (from->objectName() == name) return from;
                for (QQuickItem *child : from->childItems())
                    if (QQuickItem *found = item(child, name)) return found;
                return nullptr;
            };
            auto *quick = qobject_cast<QQuickWindow *>(window);
            QQuickItem *field = item(quick ? quick->contentItem() : nullptr, QStringLiteral("shortcut_showHistogram"));
            if (!check(field && preferences.shortcuts().value("showHistogram").toString() == QStringLiteral("F8"),
                       "the histogram command has a shortcut field, F8 by default")) return 1;
            QMetaObject::invokeMethod(field, "clicked");
            QCoreApplication::processEvents();
            QKeyEvent press(QEvent::KeyPress, Qt::Key_H, Qt::ControlModifier, QStringLiteral("h"));
            QKeyEvent release(QEvent::KeyRelease, Qt::Key_H, Qt::ControlModifier, QStringLiteral("h"));
            QCoreApplication::sendEvent(window, &press);
            QCoreApplication::sendEvent(window, &release);
            QCoreApplication::processEvents();
            if (!check(preferences.shortcuts().value("showHistogram").toString() == QStringLiteral("Ctrl+H"),
                       "the combination typed into the field becomes the shortcut")) return 1;
            QMetaObject::invokeMethod(dialog, "close");
            QCoreApplication::processEvents();
            {
                QEventLoop closing;
                QTimer::singleShot(250, &closing, &QEventLoop::quit);
                closing.exec();
            }
            const bool shown = histogram->property("visible").toBool();
            shortcut(Qt::Key_H, Qt::ControlModifier, "h");
            if (!check(histogram->property("visible").toBool() != shown, "the new shortcut toggles the histogram")) return 1;
            shortcut(Qt::Key_H, Qt::ControlModifier, "h");
            QObject *mark = root->findChild<QObject *>(QStringLiteral("showHistogramAction"));
            if (!check(mark && mark->property("checked").toBool() == shown && preferences.resetShortcut("showHistogram") &&
                       preferences.shortcuts().value("showHistogram").toString() == QStringLiteral("F8"),
                       "the Display action follows the panel; Reset gives back IPR's shortcut")) return 1;
            window->requestActivate();
            QMetaObject::invokeMethod(dialog, "open");
            QCoreApplication::processEvents();
        }
        tabs->setProperty("currentIndex", 0);
        {
            auto *neural = dialog->findChild<QObject *>("neuralDenoiseCheckBox");
            auto *strength = dialog->findChild<QObject *>("neuralDenoiseStrength");
            if (!check(neural && !strength && !neural->property("checked").toBool() &&
                       neural->property("text").toString().contains(QStringLiteral("U-Net")),
                       "neural preference is permission only, with no strength")) return 1;
            auto *segmentation = dialog->findChild<QObject *>("segmentationCheckBox");
            auto *segmentationStatus = dialog->findChild<QObject *>("segmentationStatusLabel");
            if (!check(segmentation && !segmentation->property("checked").toBool() && segmentationStatus &&
                       !segmentationStatus->property("visible").toBool(),
                       "object detection is an authorisation, off by default")) return 1;
        }
        QObject *background = dialog->findChild<QObject *>("preference_canvasBackground");
        QObject *infoSize = dialog->findChild<QObject *>("preference_imageInfoFontSize");
        if (!check(infoSize, "preferences must expose information text sizing")) return 1;
        infoSize->setProperty("value", 16);
        QMetaObject::invokeMethod(infoSize, "valueModified");
        if (!check(info->property("informationFontSize").toInt() == 16 &&
                   preferences.layout().value("imageInfoFontSize").toInt() == 16,
                   "changing information text size must immediately update the panel and INI state")) return 1;
        qobject_cast<QQuickItem *>(infoSize)->forceActiveFocus();
        QKeyEvent increasePress(QEvent::KeyPress, Qt::Key_Up, Qt::NoModifier);
        QKeyEvent increaseRelease(QEvent::KeyRelease, Qt::Key_Up, Qt::NoModifier);
        QCoreApplication::sendEvent(window, &increasePress);
        QCoreApplication::sendEvent(window, &increaseRelease);
        if (!check(preferences.layout().value("imageInfoFontSize").toInt() == 17,
                   "the styled spinbox must keep real keyboard stepping connected to preferences")) return 1;
        QObject *sizeInput = infoSize->property("contentItem").value<QObject *>();
        qobject_cast<QQuickItem *>(sizeInput)->forceActiveFocus();
        sizeInput->setProperty("text", "18");
        QKeyEvent acceptPress(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier);
        QKeyEvent acceptRelease(QEvent::KeyRelease, Qt::Key_Return, Qt::NoModifier);
        QCoreApplication::sendEvent(window, &acceptPress);
        QCoreApplication::sendEvent(window, &acceptRelease);
        if (!check(preferences.layout().value("imageInfoFontSize").toInt() == 18,
                   "typed values must remain connected after restyling the spinbox")) return 1;
        preferences.setValue("layout/imageInfoFontSize", 16);
        if (!check(captureReview(window, "preferences-interface"), "interface capture should save")) return 1;
        tabs->setProperty("currentIndex", 1);
        QObject *calibration = dialog->findChild<QObject *>("rawNormalizationToggle");
        if (!check(background && calibration && !calibration->property("enabled").toBool(),
                   "preferences must expose canvas colours and disable calibration without a RAW")) return 1;
        QMetaObject::invokeMethod(background, "activated", Q_ARG(int, 1));
        if (!check(preferences.theme().value("canvas").value<QColor>() == QColor("#777777"),
                   "canvas preference must update the actual persisted theme")) return 1;
        QObject *paletteSelector = dialog->findChild<QObject *>("interfacePaletteSelector");
        if (!check(paletteSelector, "preferences must expose all five interface palettes")) return 1;
        QObject *canvasSurface = root->findChild<QObject *>("imageCanvasBackground");
        if (!check(canvasSurface && background->property("count").toInt() == 6,
                   "photo background choices must include blue and red")) return 1;
        const QStringList starts{"#1b2d45", "#42252e"};
        const QStringList ends{"#111c2b", "#291a20"};
        const QColor originalPanel = preferences.theme().value("panel").value<QColor>();
        for (int index = 0; index < 2; ++index) {
            QMetaObject::invokeMethod(background, "activated", Q_ARG(int, 4 + index));
            if (!check(preferences.theme().value("canvas").value<QColor>() == QColor(starts[index]) &&
                       canvasSurface->property("baseColor").value<QColor>() == QColor(starts[index]) &&
                       canvasSurface->property("endColor").value<QColor>() == QColor(ends[index]) &&
                       preferences.theme().value("panel").value<QColor>() == originalPanel,
                       "coloured photo backgrounds must use the matching interface shades without changing its palette")) return 1;
            preferences.sync();
            UiPreferences readback(path);
            if (!check(readback.theme().value("canvas").value<QColor>() == QColor(starts[index]),
                       "coloured photo backgrounds must persist in the existing INI")) return 1;
        }
        preferences.setValue("theme/canvas", "#777777");
        if (!check(canvasSurface->property("endColor").value<QColor>() == QColor("#777777"),
                   "neutral backgrounds must remain uniform after leaving a coloured gradient")) return 1;
        const QStringList panelColours{"#42252e", "#f4f0e6", "#1c1e21", "#1b2d45", "#2a3039"};
        for (int index = 0; index < panelColours.size(); ++index) {
            QMetaObject::invokeMethod(paletteSelector, "applyPalette", Q_ARG(QVariant, index));
            QCoreApplication::processEvents();
            const QColor expected(panelColours[index]);
            for (const QString &textKey : {QStringLiteral("text"), QStringLiteral("secondaryText")}) {
                const QColor textColour = preferences.theme().value(textKey).value<QColor>();
                if (!check(contrast(textColour, expected) >= 4.5 &&
                           contrast(textColour, expected.darker(110)) >= 4.5,
                           "normal palette text must reach 4.5:1 contrast on panels and fields")) return 1;
            }
            QObject *windowPalette = root->property("palette").value<QObject *>();
            QObject *popupPalette = dialog->property("palette").value<QObject *>();
            QObject *reviewPalette = root->findChild<QObject *>("exportReviewDialog")->property("palette").value<QObject *>();
            if (!check(reviewPalette && reviewPalette->property("window").value<QColor>() == expected &&
                       reviewPalette->property("text").value<QColor>() == preferences.theme().value("text").value<QColor>(),
                       "the export review must follow all five palettes")) return 1;
            QObject *comboSurface = background->property("background").value<QObject *>();
            QObject *spinSurface = infoSize->property("background").value<QObject *>();
            QObject *closeButton = dialog->findChild<QObject *>("closePreferencesButton");
            QObject *closeText = closeButton->property("contentItem").value<QObject *>();
            if (!check(preferences.theme().value("panel").value<QColor>() == expected &&
                       paletteSelector->property("selectedIndex").toInt() == index &&
                       info->property("color").value<QColor>() == expected &&
                       windowPalette && windowPalette->property("windowText").value<QColor>() ==
                           preferences.theme().value("text").value<QColor>() &&
                       preferences.theme().value("canvas").value<QColor>() == QColor("#777777"),
                       "each palette must update panels and text without changing the independent photo canvas")) return 1;
            if (!check(popupPalette && popupPalette->property("window").value<QColor>() == expected &&
                       comboSurface->property("color").value<QColor>() == expected.darker(110) &&
                       spinSurface->property("color").value<QColor>() == expected.darker(110) &&
                       closeText->property("color").value<QColor>() == preferences.theme().value("text").value<QColor>(),
                       "preferences controls and close button must follow every palette, not platform white defaults")) return 1;
            QObject *choices = background->property("popup").value<QObject *>();
            QMetaObject::invokeMethod(choices, "open");
            QCoreApplication::processEvents();
            QObject *choicesSurface = choices->property("background").value<QObject *>();
            if (!check(choices->property("visible").toBool() && choicesSurface &&
                       choicesSurface->property("color").value<QColor>() == expected,
                       "the opened dropdown must follow the selected palette too")) return 1;
            QMetaObject::invokeMethod(choices, "close");
            for (const QString &name : {QStringLiteral("resetAllAdjustmentsButton"),
                                       QStringLiteral("exportDestinationButton"),
                                       QStringLiteral("openImageButton")}) {
                QObject *button = root->findChild<QObject *>(name);
                QObject *buttonSurface = button ? button->property("background").value<QObject *>() : nullptr;
                QObject *buttonText = button ? button->property("contentItem").value<QObject *>() : nullptr;
                if (!check(buttonSurface && buttonText &&
                           buttonSurface->property("color").value<QColor>() == expected.darker(110) &&
                           buttonText->property("color").value<QColor>() == preferences.theme().value("text").value<QColor>(),
                           "reset, export and opening buttons must follow every interface palette")) return 1;
            }
            auto *navigationButton = visualItem(qobject_cast<QQuickWindow *>(window)->contentItem(), "nextImageButton");
            auto *navigationIcon = navigationButton->property("contentItem").value<QQuickItem *>();
            auto *navigationSurface = navigationButton->property("background").value<QQuickItem *>();
            if (!check(navigationIcon->property("strokeColor").value<QColor>() == preferences.theme().value("text").value<QColor>() &&
                       navigationSurface->property("color").value<QColor>() == expected.darker(110),
                       "navigation chevrons and button surfaces must follow every palette")) return 1;
            preferences.sync();
            UiPreferences readback(path);
            if (!check(readback.theme().value("panel").value<QColor>() == expected &&
                       readback.layout().value("imageInfoFontSize").toInt() == 16,
                       "palette and information font size must survive an INI reload")) return 1;
            if ((index == 1 || index == 3) &&
                !check(captureReview(window, QStringLiteral("palette-%1").arg(index)),
                       "optional palette captures should save")) return 1;
        }
        tabs->setProperty("currentIndex", 2);
        editor.setRawNormalizationEnabled(true);
        if (!check(calibration->property("checked").toBool(),
                   "preferences calibration must reflect the current editor state")) return 1;
        editor.setRawNormalizationEnabled(false);
        if (!check(!calibration->property("checked").toBool(),
                   "preferences calibration must follow restored disabled state")) return 1;
        if (!check(captureReview(window, "preferences"), "optional preferences capture should save")) return 1;
        QMetaObject::invokeMethod(dialog, "close");

        QTemporaryDir photos;
        QImage image(8, 8, QImage::Format_RGB32);
        image.fill(QColor("#6688aa"));
        // macOS exposes its temporary directory through /var -> /private/var.
        // The editor selection API returns canonical paths; use the same
        // identity for fixtures instead of accidentally testing that alias.
        const QDir photoDirectory(QFileInfo(photos.path()).canonicalFilePath());
        if (!check(photos.isValid() && !photoDirectory.path().isEmpty(),
                   "navigation fixtures need a valid canonical directory")) return 1;
        const QString first = photoDirectory.filePath("01.png");
        const QString second = photoDirectory.filePath("02.png");
        if (!check(image.save(first) && image.save(second), "navigation fixtures should save")) return 1;
        editor.openImage(QUrl::fromLocalFile(first));
        settleEditor(editor);
        auto *dismissGuide = root->findChild<QQuickItem *>("dismissGettingStartedButton");
        auto *reopenGuide = root->findChild<QObject *>("gettingStartedMenuItem");
        if (!check(guide->isVisible() && dismissGuide && reopenGuide &&
                   !openPhotoButton->isVisible() && !openFolderButton->isVisible(),
                   "the first photo shows the guide and replaces the welcome buttons")) return 1;
        if (!check(captureReview(window, "first-use-photo"), "first photo capture should save")) return 1;
        if (!check(QMetaObject::invokeMethod(dismissGuide, "click") && !guide->isVisible() && preferences.sync(),
                   "dismissing the guide saves the choice")) return 1;
        if (!check(!UiPreferences(preferences.filePath()).value("layout/showGettingStarted").toBool(),
                   "a new preferences instance loads the dismissal")) return 1;
        if (!check(QMetaObject::invokeMethod(reopenGuide, "triggered") && guide->isVisible() &&
                   QMetaObject::invokeMethod(dismissGuide, "click") && !guide->isVisible(),
                   "the Help menu can reopen the guide after dismissal")) return 1;
        editor.setAdjustment(QStringLiteral("brightness"), 1);
        settleEditor(editor);
        shortcut(Qt::Key_R, Qt::ControlModifier | Qt::ShiftModifier, "R");
        auto *resetConfirmation = root->findChild<QObject *>("resetAdjustmentsDialog");
        if (!check(resetConfirmation && resetConfirmation->property("visible").toBool() && editor.adjustmentValue("brightness") == 1,
                   "reset shortcut must ask before changing the current recipe")) return 1;
        if (!check(captureReview(window, "reset-confirmation"), "confirmation capture should save when requested")) return 1;
        if (!check(resetConfirmation->property("contentItem").value<QObject *>()->property("text").toString()
                       .contains(QStringLiteral("Annuler")), "the reset confirmation says that undo takes it back")) return 1;
        QMetaObject::invokeMethod(resetConfirmation, "close");
        QCoreApplication::processEvents();
        shortcut(Qt::Key_R, Qt::ControlModifier | Qt::ShiftModifier, "R");
        QMetaObject::invokeMethod(resetConfirmation, "confirm");
        settleEditor(editor);
        if (!check(editor.adjustmentValue("brightness") == 0, "confirmed reset must update the engine")) return 1;
        if (!check(!root->findChild<QObject *>("pasteAdjustmentsAction")->property("enabled").toBool(),
                   "paste must be unavailable before copying a recipe")) return 1;
        editor.setAdjustment(QStringLiteral("brightness"), .75f);
        settleEditor(editor);
        shortcut(Qt::Key_C, Qt::ControlModifier | Qt::ShiftModifier, "C");
        if (!check(editor.hasCopiedAdjustments(), "copy shortcut must capture current edits")) return 1;
        editor.resetAdjustments();
        settleEditor(editor);
        shortcut(Qt::Key_V, Qt::ControlModifier | Qt::ShiftModifier, "V");
        settleEditor(editor);
        if (!check(editor.adjustmentValue("brightness") == .75,
                   "paste shortcut must restore copied edits")) return 1;
        shortcut(Qt::Key_S, Qt::ControlModifier, "s");
        if (!check(QFileInfo::exists(first + ".ipr"), "save shortcut must persist edits")) return 1;
        editor.resetAdjustments();
        settleEditor(editor);
        auto *exportButton = visualItem(qobject_cast<QQuickWindow *>(window)->contentItem(), "viewportExportButton");
        shortcut(Qt::Key_E, Qt::ControlModifier, "e");
        auto *exportChooser = root->findChild<QObject *>("exportDialog");
        if (!check(exportChooser && exportChooser->property("visible").toBool(),
                   "Ctrl E must open the existing export flow")) return 1;
        QMetaObject::invokeMethod(exportChooser, "close");
        if (!check(exportButton && exportButton->isVisible() &&
                   exportButton->property("action").value<QObject *>() == root->findChild<QObject *>("exportImageAction"),
                   "the toolbar uses the same export action as Ctrl E")) return 1;
        auto *settingsTab = visualItem(qobject_cast<QQuickWindow *>(window)->contentItem(), "panelTabSettings");
        auto *retouchTab = visualItem(qobject_cast<QQuickWindow *>(window)->contentItem(), "panelTabRetouch");
        auto *settingsTabName = settingsTab ? visualItem(settingsTab, "panelTabName") : nullptr;
        auto *retouchTabName = retouchTab ? visualItem(retouchTab, "panelTabName") : nullptr;
        if (!check(settingsTabName && settingsTabName->isVisible() && retouchTabName && !retouchTabName->isVisible() &&
                   QMetaObject::invokeMethod(retouchTab, "click") && retouchTabName->isVisible() &&
                   !settingsTabName->isVisible() && QMetaObject::invokeMethod(settingsTab, "click"),
                   "the visible name follows the active tab")) return 1;
        QCoreApplication::processEvents();
        auto *firstStar = visualItem(qobject_cast<QQuickWindow *>(window)->contentItem(), "imageRatingStar0");
        auto *starGlyph = visualItem(qobject_cast<QQuickWindow *>(window)->contentItem(), "imageRatingGlyph0");
        if (!check(firstStar && starGlyph && firstStar->width() >= 23 &&
                   starGlyph->property("font").value<QFont>().pixelSize() == 18,
                   "rating stars must render at 18 px with a slightly enlarged hit area")) return 1;
        QMetaObject::invokeMethod(firstStar, "clicked");
        if (!check(editor.imageRating() == 1, "enlarged stars must still edit the actual image rating")) return 1;
        QMetaObject::invokeMethod(firstStar, "clicked");
        if (!check(editor.imageRating() == 0, "clicking the current rating must clear it")) return 1;
        QObject *navigation = root->findChild<QObject *>("collapsedFilmstripNavigation");
        if (!check(navigation && navigation->property("currentIndex").toInt() == 0 &&
                   navigation->property("previousName").toString().isEmpty() &&
                   navigation->property("nextName").toString() == "02.png",
                   "collapsed navigation must identify the next actual photo and respect the first boundary")) return 1;
        auto *toggle = root->findChild<QQuickItem *>("filmstripToggleButton");
        if (!check(toggle, "a single filmstrip toggle must exist")) return 1;
        const QPointF expandedTogglePosition = toggle->mapToItem(nullptr, QPointF(0, 0));
        if (!check(toggle->mapToItem(qobject_cast<QQuickItem *>(ribbon), QPointF(0, toggle->height())).y() <= 0,
                   "the filmstrip toggle must sit above the expanded ribbon")) return 1;
        QMetaObject::invokeMethod(toggle, "clicked");
        QCoreApplication::processEvents();
        if (!check(!preferences.layout().value("showFilmstrip").toBool() &&
                   navigation->property("visible").toBool(),
                   "collapsing the ribbon must persist its visibility and expose navigation")) return 1;
        root->findChild<QObject *>("rawDevelopmentSection")->setProperty("expanded", false);
        root->findChild<QObject *>("lightSection")->setProperty("expanded", false);
        root->findChild<QObject *>("colorSection")->setProperty("expanded", true);
        root->findChild<QObject *>("mixerSection")->setProperty("expanded", true);
        root->findChild<QObject *>("curveSection")->setProperty("expanded", true);
        auto *curveView = root->findChild<QObject *>("toneCurveModule");
        if (!check(curveView && listValue(curveView->property("histogram")).size() == 4 &&
                   listValue(curveView->property("histogram")) == editor.histogram(),
                   "tone curve background must follow the same live preview histogram as the fixed histogram")) return 1;
        QVariantList syntheticHistogram;
        for (int channel = 0; channel < 4; ++channel) {
            QVariantList bins;
            for (int bin = 0; bin < 256; ++bin)
                bins.append(std::max(0, 100 - std::abs(bin - 170)));
            syntheticHistogram.append(QVariant::fromValue(bins));
        }
        curveView->setProperty("histogram", syntheticHistogram);
        if (!check(captureReview(window, "tone-curve-histogram"), "optional tone curve capture should save")) return 1;
        if (!check(captureReview(window, "collapsed-filmstrip"), "optional main window capture should save")) return 1;
        auto *overlay = root->findChild<QQuickItem *>("imageStatusOverlay");
        auto *navigationItem = qobject_cast<QQuickItem *>(navigation);
        for (const QString &name : {QStringLiteral("previousImageButton"), QStringLiteral("nextImageButton")}) {
            auto *button = visualItem(qobject_cast<QQuickWindow *>(window)->contentItem(), name);
            auto *icon = button ? button->property("contentItem").value<QQuickItem *>() : nullptr;
            if (!check(button && icon && button->width() == 28 && button->height() == 28 &&
                       icon->width() > 0 && icon->height() > 0 &&
                       icon->mapToItem(button, QPointF(icon->width() / 2, icon->height() / 2)) ==
                           QPointF(button->width() / 2, button->height() / 2),
                       "navigation must use square buttons with geometrically centred vector arrows")) return 1;
        }
        if (!check(navigationItem->parentItem()->objectName() == "imageCanvasBackground" &&
                   navigationItem->x() + navigationItem->width() <= navigationItem->parentItem()->width() - 11.5 &&
                   navigationItem->y() + navigationItem->height() <= navigationItem->parentItem()->height() - 11.5,
                   "navigation must sit inside the image pane, with consistent right and bottom margins")) return 1;
        const QPointF overlayEnd = overlay->mapToItem(nullptr, QPointF(overlay->width(), 0));
        const QPointF navigationStart = navigationItem->mapToItem(nullptr, QPointF(0, 0));
        if (!check(overlayEnd.x() <= navigationStart.x(),
                   "image information must not overlap collapsed navigation arrows")) return 1;
        QMetaObject::invokeMethod(navigation, "navigate", Q_ARG(QVariant, 1));
        settleEditor(editor);
        if (!check(editor.imageDetails().value("name").toString() == "02.png" &&
                   navigation->property("currentIndex").toInt() == 1 &&
                   navigation->property("nextName").toString().isEmpty() &&
                   navigation->property("previousName").toString() == "01.png",
                   "next arrow must open its announced image and stop at the final boundary")) return 1;
        if (!check(listValue(curveView->property("histogram")) == editor.histogram(),
                   "curve backdrop must refresh from the editor when navigating to another photo")) return 1;
        QMetaObject::invokeMethod(navigation, "navigate", Q_ARG(QVariant, -1));
        settleEditor(editor);
        if (!check(editor.imageDetails().value("name").toString() == "01.png",
                   "previous arrow must return to the announced photo")) return 1;
        // The keyboard goes through the folder and rates the open photo.
        shortcut(Qt::Key_Right, Qt::NoModifier, QString());
        settleEditor(editor);
        if (!check(editor.imageDetails().value("name").toString() == "02.png", "Right opens the next photo")) return 1;
        shortcut(Qt::Key_Right, Qt::NoModifier, QString());
        settleEditor(editor);
        if (!check(editor.imageDetails().value("name").toString() == "02.png", "Right stops at the last photo")) return 1;
        shortcut(Qt::Key_Left, Qt::NoModifier, QString());
        settleEditor(editor);
        if (!check(editor.imageDetails().value("name").toString() == "01.png", "Left opens the previous photo")) return 1;
        shortcut(Qt::Key_3, Qt::NoModifier, QStringLiteral("3"));
        if (!check(editor.imageRating() == 3 &&
                   root->findChild<QObject *>("rating3Action")->property("checked").toBool(), "3 gives three stars")) return 1;
        shortcut(Qt::Key_0, Qt::NoModifier, QStringLiteral("0"));
        if (!check(editor.imageRating() == 0, "0 takes the rating away")) return 1;
        {
            // The film strip filter: the ribbon's stars filter, the open photo stays, the arrows
            // go through the photos shown only.
            ImageFilterModel *filter = editor.imageFilter();
            // Made by repeaters: found in the visual tree.
            QQuickItem *content = qobject_cast<QQuickWindow *>(window)->contentItem();
            QObject *threeStars = visualItem(content, "filterStar2");
            QObject *redLabel = visualItem(content, "filterColor_red");
            QObject *clearFilter = root->findChild<QObject *>(QStringLiteral("clearFilterButton"));
            // The ribbon is hidden here: the bar's state stands for its cross.
            QObject *filterBar = root->findChild<QObject *>(QStringLiteral("filmstripFilterBar"));
            QObject *count = root->findChild<QObject *>(QStringLiteral("filmstripCount"));
            if (!check(filter && threeStars && redLabel && clearFilter && filterBar && count && !filter->active(),
                       "the ribbon has its filter")) return 1;
            shortcut(Qt::Key_3, Qt::NoModifier, QStringLiteral("3"));
            shortcut(Qt::Key_Right, Qt::NoModifier, QString());
            settleEditor(editor);
            if (!check(editor.imageDetails().value("name").toString() == "02.png" && editor.imageRating() == 0,
                       "the second photo has no stars")) return 1;
            QMetaObject::invokeMethod(threeStars, "click");
            QCoreApplication::processEvents();
            if (!check(filter->minimumRating() == 3 && filter->count() == 2 &&
                       filterBar->property("active").toBool() &&
                       count->property("text").toString().startsWith(QStringLiteral("2 sur 2")),
                       "the open photo stays shown while it does not match")) return 1;
            shortcut(Qt::Key_Left, Qt::NoModifier, QString());
            settleEditor(editor);
            if (!check(editor.imageDetails().value("name").toString() == "01.png" && filter->count() == 1 &&
                       navigation->property("nextName").toString().isEmpty() &&
                       !root->findChild<QObject *>("nextImageAction")->property("enabled").toBool(),
                       "the photo left leaves the strip, and the arrows skip it")) return 1;
            QMetaObject::invokeMethod(redLabel, "click");
            QCoreApplication::processEvents();
            if (!check(filter->colorLabels() == QStringList({"red"}) && filter->count() == 1,
                       "the open photo stays when a label is asked")) return 1;
            QMetaObject::invokeMethod(visualItem(content, "imageColorLabel_red"), "click");
            QCoreApplication::processEvents();
            if (!check(editor.imageColorLabel() == QStringLiteral("red"), "the info panel stores the label's key")) return 1;
            QMetaObject::invokeMethod(clearFilter, "click");
            QCoreApplication::processEvents();
            if (!check(!filter->active() && filter->count() == 2 && !filterBar->property("active").toBool() &&
                       count->property("text").toString().startsWith(QStringLiteral("2 image")),
                       "clearing the filter shows the folder again")) return 1;
            editor.setImageColorLabel(QString());
            shortcut(Qt::Key_0, Qt::NoModifier, QStringLiteral("0"));
            if (!check(editor.imageRating() == 0 && editor.imageColorLabel().isEmpty(), "the photo is as before")) return 1;
        }
        {
            // A focused slider keeps the arrows and the digits it edits.
            QQuickItem *slider = nullptr;
            for (QQuickItem *candidate : root->findChildren<QQuickItem *>(QStringLiteral("adjustmentSlider")))
                if (!slider && candidate->isVisible()) slider = candidate;
            if (!check(slider != nullptr, "a slider to focus")) return 1;
            slider->forceActiveFocus();
            QCoreApplication::processEvents();
            if (!check(!root->findChild<QObject *>("nextImageAction")->property("enabled").toBool() &&
                       !root->findChild<QObject *>("rating3Action")->property("enabled").toBool(),
                       "a focused slider keeps the arrows and the digits")) return 1;
            qobject_cast<QQuickItem *>(root->findChild<QObject *>("imageViewport"))->forceActiveFocus();
            QCoreApplication::processEvents();
            if (!check(root->findChild<QObject *>("nextImageAction")->property("enabled").toBool(),
                       "the photo keys come back with the focus on the image")) return 1;
        }
        {
            // Help > Open the log folder (#97): offered, aimed at the folder of the log.
            QObject *openLog = root->findChild<QObject *>("openLogFolderAction");
            if (!check(openLog && openLog->property("enabled").toBool() &&
                       openLog->property("folder").toString() == applicationInfo.logFolder().toString(),
                       "the Help menu opens the log folder")) return 1;
        }
        // StandardDialog keeps the buttons inside its margin, away from the frame's edges.
        {
            QObject *update = root->findChild<QObject *>(QStringLiteral("updateDialog"));
            auto *later = root->findChild<QQuickItem *>(QStringLiteral("updateLaterButton"));
            if (!check(update && later, "the update dialog and its button")) return 1;
            QMetaObject::invokeMethod(update, "show", Q_ARG(QVariant, QStringLiteral("result")));
            if (!check(until([&] { return update->property("opened").toBool(); }, 2000), "the update dialog opens"))
                return 1;
            auto *frame = update->property("background").value<QQuickItem *>();
            const int margin = update->property("margin").toInt();
            const QRectF button = frame ? later->mapRectToItem(frame, QRectF(0, 0, later->width(), later->height()))
                                        : QRectF();
            if (!check(frame && margin >= 16 && later->isVisible() &&
                           button.bottom() <= frame->height() - margin + 0.5 &&
                           button.right() <= frame->width() - margin + 0.5,
                       "a dialog's buttons keep the margin from the bottom and right edges")) return 1;
            QMetaObject::invokeMethod(update, "close");
            if (!check(until([&] { return !update->property("visible").toBool(); }, 2000), "it closes")) return 1;
        }
        // About IPR: the version and the licence, the sources and the licence texts.
        QMetaObject::invokeMethod(root->findChild<QObject *>("aboutAction"), "trigger");
        QCoreApplication::processEvents();
        {
            QObject *about = root->findChild<QObject *>("aboutDialog");
            QObject *version = about ? about->findChild<QObject *>("aboutVersion") : nullptr;
            QObject *licence = about ? about->findChild<QObject *>("aboutLicence") : nullptr;
            QObject *licencesButton = about ? about->findChild<QObject *>("aboutLicencesButton") : nullptr;
            if (!check(about && about->property("visible").toBool() && version && licence && licencesButton &&
                       version->property("text").toString().contains(QStringLiteral("1.0.0-test")) &&
                       licence->property("text").toString().contains(QStringLiteral("GNU Affero General Public License")) &&
                       licence->property("text").toString().contains(QStringLiteral("KimntexX")) &&
                       about->property("components").toList().size() >= 10 &&
                       licencesButton->property("enabled").toBool(),
                       "About shows the version, the licence, the components' licences and their texts")) return 1;
            QObject *aboutBar = about->findChild<QObject *>("preferenceScrollBar");
            if (!check(aboutBar && aboutBar->property("width").toDouble() == 6,
                       "About scrolls with the thin bar of the interface")) return 1;
            QMetaObject::invokeMethod(licencesButton, "clicked");
            QCoreApplication::processEvents();
            QObject *reader = root->findChild<QObject *>("licencesDialog");
            QObject *shown = reader ? reader->findChild<QObject *>("licenceText") : nullptr;
            if (!check(reader && reader->property("visible").toBool() && shown &&
                       shown->property("text").toString() == QStringLiteral("Permission is hereby granted, gratuitement."),
                       "the licence reader shows the first installed text")) return 1;
            QObject *readerScroller = reader->findChild<QObject *>("licenceScroller");
            QObject *readerBar = readerScroller ? readerScroller->findChild<QObject *>("preferenceScrollBar") : nullptr;
            if (!check(readerBar && readerBar->property("width").toDouble() == 6,
                       "the licence text scrolls with the thin bar of the interface")) return 1;
            reader->setProperty("current", 1);
            QCoreApplication::processEvents();
            if (!check(shown->property("text").toString() == QStringLiteral("MIT License"), "choosing a file shows its text")) return 1;
            QMetaObject::invokeMethod(reader, "close");
            QMetaObject::invokeMethod(about, "close");
            QCoreApplication::processEvents();
        }
        if (!check(!root->property("footer").value<QObject *>()->property("text").toString().contains(QStringLiteral("Mio")),
                   "the status bar keeps the cache figures for its tooltip")) return 1;
        const QPointF collapsedTogglePosition = toggle->mapToItem(nullptr, QPointF(0, 0));
        if (!check(collapsedTogglePosition.x() == expandedTogglePosition.x() &&
                   collapsedTogglePosition.y() > expandedTogglePosition.y(),
                   "the toggle must remain centred and return to the bottom when the ribbon is hidden")) return 1;
        QMetaObject::invokeMethod(toggle, "clicked");
        if (!check(preferences.layout().value("showFilmstrip").toBool(),
                   "the collapsed tab must restore the ribbon")) return 1;
        for (const QString &handleName : {QStringLiteral("infoResizeHandle"), QStringLiteral("settingsResizeHandle"),
                                          QStringLiteral("filmstripResizeHandle")}) {
            QObject *handle = root->findChild<QObject *>(handleName);
            if (!check(handle, "all three panel resize handles must exist")) return 1;
            const double minimum = handle->property("minimumSize").toDouble();
            const double maximum = handle->property("maximumSize").toDouble();
            QMetaObject::invokeMethod(handle, "resizeTo", Q_ARG(QVariant, maximum + 1000));
            if (!check(handle->property("currentSize").toDouble() == maximum,
                       "panel resizing must clamp at its persisted maximum")) return 1;
            QMetaObject::invokeMethod(handle, "resizeTo", Q_ARG(QVariant, minimum - 1000));
            if (!check(handle->property("currentSize").toDouble() == minimum,
                       "panel resizing must clamp at its persisted minimum")) return 1;
            QMetaObject::invokeMethod(handle, "resizeTo", Q_ARG(QVariant, handle->property("defaultSize")));
        }
        preferences.sync();
        UiPreferences restoredGeometry(path);
        if (!check(restoredGeometry.layout().value("settingsWidth").toInt() == 320 &&
                   restoredGeometry.layout().value("imageInfoWidth").toInt() == 250 &&
                   restoredGeometry.layout().value("filmstripHeight").toInt() == 120,
                   "resized panel geometry must survive a new preferences instance")) return 1;
        QCoreApplication::processEvents();
        auto *firstThumbnail = visualItem(qobject_cast<QQuickWindow *>(window)->contentItem(), "thumbnail_0");
        if (!check(firstThumbnail && firstThumbnail->property("opened").toBool() &&
                   !firstThumbnail->property("batchSelected").toBool(),
                   "the open image and batch selection must be distinct states")) return 1;
        const QUrl firstUrl = firstThumbnail->property("fileUrl").toUrl();
        editor.setImageSelected(firstUrl, true);
        editor.setImageRating(4);
        editor.setImageFlagged(true);
        QCoreApplication::processEvents();
        auto *badges = visualItem(qobject_cast<QQuickWindow *>(window)->contentItem(), "currentPhotoBadges_0");
        if (!check(firstThumbnail->property("opened").toBool() &&
                   firstThumbnail->property("batchSelected").toBool() &&
                   badges && badges->isVisible(),
                   "the current image must retain its open outline while also selected for batch processing")) return 1;
        editor.clearImageSelection();
        const auto rightClick = [&](QQuickItem *item) {
            const QPointF point = item->mapToItem(nullptr, QPointF(item->width() / 2, item->height() / 2));
            for (QEvent::Type type : {QEvent::MouseButtonPress, QEvent::MouseButtonRelease}) {
                QMouseEvent event(type, point, QPointF(window->mapToGlobal(point.toPoint())), Qt::RightButton,
                    type == QEvent::MouseButtonPress ? Qt::RightButton : Qt::NoButton, Qt::NoModifier);
                QCoreApplication::sendEvent(window, &event);
            }
            QEventLoop loop;
            QTimer::singleShot(60, &loop, &QEventLoop::quit);
            loop.exec();
        };
        auto *viewport = root->findChild<QQuickItem *>("imageViewport");
        const double previousZoom = viewport->property("zoomScale").toDouble();
        rightClick(viewport);
        QObject *photoMenu = root->findChild<QObject *>("photoContextMenu");
        if (!check(photoMenu && photoMenu->property("visible").toBool() &&
                   photoMenu->property("currentPhoto").toBool() &&
                   photoMenu->findChild<QObject *>("contextExportImage")->property("enabled").toBool() &&
                   photoMenu->findChild<QObject *>("contextExportImage")->property("shortcutHint").toString() ==
                       preferences.shortcutLabel(preferences.shortcuts().value("export").toString()) &&
                   !photoMenu->findChild<QObject *>("contextDuplicateImage")->property("enabled").toBool() &&
                   viewport->property("zoomScale").toDouble() == previousZoom,
                   "right-clicking the image must open guarded photo actions without zooming")) return 1;
        if (!check(photoMenu->property("width").toDouble() >= 400,
                   "context actions and their shortcut labels must have enough space")) return 1;
        if (!check(captureReview(window, "photo-context-menu"), "context menu capture should save")) return 1;
        QMetaObject::invokeMethod(photoMenu, "close");
        QCoreApplication::processEvents();
        auto *otherThumbnail = visualItem(qobject_cast<QQuickWindow *>(window)->contentItem(), "thumbnail_1");
        const auto controlClick = [&](QQuickItem *item) {
            const QPointF point = item->mapToItem(nullptr, QPointF(item->width() / 2, item->height() / 2));
            for (QEvent::Type type : {QEvent::MouseButtonPress, QEvent::MouseButtonRelease}) {
                QMouseEvent event(type, point, QPointF(window->mapToGlobal(point.toPoint())), Qt::LeftButton,
                    type == QEvent::MouseButtonPress ? Qt::LeftButton : Qt::NoButton, Qt::ControlModifier);
                QCoreApplication::sendEvent(window, &event);
            }
            QCoreApplication::processEvents();
        };
        controlClick(firstThumbnail);
        controlClick(otherThumbnail);
        if (!check(editor.selectedImageCount() == 2 &&
                   firstThumbnail->property("batchSelected").toBool() && otherThumbnail->property("batchSelected").toBool() &&
                   editor.imageDetails().value("name").toString() == "01.png" && !editor.busy(),
                   "Ctrl click must add thumbnails without opening or rendering another image")) return 1;
        controlClick(firstThumbnail);
        if (!check(editor.selectedImageCount() == 1 && !firstThumbnail->property("batchSelected").toBool() &&
                   otherThumbnail->property("batchSelected").toBool(),
                   "a second Ctrl click must deselect only its target")) return 1;
        const QPointF normalPoint = otherThumbnail->mapToItem(nullptr,
            QPointF(otherThumbnail->width() / 2, otherThumbnail->height() / 2));
        for (QEvent::Type type : {QEvent::MouseButtonPress, QEvent::MouseButtonRelease}) {
            QMouseEvent event(type, normalPoint, QPointF(window->mapToGlobal(normalPoint.toPoint())), Qt::LeftButton,
                type == QEvent::MouseButtonPress ? Qt::LeftButton : Qt::NoButton, Qt::NoModifier);
            QCoreApplication::sendEvent(window, &event);
        }
        settleEditor(editor);
        if (!check(editor.imageDetails().value("name").toString() == "02.png" && editor.selectedImageCount() == 1,
                   "normal clicking must still open the target without clearing batch selection")) return 1;
        // Then another image opens: the guarded items of the next menu must not follow their actions.
        rightClick(firstThumbnail);
        QObject *exportSelection = photoMenu->findChild<QObject *>("contextExportSelection");
        QObject *exportTarget = photoMenu->findChild<QObject *>("contextExportTarget");
        if (!check(photoMenu->property("visible").toBool() && exportSelection && exportTarget &&
                   !photoMenu->property("onSelection").toBool() && !exportSelection->property("visible").toBool() &&
                   exportTarget->property("visible").toBool() && exportTarget->property("enabled").toBool(),
                   "right-clicking a thumbnail outside the selection exports that photo alone")) return 1;
        QObject *applySelection = photoMenu->findChild<QObject *>("contextApplySelection");
        if (!check(applySelection && applySelection->property("visible").toBool() &&
                   applySelection->property("enabled").toBool() &&
                   applySelection->property("text").toString().contains("(1)"),
                   "right-clicking a thumbnail must offer to apply the open image's settings to the selection")) return 1;
        QMetaObject::invokeMethod(photoMenu, "close");
        QCoreApplication::processEvents();
        // A thumbnail of the selection: the menu's commands act on the whole selection.
        controlClick(firstThumbnail);
        rightClick(otherThumbnail);
        QObject *addSignature = photoMenu->findChild<QObject *>("contextAddSignature");
        QObject *createCarousel = photoMenu->findChild<QObject *>("contextCreateCarousel");
        QObject *sendSelection = photoMenu->findChild<QObject *>("contextSendSelection");
        QObject *sendPhoto = photoMenu->findChild<QObject *>("contextSendPhoto");
        if (!check(editor.selectedImageCount() == 2 && photoMenu->property("visible").toBool() &&
                   photoMenu->property("onSelection").toBool() &&
                   exportSelection->property("visible").toBool() && exportSelection->property("text").toString().contains("(2)") &&
                   !exportTarget->property("visible").toBool() &&
                   !photoMenu->findChild<QObject *>("contextExportImage")->property("visible").toBool() &&
                   sendSelection && sendSelection->property("visible").toBool() && sendPhoto && !sendPhoto->property("visible").toBool() &&
                   addSignature && addSignature->property("text").toString().contains("(2)") &&
                   createCarousel && createCarousel->property("text").toString().contains("(2)"),
                   "right-clicking a thumbnail of the selection acts on the whole selection")) return 1;
        QMetaObject::invokeMethod(photoMenu, "close");
        QCoreApplication::processEvents();
        // The open image: its commands act on it alone, even with a selection.
        rightClick(viewport);
        if (!check(photoMenu->property("visible").toBool() && !photoMenu->property("onSelection").toBool() &&
                   photoMenu->findChild<QObject *>("contextExportImage")->property("visible").toBool() &&
                   !exportSelection->property("visible").toBool() && !sendSelection->property("visible").toBool() &&
                   sendPhoto->property("visible").toBool() &&
                   !addSignature->property("text").toString().contains("(2)") &&
                   !createCarousel->property("text").toString().contains("(2)"),
                   "right-clicking the open image acts on it alone, even with a selection")) return 1;
        QMetaObject::invokeMethod(photoMenu, "close");
        QCoreApplication::processEvents();
        editor.loadImage(firstUrl);
        settleEditor(editor);
        editor.clearImageSelection();
        rightClick(otherThumbnail);
        if (!check(photoMenu->property("visible").toBool() && !photoMenu->property("currentPhoto").toBool() &&
                   photoMenu->property("targetName").toString() == "02.png" &&
                   !photoMenu->findChild<QObject *>("contextResetAdjustments")->property("enabled").toBool() &&
                   !photoMenu->findChild<QObject *>("contextExportImage")->property("enabled").toBool() &&
                   !photoMenu->findChild<QObject *>("contextExportSelection")->property("visible").toBool() &&
                   photoMenu->findChild<QObject *>("contextExportTarget")->property("visible").toBool() &&
                   !photoMenu->findChild<QObject *>("contextApplySelection")->property("visible").toBool() &&
                   editor.imageDetails().value("name").toString() == "01.png",
                   "another thumbnail's context must not silently open it or mutate the current photo")) return 1;
        QObject *sendTarget = photoMenu->findChild<QObject *>("contextSendPhoto");
        if (!check(sendTarget && sendTarget->property("visible").toBool() && sendTarget->property("enabled").toBool(),
                   "another local thumbnail offers its own drive export")) return 1;
        QMetaObject::invokeMethod(photoMenu, "close");
        QMetaObject::invokeMethod(sendTarget, "triggered");
        QCoreApplication::processEvents();
        QObject *driveDialog = root->findChild<QObject *>("driveExportDialog");
        QObject *drivePicker = driveDialog ? driveDialog->findChild<QObject *>("drivePicker") : nullptr;
        QObject *drivePhotoList = driveDialog ? driveDialog->findChild<QObject *>("drivePhotoList") : nullptr;
        if (!check(driveDialog && driveDialog->property("visible").toBool() && drivePicker && drivePhotoList
                   && drivePicker->property("count").toInt() == 1 && drivePhotoList->property("count").toInt() == 1
                   && destinations.photoNames() == QStringList{QStringLiteral("02.png")}
                   && editor.imageDetails().value("name").toString() == "01.png",
                   "context send opens a preview with the connected drive and the clicked filename")) return 1;
        QMetaObject::invokeMethod(driveDialog, "close");
        QCoreApplication::processEvents();

        // The drives live in Edit > Drives: opening from a drive (not yet offered, always greyed),
        // sending, then the accounts of every drive.
        QObject *drivesMenu = root->findChild<QObject *>("drivesMenu");
        QObject *actions = root->findChild<QObject *>("applicationActions");
        const auto action = [&](const char *name) { return actions->property(name).value<QObject *>(); };
        if (!check(drivesMenu && drivesMenu->property("count").toInt() == 6,
                   "the Drives submenu holds its import, export and accounts entries")) return 1;
        QObject *openFromDrive = action("openFromDriveAction");
        if (!check(openFromDrive && !openFromDrive->property("enabled").toBool() &&
                   openFromDrive->property("text").toString() == QStringLiteral("Ouvrir depuis un drive…"),
                   "opening from a drive is shown, greyed")) return 1;
        QObject *manageDrives = action("manageDrivesAction");
        if (!check(manageDrives && manageDrives->property("enabled").toBool(), "the drives can be managed")) return 1;
        QMetaObject::invokeMethod(manageDrives, "trigger");
        QCoreApplication::processEvents();
        QObject *accountsDialog = root->findChild<QObject *>("exportAccountsDialog");
        if (!check(accountsDialog && accountsDialog->property("visible").toBool(),
                   "managing the drives opens their accounts")) return 1;
        QObject *addDrive = accountsDialog->findChild<QObject *>("addDriveButton");
        QObject *addForm = accountsDialog->findChild<QObject *>("addDriveForm");
        if (!check(addDrive && addForm && addDrive->property("visible").toBool() && !addForm->property("visible").toBool(),
                   "with a drive connected, another one is added with a button")) return 1;
        if (!check(captureReview(window, "drives-dialog"), "drives dialog capture should save")) return 1;
        QMetaObject::invokeMethod(addDrive, "clicked");
        QCoreApplication::processEvents();
        if (!check(addForm->property("visible").toBool() && !addDrive->property("visible").toBool(),
                   "the button opens the form to connect a drive")) return 1;
        if (!check(accountsDialog->findChild<QObject *>("driveAddress")->property("text").toString().isEmpty(),
                   "the form proposes no address")) return 1;
        if (!check(captureReview(window, "drives-dialog-add"), "drive form capture should save")) return 1;
        QMetaObject::invokeMethod(accountsDialog->findChild<QObject *>("cancelAddDrive"), "clicked");
        QCoreApplication::processEvents();
        if (!check(!addForm->property("visible").toBool() && addDrive->property("visible").toBool(),
                   "cancelling closes the form")) return 1;
        if (!check(!openFromDrive->property("enabled").toBool(), "opening from a drive stays greyed")) return 1;
        QMetaObject::invokeMethod(accountsDialog, "close");
        QCoreApplication::processEvents();
        if (!qEnvironmentVariableIsEmpty("IPR_UI_CAPTURE_DIRECTORY")) {
            QObject *editMenu = root->findChild<QObject *>("editMenu");
            editMenu->setProperty("x", 80);
            editMenu->setProperty("y", 30);
            QMetaObject::invokeMethod(editMenu, "open");
            QCoreApplication::processEvents();
            drivesMenu->setProperty("x", 80 + editMenu->property("width").toReal() - 4);
            drivesMenu->setProperty("y", 30 + 8 * 32);
            QMetaObject::invokeMethod(drivesMenu, "open");
            if (!check(captureReview(window, "drives-menu"), "drives menu capture should save")) return 1;
            QMetaObject::invokeMethod(drivesMenu, "close");
            QMetaObject::invokeMethod(editMenu, "close");
            QCoreApplication::processEvents();
        }
        viewport->forceActiveFocus();
        shortcut(Qt::Key_F10, Qt::ShiftModifier, "");
        if (!check(photoMenu->property("visible").toBool() && photoMenu->property("currentPhoto").toBool(),
                   "Shift F10 must expose the same image context menu from the keyboard")) return 1;
        QMetaObject::invokeMethod(photoMenu, "close");
        QCoreApplication::processEvents();
        auto *infoHandle = root->findChild<QQuickItem *>("infoResizeHandle");
        const QPointF handlePoint = infoHandle->mapToItem(nullptr, QPointF(infoHandle->width() / 2, infoHandle->height() / 2));
        const auto sendMouse = [&](QEvent::Type type, QPointF point, Qt::MouseButton button, Qt::MouseButtons buttons) {
            QMouseEvent event(type, point, QPointF(window->mapToGlobal(point.toPoint())), button, buttons, Qt::NoModifier);
            QCoreApplication::sendEvent(window, &event);
            QCoreApplication::processEvents();
        };
        sendMouse(QEvent::MouseButtonPress, handlePoint, Qt::LeftButton, Qt::LeftButton);
        sendMouse(QEvent::MouseMove, handlePoint + QPointF(20, 0), Qt::NoButton, Qt::LeftButton);
        sendMouse(QEvent::MouseButtonRelease, handlePoint + QPointF(20, 0), Qt::LeftButton, Qt::NoButton);
        if (!check(preferences.layout().value("imageInfoWidth").toInt() == 270,
                   "dragging a handle must resize the real panel without coordinate feedback")) return 1;
        window->resize(1000, 650);
        QCoreApplication::processEvents();
        if (!check(captureReview(window, "ergonomics-narrow"), "optional narrow window capture should save")) return 1;
        auto *fileDialog = root->findChild<QObject *>("exportDialog");
        root->findChild<QObject *>("exportFormat")->setProperty("currentIndex", 2);
        QMetaObject::invokeMethod(withProperty(root.data(), "reviewedImageKey"), "prepareExportDialog");
        fileDialog->setProperty("selectedFile", QUrl::fromLocalFile(photos.filePath("review-only.tiff")));
        QMetaObject::invokeMethod(fileDialog, "accepted");
        if (!check(root->findChild<QObject *>("exportReviewDialog")->property("format").toString() == "TIFF",
                   "the actual-window export review must display the selected format")) return 1;
        if (!check(captureReview(window, "export-review"), "optional export review capture should save")) return 1;
        QMetaObject::invokeMethod(root->findChild<QObject *>("exportReviewDialog"), "close");
        if (!check(!QFileInfo::exists(photos.filePath("review-only.tiff")), "review capture must not export a photo")) return 1;
        // Left open, the carousel would keep IPR running once the main window is closed.
        auto *carousel = qobject_cast<QWindow *>(root->findChild<QObject *>(QStringLiteral("carouselWindow")));
        if (!check(carousel != nullptr, "the main window owns the carousel window")) return 1;
        QMetaObject::invokeMethod(carousel, "present");
        if (!check(until([&] { return carousel->isVisible(); }, 2000), "the carousel opens")) return 1;
        window->close();
        if (!check(until([&] { return !carousel->isVisible() && !window->isVisible(); }, 2000),
                   "closing the main window closes the carousel too")) return 1;
    }
    return checkDriveReview(engine) ? 0 : 1;
}
