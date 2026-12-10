#include "IprProtocol.h"

#include <QCoreApplication>
#include <QJsonArray>
#include <QSet>

#include <limits>

namespace {

qint64 positive(const QJsonValue &value)
{
    const auto number = value.toInteger();
    return number > 0 ? number : 0;
}

std::optional<QStringList> strings(const QJsonValue &value)
{
    if (!value.isArray())
        return std::nullopt;
    QStringList result;
    for (const auto &entry : value.toArray()) {
        if (!entry.isString())
            return std::nullopt;
        result.append(entry.toString());
    }
    return result;
}

QUrl sameOrigin(const QUrl &base, const QString &value)
{
    if (value.isEmpty())
        return {};
    const QUrl link(value, QUrl::StrictMode);
    if (!link.isValid())
        return {};
    const auto url = base.resolved(link).adjusted(QUrl::NormalizePathSegments);
    const int port = base.scheme() == QStringLiteral("https") ? 443 : 80;
    if (url.scheme() != base.scheme() || url.host() != base.host()
        || url.port(port) != base.port(port) || url.authority().contains(u'@')
        || url.hasFragment()) {
        return {};
    }
    return url;
}

} // namespace

namespace IprProtocol {

QUrl safeUrl(const QUrl &base, const QString &value)
{
    const auto url = sameOrigin(base, value);
    return url.path().startsWith(base.path()) ? url : QUrl{};
}

QUrl folderPictures(const QUrl &base, const QUuid &id)
{
    return base.resolved(QUrl(QStringLiteral("folders/") + id.toString(QUuid::WithoutBraces)
                              + QStringLiteral("/pictures/")));
}

std::optional<Session> readSession(const QJsonObject &object)
{
    const auto user = object.value(QStringLiteral("user")).toObject();
    const auto token = object.value(QStringLiteral("token")).toObject();
    const auto limits = object.value(QStringLiteral("limits")).toObject();
    const auto id = positive(user.value(QStringLiteral("id")));
    const auto name = user.value(QStringLiteral("name")).toString();
    const auto scopes = strings(token.value(QStringLiteral("scopes")));
    const auto types = strings(limits.value(QStringLiteral("upload_types")));
    const auto pageMax = positive(limits.value(QStringLiteral("page_max")));
    const auto uploadMax = positive(limits.value(QStringLiteral("upload_max_bytes")));
    const auto rate = positive(limits.value(QStringLiteral("requests_per_minute")));
    if (object.value(QStringLiteral("api_version")).toInteger() != 1
        || !id || name.isEmpty() || !scopes || !types || !pageMax || pageMax > 500
        || !uploadMax || !rate || rate > std::numeric_limits<int>::max()) {
        return std::nullopt;
    }
    return Session{id, name, qsizetype(pageMax), uploadMax, int(rate), *scopes, *types};
}

std::optional<QList<Folder>> readFolders(const QJsonObject &object, const QUrl &base)
{
    const auto value = object.value(QStringLiteral("folders"));
    if (!value.isArray())
        return std::nullopt;
    QList<Folder> folders;
    QSet<QUuid> seen;
    for (const auto &value : value.toArray()) {
        const auto row = value.toObject();
        const QUuid id(row.value(QStringLiteral("id")).toString());
        const auto name = row.value(QStringLiteral("name")).toString();
        const auto owner = row.value(QStringLiteral("owner")).toObject().value(QStringLiteral("name")).toString();
        const auto canUpload = row.value(QStringLiteral("can_upload"));
        if (id.isNull() || name.isEmpty() || !canUpload.isBool() || seen.contains(id))
            return std::nullopt;
        seen.insert(id);
        folders.append({id.toString(QUuid::WithoutBraces), name, owner, canUpload.toBool(),
                        sameOrigin(base, row.value(QStringLiteral("web_url")).toString())});
    }
    return folders;
}

std::optional<qint64> readCreatedPicture(const QJsonObject &object, const QUuid &folder)
{
    const auto picture = object.value(QStringLiteral("picture")).toObject();
    const auto id = positive(picture.value(QStringLiteral("id")));
    if (!id || QUuid(picture.value(QStringLiteral("folder")).toString()) != folder)
        return std::nullopt;
    return id;
}

QString errorCode(const QJsonObject &object)
{
    return object.value(QStringLiteral("error")).toObject().value(QStringLiteral("code")).toString();
}

QString message(const QString &code)
{
    if (code == QStringLiteral("invalid_token"))
        return QCoreApplication::translate("IprProtocol", "Jeton refusé. Remplacez-le dans les préférences d’envoi.");
    if (code == QStringLiteral("password_change_required"))
        return QCoreApplication::translate("IprProtocol", "Changez votre mot de passe sur le site avant de réessayer.");
    if (code == QStringLiteral("insufficient_scope"))
        return QCoreApplication::translate("IprProtocol", "Ce jeton n’autorise pas l’envoi. Activez le droit d’envoi sur le site.");
    if (code == QStringLiteral("folder_forbidden"))
        return QCoreApplication::translate("IprProtocol", "Ce compte ne peut pas envoyer de photos dans ce dossier.");
    if (code == QStringLiteral("folder_not_found"))
        return QCoreApplication::translate("IprProtocol", "Ce dossier n’est plus disponible.");
    if (code == QStringLiteral("picture_not_found"))
        return QCoreApplication::translate("IprProtocol", "Cette photo n’est plus disponible.");
    if (code == QStringLiteral("file_not_found") || code == QStringLiteral("file_missing"))
        return QCoreApplication::translate("IprProtocol", "Ce fichier n’est pas disponible sur le serveur.");
    if (code == QStringLiteral("invalid_page"))
        return QCoreApplication::translate("IprProtocol", "Le serveur a refusé la page demandée.");
    if (code == QStringLiteral("method_not_allowed"))
        return QCoreApplication::translate("IprProtocol", "Le serveur n’autorise pas cette action.");
    if (code == QStringLiteral("checksum_mismatch"))
        return QCoreApplication::translate("IprProtocol", "L’empreinte du fichier ne correspond pas.");
    if (code == QStringLiteral("file_too_large"))
        return QCoreApplication::translate("IprProtocol", "Le fichier dépasse la taille maximale du serveur.");
    if (code == QStringLiteral("unsupported_type"))
        return QCoreApplication::translate("IprProtocol", "Le serveur n’accepte pas ce format de fichier.");
    if (code == QStringLiteral("invalid_image"))
        return QCoreApplication::translate("IprProtocol", "Le serveur n’a pas reconnu l’image.");
    if (code == QStringLiteral("rate_limited"))
        return QCoreApplication::translate("IprProtocol", "Trop de requêtes. Patientez avant de réessayer.");
    if (code == QStringLiteral("timeout"))
        return QCoreApplication::translate("IprProtocol", "Le serveur a mis trop de temps à répondre.");
    if (code == QStringLiteral("network"))
        return QCoreApplication::translate("IprProtocol", "Le serveur est injoignable. Vérifiez la connexion.");
    if (code == QStringLiteral("delivery_uncertain"))
        return QCoreApplication::translate("IprProtocol", "Envoi non confirmé. Vérifiez le dossier sur le site avant de réessayer.");
    if (code == QStringLiteral("server"))
        return QCoreApplication::translate("IprProtocol", "Le serveur rencontre un problème. Réessayez plus tard.");
    if (code == QStringLiteral("version"))
        return QCoreApplication::translate("IprProtocol", "Ce serveur ne propose pas l’API IPR v1.");
    return QCoreApplication::translate("IprProtocol", "La réponse du serveur est incompatible avec l’API IPR v1.");
}

} // namespace IprProtocol
