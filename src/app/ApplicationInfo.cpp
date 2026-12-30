#include "ApplicationInfo.h"

#include <QCoreApplication>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QStringDecoder>
#include <QtGlobal>

#include <algorithm>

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

QStringList licenceFiles(const QString &folder)
{
    if (folder.isEmpty() || !QFileInfo(folder).isDir())
        return {};
    const QDir root(folder);
    QStringList files;
    QDirIterator it(folder, QDir::Files | QDir::Readable, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        const QFileInfo file(it.next());
        const QString suffix = file.suffix().toLower();
        if (suffix.isEmpty() || suffix == QLatin1String("txt") || suffix == QLatin1String("md"))
            files.append(root.relativeFilePath(file.filePath()));
    }
    std::sort(files.begin(), files.end(), [](const QString &a, const QString &b) {
        return a.compare(b, Qt::CaseInsensitive) < 0;
    });
    return files;
}

std::optional<QString> licenceText(const QString &folder, const QString &relativePath)
{
    if (folder.isEmpty() || relativePath.isEmpty() || QDir::isAbsolutePath(relativePath))
        return std::nullopt;
    const QString root = QFileInfo(folder).canonicalFilePath();
    const QFileInfo file(QDir(root).filePath(relativePath));
    const QString path = file.canonicalFilePath();
    if (root.isEmpty() || path.isEmpty() || !path.startsWith(root + QLatin1Char('/')) || !file.isFile() ||
        file.size() > LargestLicenceBytes)
        return std::nullopt;
    QFile input(path);
    if (!input.open(QIODevice::ReadOnly))
        return std::nullopt;
    const QByteArray bytes = input.readAll();
    // Most notices are UTF-8; an older one in Latin-1 still reads.
    QStringDecoder utf8(QStringDecoder::Utf8);
    QString text = utf8.decode(bytes);
    if (utf8.hasError())
        text = QString::fromLatin1(bytes);
    return text;
}

QUrl reportPage(const QString &language)
{
    const QString page = language.startsWith(QLatin1String("fr")) ? QStringLiteral("fr/signaler/")
                                                                  : QStringLiteral("en/report/");
    return QUrl(QString::fromLatin1(SiteUrl) + page);
}

}

ApplicationInfoObject::ApplicationInfoObject(const QString &applicationDirectory, const QString &logFolder,
                                             QObject *parent)
    : QObject(parent)
    , m_version(QCoreApplication::applicationVersion())
    , m_qtVersion(QString::fromLatin1(qVersion()))
    , m_licencesFolder(ApplicationInfo::licencesFolder(applicationDirectory))
    , m_licenceFiles(ApplicationInfo::licenceFiles(m_licencesFolder))
    , m_logFolder(logFolder.isEmpty() ? QUrl() : QUrl::fromLocalFile(logFolder))
{
}

QString ApplicationInfoObject::licenceText(const QString &relativePath) const
{
    return ApplicationInfo::licenceText(m_licencesFolder, relativePath).value_or(QString());
}
