#include "InstalledComponents.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QXmlStreamReader>

namespace InstalledComponents {
namespace {

// components.xml lists a few hundred entries at most.
constexpr qint64 LargestRecord = 4 * 1024 * 1024;

}

QString installationFolder(const QString &applicationDirectory)
{
    if (applicationDirectory.isEmpty())
        return {};
    QDir folder(applicationDirectory);
    return folder.cdUp() ? folder.absolutePath() : QString();
}

std::optional<QStringList> read(const QString &installationFolder)
{
    if (installationFolder.isEmpty())
        return std::nullopt;
    QFile file(QDir(installationFolder).filePath(QStringLiteral("components.xml")));
    if (!file.open(QIODevice::ReadOnly) || file.size() > LargestRecord)
        return std::nullopt;
    QXmlStreamReader xml(&file);
    QStringList names;
    int depth = 0;
    bool inPackage = false;
    while (!xml.atEnd()) {
        xml.readNext();
        if (xml.isStartElement()) {
            ++depth;
            if (depth == 2 && xml.name() == QLatin1String("Package")) {
                inPackage = true;
            } else if (inPackage && depth == 3 && xml.name() == QLatin1String("Name")) {
                names.append(xml.readElementText().trimmed());
                --depth;   // readElementText stops on the end of the element
            }
        } else if (xml.isEndElement()) {
            if (depth == 2)
                inPackage = false;
            --depth;
        }
    }
    if (xml.hasError())
        return std::nullopt;
    names.removeAll(QString());
    names.removeDuplicates();
    return names;
}

QString maintenanceTool(const QString &installationFolder)
{
    if (installationFolder.isEmpty())
        return {};
#ifdef Q_OS_WIN
    const QString name = QStringLiteral("maintenancetool.exe");
#else
    const QString name = QStringLiteral("maintenancetool");
#endif
    const QFileInfo tool(QDir(installationFolder).filePath(name));
    return tool.isFile() && tool.isExecutable() ? tool.absoluteFilePath() : QString();
}

QString addHint(const QString &applicationDirectory)
{
    return maintenanceTool(installationFolder(applicationDirectory)).isEmpty()
        ? QCoreApplication::translate("InstalledComponents",
                                      "Il est livré avec l’installateur Windows d’IPR.")
        : QCoreApplication::translate("InstalledComponents",
                                      "Ajoutez-le avec Aide > Composants et mises à jour.");
}

}
