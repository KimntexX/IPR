#include "DisplayColorManager.h"

#include "DisplayColor.h"
#include "UiPreferences.h"

#include <QColorSpace>
#include <QFile>
#include <QGuiApplication>
#include <QScreen>
#include <QUrl>
#include <QWindow>

namespace {

const QString ManagementKey = QStringLiteral("display/colorManagement");
const QString ProfileKey = QStringLiteral("display/profile");

QByteArray readProfile(const QString &path)
{
    QFile file(path);
    constexpr qint64 Limit = 64 * 1024 * 1024;
    if (path.isEmpty() || !file.open(QIODevice::ReadOnly) || file.size() > Limit)
        return {};
    return file.readAll();
}

} // namespace

DisplayColorManager::DisplayColorManager(UiPreferences &preferences, Reader reader, QObject *parent)
    : QObject(parent), m_preferences(preferences),
      m_reader(reader ? std::move(reader) : Reader(&MonitorProfiles::systemProfile)),
      m_profile(DisplayColor::Profile::srgb())
{
    // Every preference change emits the same signal: only these two keys matter here.
    connect(&m_preferences, &UiPreferences::preferencesChanged, this,
            [this, management = m_preferences.value(ManagementKey),
             chosen = m_preferences.value(ProfileKey)]() mutable {
                const QVariant newManagement = m_preferences.value(ManagementKey);
                const QVariant newChosen = m_preferences.value(ProfileKey);
                if (newManagement == management && newChosen == chosen)
                    return;
                management = newManagement;
                chosen = newChosen;
                refresh();
                emit changed();
            });
    if (auto *application = qobject_cast<QGuiApplication *>(QCoreApplication::instance())) {
        // Back to the front: the profile may have changed in the system's settings.
        connect(application, &QGuiApplication::applicationStateChanged, this, [this](Qt::ApplicationState state) {
            if (state == Qt::ApplicationActive)
                refresh();
        });
        connect(application, &QGuiApplication::screenAdded, this, &DisplayColorManager::refresh);
        connect(application, &QGuiApplication::screenRemoved, this, &DisplayColorManager::refresh);
    }
    refresh();
}

DisplayColorManager::~DisplayColorManager() = default;

void DisplayColorManager::attach(QWindow *window)
{
    if (m_window)
        disconnect(m_window, nullptr, this, nullptr);
    m_window = window;
    if (m_window)
        connect(m_window, &QWindow::screenChanged, this, &DisplayColorManager::refresh);
    refresh();
}

QScreen *DisplayColorManager::currentScreen() const
{
    QScreen *screen = m_window ? m_window->screen() : nullptr;
    return screen ? screen : QGuiApplication::primaryScreen();
}

QString DisplayColorManager::chosenProfile() const
{
    return m_preferences.value(ProfileKey).toString();
}

QString DisplayColorManager::activeProfile() const
{
    return m_profile ? m_profile->description() : QStringLiteral("sRGB");
}

void DisplayColorManager::refresh()
{
    listScreens();
    const auto srgb = DisplayColor::Profile::srgb();
    if (!m_preferences.value(ManagementKey).toBool()) {
        m_profileBytes.clear();
        use(srgb, tr("Gestion des couleurs de l’écran désactivée : l’aperçu est en sRGB."));
        return;
    }
    const QString chosen = m_preferences.value(ProfileKey).toString();
    QByteArray bytes;
    if (!chosen.isEmpty()) {
        bytes = readProfile(chosen);
        if (bytes.isEmpty()) {
            m_profileBytes.clear();
            use(srgb, tr("Le profil choisi est introuvable ou illisible : %1. L’aperçu est en sRGB.").arg(chosen));
            return;
        }
    } else {
        const MonitorProfiles::SystemProfile system = m_reader(currentScreen());
        if (system.management == MonitorProfiles::Management::System) {
            m_profileBytes.clear();
            use(srgb, tr("Le système convertit déjà les couleurs pour cet écran (HDR ou gestion automatique des couleurs) : IPR lui envoie du sRGB."));
            return;
        }
        if (system.icc.isEmpty()) {
            m_profileBytes.clear();
            use(srgb, tr("Aucun profil ICC n’est associé à cet écran : l’aperçu est en sRGB."));
            return;
        }
        bytes = system.icc;
    }
    const QString origin = chosen.isEmpty() ? tr("Profil de l’écran détecté.") : tr("Profil choisi dans les préférences.");
    if (bytes == m_profileBytes && m_profile) {
        use(m_profile, origin);
        return;
    }
    QString error;
    const auto profile = DisplayColor::Profile::fromIcc(bytes, &error);
    if (!profile) {
        m_profileBytes.clear();
        use(srgb, tr("%1 L’aperçu est en sRGB.").arg(error));
        return;
    }
    m_profileBytes = bytes;
    use(profile, origin);
}

void DisplayColorManager::use(std::shared_ptr<const DisplayColor::Profile> profile, const QString &status)
{
    const bool profileChanged = !m_profile || !profile || m_profile->identity() != profile->identity();
    const bool statusChanged = status != m_status;
    m_profile = std::move(profile);
    m_status = status;
    if (profileChanged)
        emit this->profileChanged(m_profile);
    if (profileChanged || statusChanged)
        emit changed();
}

void DisplayColorManager::listScreens()
{
    QVariantList screens;
    const QScreen *current = currentScreen();
    for (QScreen *screen : QGuiApplication::screens()) {
        if (!screen)
            continue;
        const MonitorProfiles::SystemProfile system = m_reader(screen);
        QString profile;
        if (system.management == MonitorProfiles::Management::System) {
            profile = tr("Géré par le système");
        } else if (system.icc.isEmpty()) {
            profile = tr("Aucun profil");
        } else {
            const QColorSpace space = QColorSpace::fromIccProfile(system.icc);
            profile = !space.isValid() ? tr("Profil illisible")
                    : space.description().isEmpty() ? tr("Profil sans nom") : space.description();
        }
        const QString model = screen->model().trimmed();
        screens.append(QVariantMap{
            {QStringLiteral("name"), model.isEmpty() ? screen->name() : QStringLiteral("%1 (%2)").arg(model, screen->name())},
            {QStringLiteral("profile"), profile},
            {QStringLiteral("origin"), system.origin},
            {QStringLiteral("current"), screen == current}});
    }
    if (screens != m_screens) {
        m_screens = screens;
        emit changed();
    }
}

QString DisplayColorManager::chooseFile(const QUrl &file)
{
    const QString path = file.isLocalFile() ? file.toLocalFile() : file.toString();
    const QByteArray bytes = readProfile(path);
    if (bytes.isEmpty())
        return tr("Fichier introuvable ou illisible.");
    QString error;
    const auto profile = DisplayColor::Profile::fromIcc(bytes, &error);
    if (!profile)
        return error;
    if (!m_preferences.setValue(ProfileKey, path))
        return tr("Les préférences ne peuvent pas être enregistrées.");
    return tr("Profil : %1").arg(profile->description());
}
