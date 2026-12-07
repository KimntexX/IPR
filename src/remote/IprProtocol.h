#ifndef IPR_REMOTE_IPRPROTOCOL_H
#define IPR_REMOTE_IPRPROTOCOL_H

#include <QJsonObject>
#include <QList>
#include <QUrl>
#include <QUuid>

#include <optional>

namespace IprProtocol {

struct Session {
    qint64 userId;
    QString userName;
    qsizetype pageMax;
    qint64 uploadMaxBytes;
    int requestsPerMinute;
    QStringList scopes;
    QStringList uploadTypes;
};

struct Folder {
    QUuid id;
    QString name;
    QString owner;
    bool canUpload;
};

struct File {
    QUrl url;
    QString name;
};

struct Photo {
    qint64 id;
    QString name;
    std::optional<File> original;
    std::optional<File> thumbnail;
};

struct Page {
    QList<Photo> photos;
    QUrl next;
};

QUrl safeUrl(const QUrl &base, const QString &value);
QUrl folderPhotos(const QUrl &base, const QUuid &id, qsizetype pageSize);
std::optional<Session> readSession(const QJsonObject &object);
std::optional<QList<Folder>> readFolders(const QJsonObject &object);
std::optional<Page> readPage(const QJsonObject &object, const QUrl &base, const QUuid &folder);
QString errorCode(const QJsonObject &object);
QString message(const QString &code);

} // namespace IprProtocol

#endif // IPR_REMOTE_IPRPROTOCOL_H
