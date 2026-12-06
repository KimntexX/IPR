#include "ApplicationInfo.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QtGlobal>

namespace ApplicationInfo {

QString licencesFolder(const QString &applicationDirectory)
{
    if (applicationDirectory.isEmpty())
        return {};
    const QDir program(applicationDirectory);
    for (const QString &relative : {QStringLiteral("../share/IPR/licenses"), QStringLiteral("../Resources/licenses")}) {
        const QFileInfo folder(program.filePath(relative));
        if (folder.isDir())
            return folder.canonicalFilePath();
    }
    return {};
}

}

ApplicationInfoObject::ApplicationInfoObject(const QString &applicationDirectory, QObject *parent)
    : QObject(parent)
    , m_version(QCoreApplication::applicationVersion())
    , m_qtVersion(QString::fromLatin1(qVersion()))
{
    const QString folder = ApplicationInfo::licencesFolder(applicationDirectory);
    if (!folder.isEmpty())
        m_licencesUrl = QUrl::fromLocalFile(folder);
}
