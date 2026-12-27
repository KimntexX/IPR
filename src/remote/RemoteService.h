#ifndef IPR_REMOTE_REMOTESERVICE_H
#define IPR_REMOTE_REMOTESERVICE_H

#include <QUrl>

#include <optional>

namespace RemoteService {

// How IPR talks to a drive. A new drive (WebDAV, OneDrive, Dropbox...) adds its protocol here,
// its ExportDestination::Client, and its name in the service files.
enum class Protocol {
    IprV1,   // "ipr-v1": the IPR send protocol (docs/architecture/protocole-ipr-v1.md)
};
// How the account proves who it is. OAuth would join here for the drives that ask for it.
enum class Auth {
    Token,   // "token": a personal token made on the drive's website
};

struct Definition {
    QString id;
    QString name;
    QUrl base;
    Protocol protocol = Protocol::IprV1;
    Auth auth = Auth::Token;
};

QString protocolName(Protocol protocol);
QString authName(Auth auth);
// Null for a service file that is not valid, or whose protocol or authentication IPR lacks.
std::optional<Definition> parse(const QByteArray &json);
std::optional<Definition> fromAddress(const QString &address);
std::optional<Definition> loopbackForTests(const QString &address);
bool validToken(const QString &token);
QString accountKey(const Definition &service, qint64 user);

} // namespace RemoteService

#endif // IPR_REMOTE_REMOTESERVICE_H
