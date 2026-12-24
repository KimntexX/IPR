// iprUiCaptures <build folder of appIPR> <scenario.qml> <output folder> [language]
//
// Screenshots of the real interface, for the website and the manuals. The scenario is a QML item
// which receives the application window (`app`) and the functions of `capture`: it opens photos,
// shows panels, then takes the pictures. Preferences, accounts and signatures live in a temporary
// folder: nothing of the user's is read, shown or changed. Give it copies of the photos.
#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QImage>
#include <QQmlApplicationEngine>
#include <QQmlComponent>
#include <QQmlContext>
#include <QQuickItem>
#include <QQuickWindow>
#include <QTemporaryDir>
#include <QTimer>
#include <QTranslator>

#include <iostream>
#include <memory>

#include "ApplicationInfo.h"
#include "ExportDestinations.h"
#include "GradingWheelProvider.h"
#include "LensSourceService.h"
#include "NoiseQualificationService.h"
#include "SegmentationModel.h"
#include "SignatureLibrary.h"
#include "ThumbnailProvider.h"
#include "UiPreferences.h"
#include "imageeditor.h"
#include "imageprovider.h"

class Capture : public QObject
{
    Q_OBJECT
public:
    Capture(QQuickWindow *window, const QDir &output) : m_window(window), m_output(output) {}

    Q_INVOKABLE QObject *find(const QString &name) const
    {
        return m_window->findChild<QObject *>(name);
    }
    // The visible window that holds the interface, or the one of a separate dialog.
    Q_INVOKABLE void take(const QString &name, QObject *window = nullptr)
    {
        auto *source = window ? qobject_cast<QQuickWindow *>(window) : m_window;
        const QImage image = source ? source->grabWindow() : QImage();
        if (image.isNull() || !image.save(m_output.filePath(name + QStringLiteral(".png")))) {
            std::cerr << "capture failed: " << qPrintable(name) << '\n';
            m_failed = true;
            return;
        }
        std::cout << qPrintable(name) << ' ' << image.width() << 'x' << image.height() << std::endl;
    }
    Q_INVOKABLE void log(const QString &text) const { std::cout << qPrintable(text) << std::endl; }
    Q_INVOKABLE void finish(bool success = true) { QCoreApplication::exit(success && !m_failed ? 0 : 1); }

private:
    QQuickWindow *m_window;
    QDir m_output;
    bool m_failed = false;
};

namespace {

// The QML module of appIPR, as files: its qmldir sends to the resources of appIPR, absent here.
bool copyModule(const QDir &from, const QDir &to)
{
    if (!to.mkpath(QStringLiteral("."))) return false;
    for (const auto &name : from.entryList({QStringLiteral("*.qml")}, QDir::Files))
        if (!QFile::copy(from.filePath(name), to.filePath(name))) return false;
    QFile source(from.filePath(QStringLiteral("qmldir"))), target(to.filePath(QStringLiteral("qmldir")));
    if (!source.open(QIODevice::ReadOnly) || !target.open(QIODevice::WriteOnly)) return false;
    while (!source.atEnd()) {
        const QByteArray line = source.readLine();
        if (!line.startsWith("prefer ")) target.write(line);
    }
    return true;
}

} // namespace

int main(int argc, char *argv[])
{
    QGuiApplication app(argc, argv);
    const QStringList arguments = app.arguments();
    if (arguments.size() < 4 || !QDir().mkpath(arguments[3])) {
        std::cerr << "usage: iprUiCaptures <build folder of appIPR> <scenario.qml> <output folder> [fr|en]\n";
        return 2;
    }
    const QDir module(arguments[1]);
    QTemporaryDir profile;
    if (!profile.isValid() || !copyModule(QDir(module.filePath(QStringLiteral("IPR"))),
                                          QDir(profile.filePath(QStringLiteral("qml/IPR"))))) return 2;
    UiPreferences preferences(profile.filePath(QStringLiteral("ipr-ui.ini")));

    const QString language = arguments.value(4, QStringLiteral("fr"));
    QTranslator translator;
    if (!translator.load(module.filePath(QStringLiteral("ipr_%1.qm").arg(language)))) return 2;
    app.installTranslator(&translator);
    QLocale::setDefault(QLocale(language));

    NoiseQualificationService noiseQualification;
    LensSourceService lensSources;
    ApplicationInfoObject applicationInfo(QCoreApplication::applicationDirPath());
    SignatureLibrary signatures(profile.filePath(QStringLiteral("signatures.json")));
    QQmlApplicationEngine engine;
    auto *imageProvider = new ImageProvider;
    auto *thumbnailProvider = new ThumbnailProvider;
    engine.addImageProvider(QLatin1String("editor"), imageProvider);
    engine.addImageProvider(QLatin1String("thumbnail"), thumbnailProvider);
    engine.addImageProvider(QLatin1String("gradingwheel"), new GradingWheelProvider);
    SegmentationService segmentation;
    ImageEditor editor(imageProvider, thumbnailProvider);
    editor.setNeuralDenoisePreferences(true);
    editor.setSegmentationService(&segmentation);
    segmentation.configure(true, {});
    ExportDestinations destinations(editor, profile.filePath(QStringLiteral("remote.ini")));
    QQmlContext *context = engine.rootContext();
    context->setContextProperty("exportDestinations", &destinations);
    context->setContextProperty("signatureLibrary", &signatures);
    context->setContextProperty("imageEditor", &editor);
    context->setContextProperty("segmentationService", &segmentation);
    context->setContextProperty("uiPreferences", &preferences);
    context->setContextProperty("appInfo", &applicationInfo);
    context->setContextProperty("noiseQualification", &noiseQualification);
    context->setContextProperty("lensSources", &lensSources);

    engine.addImportPath(profile.filePath(QStringLiteral("qml")));
    engine.loadFromModule("IPR", "Main");
    auto *window = engine.rootObjects().isEmpty() ? nullptr
                                                  : qobject_cast<QQuickWindow *>(engine.rootObjects().first());
    if (!window) return 3;
    Capture capture(window, QDir(arguments[3]));
    context->setContextProperty("capture", &capture);
    context->setContextProperty("app", window);

    QQmlComponent component(&engine, QUrl::fromLocalFile(QFileInfo(arguments[2]).absoluteFilePath()));
    std::unique_ptr<QObject> scenario(component.create());
    auto *item = qobject_cast<QQuickItem *>(scenario.get());
    if (!item) {
        std::cerr << qPrintable(component.errorString());
        return 3;
    }
    item->setParentItem(window->contentItem());
    QTimer::singleShot(600000, &app, [] { QCoreApplication::exit(4); });

    const int result = app.exec();
    scenario.reset();
    qDeleteAll(engine.rootObjects());
    return result;
}

#include "ui_captures.moc"
