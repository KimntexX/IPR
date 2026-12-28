#ifndef IPR_APP_MONITORPROFILES_H
#define IPR_APP_MONITORPROFILES_H

#include <QByteArray>
#include <QString>

class QScreen;

// What the system says of a monitor's colours (#94), read from its colour management:
// Windows (the profile of the monitor's display device), macOS (ColorSync) and Linux (colord).
namespace MonitorProfiles {

enum class Management
{
    Application,   // the application converts for the monitor: `icc` is its profile, if any
    System,        // the system already converts sRGB for the monitor (Windows HDR or automatic
                   // colour management): the application gives it sRGB
};

struct SystemProfile
{
    Management management = Management::Application;
    QByteArray icc;   // empty: no profile assigned, or it cannot be read
    QString origin;   // where it was read from (a file path or the system's name for it), for the user
};

// The profile the system assigns to the screen. Never null: without one, an empty `icc`.
SystemProfile systemProfile(QScreen *screen);

} // namespace MonitorProfiles

#endif // IPR_APP_MONITORPROFILES_H
