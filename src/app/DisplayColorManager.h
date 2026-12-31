#ifndef IPR_APP_DISPLAYCOLORMANAGER_H
#define IPR_APP_DISPLAYCOLORMANAGER_H

#include "MonitorProfiles.h"

#include <QByteArray>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QUrl>
#include <QVariantList>

#include <functional>
#include <memory>

class QScreen;
class QWindow;
class UiPreferences;
namespace DisplayColor { class Profile; }

// The monitor profile the screen images follow (#94): the system's profile of the monitor that
// shows the main window, or the ICC file chosen in the preferences, or sRGB when colour management
// is off, the profile is missing or unreadable, or the system converts sRGB itself. Read again
// when the window moves to another monitor and when the application comes back to the front
// (after a profile change in the system's settings).
class DisplayColorManager final : public QObject
{
    Q_OBJECT
    // The profile in use, as the user knows it ("DELL U2720Q", "sRGB").
    Q_PROPERTY(QString activeProfile READ activeProfile NOTIFY changed)
    // Why that one: detected, chosen, or the reason for sRGB.
    Q_PROPERTY(QString status READ status NOTIFY changed)
    // Each monitor: {name, profile, origin, current}, for the preferences.
    Q_PROPERTY(QVariantList screens READ screens NOTIFY changed)
    // The ICC file chosen in the preferences; empty: the system's profiles.
    Q_PROPERTY(QString chosenProfile READ chosenProfile NOTIFY changed)

public:
    using Reader = std::function<MonitorProfiles::SystemProfile(QScreen *)>;

    // reader: the system's profile of a monitor (tests give their own).
    explicit DisplayColorManager(UiPreferences &preferences, Reader reader = {}, QObject *parent = nullptr);
    ~DisplayColorManager() override;

    // Follows this window's monitor.
    void attach(QWindow *window);
    std::shared_ptr<const DisplayColor::Profile> profile() const { return m_profile; }
    QString activeProfile() const;
    QString status() const { return m_status; }
    QVariantList screens() const { return m_screens; }
    QString chosenProfile() const;

    // Uses an ICC file instead of the system's profiles when it can serve a monitor. Returns what
    // to tell the user: the profile's name, or why the file is refused (the preference unchanged).
    Q_INVOKABLE QString chooseFile(const QUrl &file);

public slots:
    void refresh();

signals:
    void changed();
    // The profile changed: the screen images must be rendered again.
    void profileChanged(std::shared_ptr<const DisplayColor::Profile> profile);

private:
    QScreen *currentScreen() const;
    void use(std::shared_ptr<const DisplayColor::Profile> profile, const QString &status);
    void listScreens();

    UiPreferences &m_preferences;
    Reader m_reader;
    QPointer<QWindow> m_window;
    std::shared_ptr<const DisplayColor::Profile> m_profile;
    QByteArray m_profileBytes;   // the ICC the profile was built from, not rebuilt while unchanged
    QString m_status;
    QVariantList m_screens;
};

#endif // IPR_APP_DISPLAYCOLORMANAGER_H
