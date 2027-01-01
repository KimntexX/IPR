#include "LensfunDatabase.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMutex>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QTemporaryDir>

#include <algorithm>

namespace LensfunDatabase {
namespace {

constexpr qint64 LargestRelease = 64 * 1024 * 1024;
const QString CompleteMark = QStringLiteral("LENSFUN.txt");   // written last: credit, licence and commit

struct Folder
{
    QMutex lock;
    QString forTests;
};

Folder &folder()
{
    static Folder value;
    return value;
}

// A file's name is put in a path and in an address: letters, digits, dots and dashes only.
bool plainName(const QString &name)
{
    static const QRegularExpression pattern(QStringLiteral("^[A-Za-z0-9][A-Za-z0-9._-]*\\.xml$"));
    return pattern.match(name).hasMatch();
}

bool hexadecimal(const QString &text, int length)
{
    static const QRegularExpression pattern(QStringLiteral("^[0-9a-f]+$"));
    return text.size() == length && pattern.match(text).hasMatch();
}

} // namespace

Release parse(const QByteArray &json)
{
    const QJsonObject root = QJsonDocument::fromJson(json).object();
    Release release;
    release.commit = root.value(QStringLiteral("commit")).toString();
    release.date = root.value(QStringLiteral("date")).toString();
    release.url = root.value(QStringLiteral("url")).toString();
    release.licence = root.value(QStringLiteral("licence")).toString();
    release.licenceUrl = root.value(QStringLiteral("licence_url")).toString();
    release.credit = root.value(QStringLiteral("credit")).toString();
    if (root.value(QStringLiteral("schema")).toInt() != 1 || !hexadecimal(release.commit, 40) ||
        !release.url.startsWith(QStringLiteral("https://")) || !release.url.contains(release.commit) ||
        release.url.count(QStringLiteral("%1")) != 1 || release.licence.isEmpty() || release.credit.isEmpty())
        return {};
    for (const QJsonValue &value : root.value(QStringLiteral("files")).toArray()) {
        const QJsonObject entry = value.toObject();
        const File file{entry.value(QStringLiteral("name")).toString(), entry.value(QStringLiteral("bytes")).toInteger(-1),
                        entry.value(QStringLiteral("sha256")).toString()};
        const bool known = std::any_of(release.files.begin(), release.files.end(), [&](const File &f) { return f.name == file.name; });
        if (!plainName(file.name) || known || file.bytes <= 0 || file.bytes > LargestFile || !hexadecimal(file.sha256, 64))
            return {};
        release.bytes += file.bytes;
        release.files.push_back(file);
    }
    return release.bytes <= LargestRelease ? release : Release{};
}

const Release &release()
{
    static const Release offered = [] {
        QFile file(QStringLiteral(":/config/lensfun-database.json"));
        return file.open(QIODevice::ReadOnly) ? parse(file.readAll()) : Release{};
    }();
    return offered;
}

QString root()
{
    {
        QMutexLocker locker(&folder().lock);
        if (!folder().forTests.isEmpty())
            return folder().forTests;
    }
    const QString chosen = qEnvironmentVariable("IPR_LENSFUN_DIR");
    if (!chosen.isEmpty())
        return chosen;
    const QString data = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    return data.isEmpty() ? QString() : QDir(data).filePath(QStringLiteral("lensfun"));
}

void setRootForTests(const QString &path)
{
    QMutexLocker locker(&folder().lock);
    folder().forTests = path;
}

QString installed()
{
    const QString place = root();
    if (place.isEmpty())
        return shipped(QCoreApplication::applicationDirPath());
    const QDir databases(place);
    const auto complete = [&](const QString &commit) {
        return QFile::exists(QDir(databases.filePath(commit)).filePath(CompleteMark));
    };
    if (release().valid() && complete(release().commit))
        return databases.filePath(release().commit);
    for (const QFileInfo &other : databases.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Time))
        if (hexadecimal(other.fileName(), 40) && complete(other.fileName()))
            return other.absoluteFilePath();
    return shipped(QCoreApplication::applicationDirPath());
}

QString shipped(const QString &applicationDirectory)
{
    if (applicationDirectory.isEmpty() || !release().valid())
        return {};
    const QDir folder(QDir(applicationDirectory).filePath(QStringLiteral("lensfun/") + release().commit));
    return folder.entryList({QStringLiteral("*.xml")}, QDir::Files).isEmpty() ? QString() : folder.absolutePath();
}

bool installedWithIpr()
{
    const QString folder = installed();
    return !folder.isEmpty() && folder == shipped(QCoreApplication::applicationDirPath());
}

QString profileFolder()
{
    const QString place = root();
    return place.isEmpty() ? QString() : QDir(place).filePath(QStringLiteral("profiles"));
}

QString installedCommit()
{
    const QString path = installed();
    return path.isEmpty() ? QString() : QDir(path).dirName();
}

bool matches(const File &file, const QByteArray &bytes)
{
    return bytes.size() == file.bytes &&
           QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex()) == file.sha256;
}

bool install(const Release &release, const std::vector<QByteArray> &contents, QString *error)
{
    const auto fail = [error](const QString &reason) {
        if (error) *error = reason;
        return false;
    };
    const QString place = root();
    if (!release.valid() || contents.size() != release.files.size())
        return fail(QCoreApplication::translate("LensfunDatabase", "Le téléchargement de Lensfun est incomplet. Recommencez."));
    for (size_t i = 0; i < contents.size(); ++i)
        if (!matches(release.files[i], contents[i]))
            return fail(QCoreApplication::translate("LensfunDatabase", "Un fichier de Lensfun est abîmé ou n’est pas celui attendu. Recommencez."));
    const QString refused = QCoreApplication::translate("LensfunDatabase", "IPR ne peut pas écrire la base Lensfun. Vérifiez l’espace libre et les droits du dossier.");
    if (place.isEmpty() || !QDir().mkpath(place))
        return fail(refused);
    // Beside its final place, then renamed: a full disk or a crash leaves no half database.
    QTemporaryDir staged(QDir(place).filePath(QStringLiteral("incoming-XXXXXX")));
    if (!staged.isValid())
        return fail(refused);
    const auto write = [&](const QString &name, const QByteArray &bytes) {
        QFile file(staged.filePath(name));
        return file.open(QIODevice::WriteOnly | QIODevice::NewOnly) && file.write(bytes) == bytes.size() && file.flush();
    };
    for (size_t i = 0; i < contents.size(); ++i)
        if (!write(release.files[i].name, contents[i]))
            return fail(refused);
    const QString mark = QStringLiteral("Lensfun lens database, commit %1 (%2)\n%3\n%4\n%5\n")
                             .arg(release.commit, release.date, release.credit, release.licence, release.licenceUrl);
    if (!write(CompleteMark, mark.toUtf8()))
        return fail(refused);
    const QString target = QDir(place).filePath(release.commit);
    // The one in place serves until the new one is: it only steps aside, and comes back if that fails.
    const QString aside = target + QStringLiteral(".old");
    QDir(aside).removeRecursively();
    const bool replaced = QFileInfo::exists(target);
    if (replaced && !QDir().rename(target, aside))
        return fail(refused);
    if (!QDir().rename(staged.path(), target)) {
        if (replaced) QDir().rename(aside, target);
        return fail(refused);
    }
    staged.setAutoRemove(false);
    QDir(aside).removeRecursively();
    // The former releases have served.
    for (const QFileInfo &other : QDir(place).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot))
        if (other.fileName() != release.commit && hexadecimal(other.fileName(), 40))
            QDir(other.absoluteFilePath()).removeRecursively();
    return true;
}

} // namespace LensfunDatabase
