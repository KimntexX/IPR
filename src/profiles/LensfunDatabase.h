#ifndef IPR_PROFILES_LENSFUNDATABASE_H
#define IPR_PROFILES_LENSFUNDATABASE_H

#include <QByteArray>
#include <QString>

#include <vector>

// The Lensfun files on this computer: the list IPR knows (config/lensfun-database.json, pinned by
// scripts/pin_lensfun.py), the folder they go to and whether they are there. Their bytes are checked
// when they are downloaded; an installed copy is complete or absent, never half written.
namespace LensfunDatabase {

constexpr qint64 LargestFile = 8 * 1024 * 1024;

struct File
{
    QString name;
    qint64 bytes = 0;
    QString sha256;
};

struct Release
{
    QString commit, date;       // of the Lensfun repository
    QString url;                // %1 is the file's name
    QString licence, licenceUrl, credit;
    qint64 bytes = 0;
    std::vector<File> files;

    bool valid() const { return !files.empty(); }
};

// The release this IPR offers; invalid when its list is damaged.
Release parse(const QByteArray &json);
const Release &release();

// Where the databases are kept: the application's data folder, or IPR_LENSFUN_DIR.
QString root();
void setRootForTests(const QString &folder);
// The folder of the installed release; empty when it is not there. An older one that a former
// IPR installed serves until the new one is downloaded. Without one, the files the Windows
// installer put beside IPR serve: only the brands chosen there (#89).
QString installed();
// The files the installer put beside the program, in lensfun/<commit> next to it; empty without
// one of them. They are this IPR's release, whole or in part.
QString shipped(const QString &applicationDirectory);
// Whether the installed release is the installer's, which may hold only some brands.
bool installedWithIpr();
// The commit of the installed release, empty without one.
QString installedCommit();

// Where the profiles taken from the databases are kept; they stay when a database is replaced,
// for the photos that use them.
QString profileFolder();

// Writes the files of a release, already checked, as one new folder; false leaves nothing.
// contents: one entry per file of the release, in its order.
bool install(const Release &release, const std::vector<QByteArray> &contents, QString *error = nullptr);
// Whether these bytes are the file's.
bool matches(const File &file, const QByteArray &bytes);

} // namespace LensfunDatabase

#endif // IPR_PROFILES_LENSFUNDATABASE_H
