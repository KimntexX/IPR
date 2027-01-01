#ifndef IPR_APP_INSTALLEDCOMPONENTS_H
#define IPR_APP_INSTALLEDCOMPONENTS_H

#include <QString>
#include <QStringList>

#include <optional>

// What the Windows installer (Qt Installer Framework, #89) put on this computer: the components the
// user chose, which its maintenance tool records in components.xml at the top of the installation,
// and that tool itself, which adds, removes and updates them. A ZIP, a Linux package or a build tree
// has neither.
namespace InstalledComponents {

inline constexpr char Adobe[] = "ipr.profiles.adobe";

// The installation folder: the one that holds bin/.
QString installationFolder(const QString &applicationDirectory);
// The component names recorded in components.xml; nothing when the file is missing or damaged.
std::optional<QStringList> read(const QString &installationFolder);
// The maintenance tool; empty when IPR did not come from the installer.
QString maintenanceTool(const QString &installationFolder);
// How to add a missing component, for the message that says it is missing: with the maintenance
// tool where there is one, otherwise with the Windows installer.
QString addHint(const QString &applicationDirectory);

}

#endif // IPR_APP_INSTALLEDCOMPONENTS_H
