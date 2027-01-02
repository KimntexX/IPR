#include <QFile>
#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QTemporaryDir>
#include <QStandardPaths>
#include <QTimer>
#include <QWindow>

#include "ApplicationInfo.h"
#include "ApplicationLog.h"
#include "DisplayColorManager.h"
#include "ExportDestinations.h"
#include "IprVersion.h"
#include "imageeditor.h"
#include "imageprovider.h"
#include "Language.h"
#include "LensSource.h"
#include "LensSourceService.h"
#include "NoiseQualificationService.h"
#include "GradingWheelProvider.h"
#include "SegmentationModel.h"
#include "SignatureLibrary.h"
#include "PresetLibrary.h"
#include "ThumbnailProvider.h"
#include "UiPreferences.h"
#include "UpdateCheck.h"

int main(int argc, char *argv[])
{
    QGuiApplication app(argc, argv);
    QCoreApplication::setOrganizationName(QStringLiteral("IPR"));
    QCoreApplication::setApplicationName(QStringLiteral("IPR"));
    QCoreApplication::setApplicationVersion(QStringLiteral(IPR_VERSION_LABEL));
    const bool smokeTest = app.arguments().contains(QStringLiteral("--smoke-test"));
    QTemporaryDir smokePreferences;
    if (smokeTest && !smokePreferences.isValid()) return 2;
    // The log file (#97), first so that it receives the messages of everything after it, and is
    // closed last. A folder that cannot be written leaves it off without stopping IPR.
    LogFile log(smokeTest ? smokePreferences.filePath(QStringLiteral("logs")) : ApplicationLog::defaultFolder());
    log.install();
    const bool logging = log.open(QStringLiteral(IPR_VERSION_LABEL ", commit " IPR_SOURCE_COMMIT));
    UiPreferences uiPreferences(smokeTest ? smokePreferences.filePath("ipr-ui.ini") : QString{});
    QObject::connect(&app, &QCoreApplication::aboutToQuit,
                     &uiPreferences, &UiPreferences::sync);

    // Declared before the engine: the interface lets go of it before it waits for its task.
    NoiseQualificationService noiseQualification;
    // Before the editor: the first photo opened already follows the preference.
    const auto applyLensPreferences = [&uiPreferences] {
        LensSource::setPreferred(LensSource::fromName(uiPreferences.value(QStringLiteral("lens/source")).toString()));
    };
    QObject::connect(&uiPreferences, &UiPreferences::preferencesChanged, &app, applyLensPreferences);
    applyLensPreferences();
    LensSourceService lensSources;
    // The update check (#36) and the Windows installer's maintenance tool (#89). The smoke test
    // neither asks nor reads the network.
    if (smokeTest)
        uiPreferences.setValue(QStringLiteral("updates/asked"), true);
    UpdateService updateService(uiPreferences, QCoreApplication::applicationDirPath(),
                                QStringLiteral(IPR_VERSION_LABEL));
    // Declared before the engine, so that it outlives the interface that reads it.
    ApplicationInfoObject applicationInfo(QCoreApplication::applicationDirPath(), logging ? log.folder() : QString{});
    // The user's signatures (Édition > Signatures…), declared before the engine as well.
    SignatureLibrary signatures(smokeTest ? smokePreferences.filePath(QStringLiteral("signatures.json"))
        : QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation) + QStringLiteral("/signatures.json"));
    // The development presets (#50): IPR's and the user's, declared before the engine as well.
    PresetLibrary presets(smokeTest ? smokePreferences.filePath(QStringLiteral("presets")) : PresetLibrary::defaultFolder());
    QQmlApplicationEngine engine;
    auto *imageProvider = new ImageProvider;
    auto *thumbnailProvider = new ThumbnailProvider;
    engine.addImageProvider(QLatin1String("editor"), imageProvider);
    engine.addImageProvider(QLatin1String("thumbnail"), thumbnailProvider);
    engine.addImageProvider(QLatin1String("gradingwheel"), new GradingWheelProvider);

    // Declared before the editor: it outlives the editor's refinement tasks.
    SegmentationService segmentationService;
    ImageEditor imageEditor(imageProvider, thumbnailProvider);
    imageEditor.setPresetLibrary(&presets);
    // The monitor's profile (#94): the preview, the zoom and the thumbnails follow it.
    DisplayColorManager displayColor(uiPreferences);
    QObject::connect(&displayColor, &DisplayColorManager::profileChanged, &imageEditor,
                     [&imageEditor](std::shared_ptr<const DisplayColor::Profile> profile) {
                         imageEditor.setDisplayProfile(std::move(profile));
                     });
    imageEditor.setDisplayProfile(displayColor.profile());
    const auto applyNeuralPreferences = [&] {
        imageEditor.setNeuralDenoisePreferences(
            uiPreferences.value(QStringLiteral("neural/enabled")).toBool(),
            uiPreferences.value(QStringLiteral("neural/modelPath")).toString());
    };
    QObject::connect(&uiPreferences, &UiPreferences::preferencesChanged,
                     &imageEditor, applyNeuralPreferences);
    applyNeuralPreferences();
    // Object detection (B5): authorisation and optional development model folder.
    imageEditor.setSegmentationService(&segmentationService);
    const auto applySegmentationPreferences = [&] {
        segmentationService.configure(
            uiPreferences.value(QStringLiteral("segmentation/enabled")).toBool(),
            uiPreferences.value(QStringLiteral("segmentation/modelDir")).toString());
    };
    QObject::connect(&uiPreferences, &UiPreferences::preferencesChanged,
                     &segmentationService, applySegmentationPreferences);
    applySegmentationPreferences();
    const auto accountSettings = smokeTest ? smokePreferences.filePath(QStringLiteral("remote.ini"))
        : QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation) + QStringLiteral("/remote.ini");
    ExportDestinations exportDestinations(imageEditor, accountSettings);
    // The one chosen for every export reaches the editor at once.
    const auto applyAutomaticSignature = [&] { imageEditor.setAutomaticSignature(signatures.automaticStyle()); };
    QObject::connect(&signatures, &SignatureLibrary::automaticStyleChanged, &imageEditor, applyAutomaticSignature);
    applyAutomaticSignature();
    engine.rootContext()->setContextProperty("exportDestinations", &exportDestinations);
    engine.rootContext()->setContextProperty("signatureLibrary", &signatures);
    engine.rootContext()->setContextProperty("presetLibrary", &presets);
    engine.rootContext()->setContextProperty("imageEditor", &imageEditor);
    engine.rootContext()->setContextProperty("segmentationService", &segmentationService);
    engine.rootContext()->setContextProperty("uiPreferences", &uiPreferences);
    engine.rootContext()->setContextProperty("appInfo", &applicationInfo);
    engine.rootContext()->setContextProperty("noiseQualification", &noiseQualification);
    engine.rootContext()->setContextProperty("lensSources", &lensSources);
    engine.rootContext()->setContextProperty("updateService", &updateService);
    engine.rootContext()->setContextProperty("displayColor", &displayColor);

    // The interface language: the preference, or the system's (P5). A change applies at once.
    LanguageSwitcher language;
    const auto applyLanguage = [&] {
        language.apply(Language::resolve(uiPreferences.value(QStringLiteral("interface/language")).toString(),
                                         QLocale::system().uiLanguages()),
                       &engine);
    };
    QObject::connect(&uiPreferences, &UiPreferences::preferencesChanged, &language, applyLanguage);
    applyLanguage();

    const QUrl url(QStringLiteral("qrc:/IPR/Main.qml"));
    QObject::connect(
        &engine,
        &QQmlApplicationEngine::objectCreationFailed,
        &app,
        []() { QCoreApplication::exit(-1); },
        Qt::QueuedConnection);
    engine.load(url);
    if (!engine.rootObjects().isEmpty())
        displayColor.attach(qobject_cast<QWindow *>(engine.rootObjects().constFirst()));
    if (smokeTest) {
        if (engine.rootObjects().isEmpty()) return 3;
        // Both translations are built into the application.
        for (const char *name : {":/i18n/ipr_en.qm", ":/i18n/ipr_fr.qm"})
            if (!QFile::exists(QString::fromLatin1(name))) return 4;
        // The log is written.
        if (!logging || !QFile::exists(ApplicationLog::currentFile(log.folder()))) return 5;
        QTimer::singleShot(1000, &app, [] { QCoreApplication::exit(0); });
    }

    const int result = app.exec();
    // Destroy QML bindings while their context objects and providers still live.
    // Otherwise Qt 6.4 evaluates bindings against a destroyed ImageEditor.
    qDeleteAll(engine.rootObjects());
    return result;
}
