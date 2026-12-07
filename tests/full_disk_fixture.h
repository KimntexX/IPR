#ifndef IPR_TESTS_FULL_DISK_FIXTURE_H
#define IPR_TESTS_FULL_DISK_FIXTURE_H

#include <QDir>
#include <QFile>
#include <QString>
#include <QStringList>

// The next file a running job writes in its scratch folder fails, as on a full disk. On Linux the
// file is /dev/full: it opens and every write gets the real "no space left". Elsewhere the name is
// taken by a folder, and the file does not open. False when the job has no scratch folder yet.
inline bool fillDiskAt(const QString &scratchRoot, const QString &fileName)
{
    const QStringList jobs = QDir(scratchRoot).entryList({QStringLiteral("ipr-*")}, QDir::Dirs | QDir::NoDotAndDotDot);
    if (jobs.size() != 1)
        return false;
    const QString path = QDir(QDir(scratchRoot).filePath(jobs.front())).filePath(fileName);
#ifdef Q_OS_LINUX
    return QFile::link(QStringLiteral("/dev/full"), path);
#else
    return QDir().mkpath(path);
#endif
}

#endif // IPR_TESTS_FULL_DISK_FIXTURE_H
