#ifndef IPR_REMOTE_REMOTESERVICE_H
#define IPR_REMOTE_REMOTESERVICE_H

#include <QUrl>

#include <optional>

namespace RemoteService {

struct Definition {
    QString id;
    QString name;
    QUrl base;
};

std::optional<Definition> parse(const QByteArray &json);
std::optional<Definition> fromAddress(const QString &address);
std::optional<Definition> loopbackForTests(const QString &address);
bool validToken(const QString &token);
QString accountKey(const Definition &service, qint64 user);

} // namespace RemoteService

#endif // IPR_REMOTE_REMOTESERVICE_H
