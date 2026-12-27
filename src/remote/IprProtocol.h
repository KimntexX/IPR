#ifndef IPR_REMOTE_IPRPROTOCOL_H
#define IPR_REMOTE_IPRPROTOCOL_H

#include "ExportDestination.h"

#include <QJsonObject>
#include <QList>
#include <QUrl>
#include <QUuid>

#include <optional>

namespace IprProtocol {

using Session = ExportDestination::Account;
using Folder = ExportDestination::Folder;

QUrl safeUrl(const QUrl &base, const QString &value);
QUrl folderPictures(const QUrl &base, const QUuid &id);
std::optional<Session> readSession(const QJsonObject &object);
std::optional<QList<Folder>> readFolders(const QJsonObject &object, const QUrl &base);
std::optional<qint64> readCreatedPicture(const QJsonObject &object, const QUuid &folder);
QString errorCode(const QJsonObject &object);
QString message(const QString &code);

} // namespace IprProtocol

#endif // IPR_REMOTE_IPRPROTOCOL_H
