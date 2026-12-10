#include "RemoteService.h"

#include <QCryptographicHash>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>

namespace {

QUrl baseUrl(const QString &address, bool allowLoopback = false)
{
    QUrl url(address.trimmed(), QUrl::StrictMode);
    const bool https = url.scheme() == QStringLiteral("https");
    const bool loopback = allowLoopback && url.scheme() == QStringLiteral("http")
        && url.host() == QStringLiteral("127.0.0.1");
    if (!url.isValid() || (!https && !loopback) || url.host().isEmpty()
        || url.authority().contains(u'@') || url.hasQuery() || url.hasFragment()) {
        return {};
    }
    if (https && url.port() == 443)
        url.setPort(-1);
    url = url.adjusted(QUrl::NormalizePathSegments);
    auto path = url.path();
    if (path.isEmpty() || path == QStringLiteral("/"))
        path = QStringLiteral("/api/v1/");
    if (!path.endsWith(u'/'))
        path.append(u'/');
    url.setPath(path);
    return url;
}

} // namespace

namespace RemoteService {

QString protocolName(Protocol protocol)
{
    switch (protocol) {
    case Protocol::IprV1: return QStringLiteral("ipr-v1");
    }
    return {};
}

QString authName(Auth auth)
{
    switch (auth) {
    case Auth::Token: return QStringLiteral("token");
    }
    return {};
}

namespace {

std::optional<Protocol> protocolNamed(const QString &name)
{
    for (const Protocol protocol : {Protocol::IprV1})
        if (protocolName(protocol) == name) return protocol;
    return std::nullopt;
}

std::optional<Auth> authNamed(const QString &name)
{
    for (const Auth auth : {Auth::Token})
        if (authName(auth) == name) return auth;
    return std::nullopt;
}

} // namespace

std::optional<Definition> parse(const QByteArray &json)
{
    const auto object = QJsonDocument::fromJson(json).object();
    const auto id = object.value(QStringLiteral("id")).toString();
    const auto name = object.value(QStringLiteral("name")).toString().trimmed();
    const auto base = baseUrl(object.value(QStringLiteral("base_url")).toString());
    static const QRegularExpression idPattern(QStringLiteral("\\A[a-z][a-z0-9-]{0,62}\\z"));
    const auto protocol = protocolNamed(object.value(QStringLiteral("protocol")).toString());
    const auto auth = authNamed(object.value(QStringLiteral("auth")).toString());
    if (!idPattern.match(id).hasMatch() || name.isEmpty() || name.size() > 100 || base.isEmpty()
        || !protocol || !auth) {
        return std::nullopt;
    }
    return Definition{id, name, base, *protocol, *auth};
}

std::optional<Definition> fromAddress(const QString &address)
{
    const auto base = baseUrl(address);
    if (base.isEmpty())
        return std::nullopt;
    if (base == QUrl(QStringLiteral("https://drive-photo.fr/api/v1/")))
        return Definition{QStringLiteral("drive-photo"), QStringLiteral("drive-photo"), base};
    const auto digest = QCryptographicHash::hash(base.toEncoded(), QCryptographicHash::Sha256);
    return Definition{QStringLiteral("server-") + QString::fromLatin1(digest.toHex().left(40)),
                      base.host(), base};
}

std::optional<Definition> loopbackForTests(const QString &address)
{
    const auto base = baseUrl(address, true);
    if (base.scheme() != QStringLiteral("http"))
        return std::nullopt;
    return Definition{QStringLiteral("loopback"), QStringLiteral("Loopback"), base};
}

bool validToken(const QString &token)
{
    static const QRegularExpression pattern(QStringLiteral("\\Adpa_[A-Za-z0-9_-]{43}\\z"));
    return pattern.match(token).hasMatch();
}

QString accountKey(const Definition &service, qint64 user)
{
    const auto origin = QCryptographicHash::hash(service.base.toEncoded(), QCryptographicHash::Sha256);
    return service.id + u'/' + QString::fromLatin1(origin.toHex()) + u'/' + QString::number(user);
}

} // namespace RemoteService
