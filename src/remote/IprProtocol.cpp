#include "IprProtocol.h"

#include <QCoreApplication>
#include <QJsonArray>
#include <QSet>
#include <QUrlQuery>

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

std::optional<IprProtocol::File> readFile(const QJsonValue &value, const QUrl &base)
{
    const auto object = value.toObject();
    const auto url = IprProtocol::safeUrl(base, object.value(QStringLiteral("url")).toString());
    const auto name = object.value(QStringLiteral("name")).toString();
    if (url.isEmpty() || name.trimmed().isEmpty())
        return std::nullopt;
    return IprProtocol::File{url, name};
}

} // namespace

namespace IprProtocol {

QUrl safeUrl(const QUrl &base, const QString &value)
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
        || url.hasFragment() || !url.path().startsWith(base.path())) {
        return {};
    }
    return url;
}

QUrl folderPhotos(const QUrl &base, const QUuid &id, qsizetype pageSize)
{
    QUrl url = base.resolved(QUrl(QStringLiteral("folders/") + id.toString(QUuid::WithoutBraces)
                                 + QStringLiteral("/pictures/")));
    QUrlQuery query;
    query.addQueryItem(QStringLiteral("limit"), QString::number(pageSize));
    query.addQueryItem(QStringLiteral("offset"), QStringLiteral("0"));
    url.setQuery(query);
    return url;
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

std::optional<QList<Folder>> readFolders(const QJsonObject &object)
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
        folders.append({id, name, owner, canUpload.toBool()});
    }
    return folders;
}

std::optional<Page> readPage(const QJsonObject &object, const QUrl &base, const QUuid &folder)
{
    const auto pictures = object.value(QStringLiteral("pictures"));
    const auto next = object.value(QStringLiteral("next"));
    if (!pictures.isArray() || !(next.isNull() || next.isString()))
        return std::nullopt;
    Page page;
    if (next.isString()) {
        page.next = safeUrl(base, next.toString());
        const auto endpoint = folderPhotos(base, folder, 1);
        if (page.next.isEmpty() || page.next.path() != endpoint.path())
            return std::nullopt;
    }
    QSet<qint64> seen;
    for (const auto &value : pictures.toArray()) {
        const auto row = value.toObject();
        const auto photoId = positive(row.value(QStringLiteral("id")));
        const auto name = row.value(QStringLiteral("name")).toString();
        const auto files = row.value(QStringLiteral("files"));
        if (!photoId || name.isEmpty() || !files.isObject() || seen.contains(photoId)
            || QUuid(row.value(QStringLiteral("folder")).toString()) != folder) {
            return std::nullopt;
        }
        seen.insert(photoId);
        const auto entries = files.toObject();
        const auto original = readFile(entries.value(QStringLiteral("original")), base);
        const auto thumbnail = readFile(entries.value(QStringLiteral("thumbnail")), base);
        for (const auto &kind : {QStringLiteral("original"), QStringLiteral("jpeg"),
                                 QStringLiteral("display"), QStringLiteral("thumbnail")}) {
            if (entries.contains(kind) && !readFile(entries.value(kind), base))
                return std::nullopt;
        }
        page.photos.append({photoId, name, original, thumbnail});
    }
    return page;
}

QString errorCode(const QJsonObject &object)
{
    return object.value(QStringLiteral("error")).toObject().value(QStringLiteral("code")).toString();
}

QString message(const QString &code)
{
    if (code == QStringLiteral("invalid_token"))
        return QCoreApplication::translate("IprProtocol", "Jeton refusé. Remplacez-le depuis Sources.");
    if (code == QStringLiteral("password_change_required"))
        return QCoreApplication::translate("IprProtocol", "Changez votre mot de passe sur le site avant de réessayer.");
    if (code == QStringLiteral("insufficient_scope"))
        return QCoreApplication::translate("IprProtocol", "Ce jeton ne donne pas accès à cette action.");
    if (code == QStringLiteral("folder_forbidden"))
        return QCoreApplication::translate("IprProtocol", "Ce compte ne peut pas accéder à ce dossier.");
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
    if (code == QStringLiteral("storage"))
        return QCoreApplication::translate("IprProtocol", "Impossible d’écrire le fichier dans le cache.");
    if (code == QStringLiteral("incomplete"))
        return QCoreApplication::translate("IprProtocol", "Le téléchargement est incomplet.");
    if (code == QStringLiteral("server"))
        return QCoreApplication::translate("IprProtocol", "Le serveur rencontre un problème. Réessayez plus tard.");
    if (code == QStringLiteral("version"))
        return QCoreApplication::translate("IprProtocol", "Ce serveur ne propose pas l’API IPR v1.");
    return QCoreApplication::translate("IprProtocol", "La réponse du serveur est incompatible avec l’API IPR v1.");
}

} // namespace IprProtocol
