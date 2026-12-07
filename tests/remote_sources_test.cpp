#include "../src/remote/IprProtocol.h"
#include "../src/remote/RemoteCache.h"
#include "../src/remote/RemoteClient.h"
#include "../src/remote/RemoteService.h"
#include "../src/remote/RemoteSources.h"

#include "ImageListModel.h"

#include <QCoreApplication>
#include <QDeadlineTimer>
#include <QDirIterator>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QNetworkReply>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QThread>

#include <functional>
#include <iostream>

namespace {

const auto folder = QStringLiteral("3e4c40e7-c339-41c5-8929-bcede9fc1051");
const QByteArray token = QByteArray("dpa_") + QByteArray(43, 'A'); // Test fixture only.

bool check(bool condition, const char *description)
{
    if (!condition)
        std::cerr << "FAILED: " << description << '\n';
    return condition;
}

bool waitFor(const std::function<bool()> &done, int limit = 3000)
{
    const QDeadlineTimer deadline(limit);
    while (!done() && !deadline.hasExpired()) {
        QCoreApplication::processEvents();
        QThread::msleep(1);
    }
    return done();
}

QJsonObject session()
{
    return {{QStringLiteral("api_version"), 1},
            {QStringLiteral("user"), QJsonObject{{QStringLiteral("id"), 7},
                                                 {QStringLiteral("name"), QStringLiteral("Test")}}},
            {QStringLiteral("token"), QJsonObject{{QStringLiteral("scopes"), QJsonArray{"read", "upload"}}}},
            {QStringLiteral("limits"), QJsonObject{{QStringLiteral("upload_types"), QJsonArray{"image/jpeg"}},
                                                   {QStringLiteral("upload_max_bytes"), 103809024},
                                                   {QStringLiteral("page_max"), 500},
                                                   {QStringLiteral("requests_per_minute"), 300}}}};
}

QJsonObject folders()
{
    return {{QStringLiteral("folders"), QJsonArray{QJsonObject{
        {QStringLiteral("id"), folder}, {QStringLiteral("name"), QStringLiteral("Photos")},
        {QStringLiteral("owner"), QJsonObject{{QStringLiteral("id"), 7},
                                              {QStringLiteral("name"), QStringLiteral("Test")}}},
        {QStringLiteral("can_upload"), true}}}}};
}

QJsonObject page(int id, bool more)
{
    const QString fileBase = QStringLiteral("pictures/") + QString::number(id) + u'/';
    const auto file = [&](const QString &kind, const QString &name) {
        return QJsonObject{{QStringLiteral("url"), QStringLiteral("/api/v1/") + fileBase + kind + u'/'},
                           {QStringLiteral("name"), name}};
    };
    return {{QStringLiteral("next"), more ? QJsonValue(QStringLiteral("/api/v1/folders/") + folder
                                                       + QStringLiteral("/pictures/?offset=1&limit=1"))
                                          : QJsonValue::Null},
            {QStringLiteral("pictures"), QJsonArray{QJsonObject{
                {QStringLiteral("id"), id}, {QStringLiteral("name"), QStringLiteral("Même nom.CR3")},
                {QStringLiteral("folder"), folder}, {QStringLiteral("is_raw"), true},
                {QStringLiteral("files"), QJsonObject{
                    {QStringLiteral("original"), file(QStringLiteral("original"), QStringLiteral("Même nom.CR3"))},
                    {QStringLiteral("thumbnail"), file(QStringLiteral("thumbnail"), QStringLiteral("thumb.jpg"))}}}}}}};
}

class Server {
public:
    Server()
    {
        listening = server.listen(QHostAddress::LocalHost, 0);
        QObject::connect(&server, &QTcpServer::newConnection, &server, [this] {
            while (auto *socket = server.nextPendingConnection()) {
                QObject::connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
                QObject::connect(socket, &QTcpSocket::readyRead, socket,
                                 [this, socket, request = QByteArray{}]() mutable {
                    request.append(socket->readAll());
                    if (request.endsWith("\r\n\r\n")) {
                        const auto parts = request.split(' ');
                        if (parts.size() > 2)
                            route(socket, parts[1], request.contains("Authorization: Bearer " + token + "\r\n"));
                    }
                });
            }
        });
    }

    QUrl base() const
    {
        return QUrl(QStringLiteral("http://127.0.0.1:%1/api/v1/").arg(server.serverPort()));
    }

    void reply(QTcpSocket *socket, const QByteArray &status, const QByteArray &body,
               const QByteArray &extra = {}, qint64 length = -1, bool finish = true)
    {
        socket->write("HTTP/1.1 " + status + "\r\nConnection: close\r\nContent-Length: "
                      + QByteArray::number(length < 0 ? body.size() : length)
                      + "\r\n" + extra + "\r\n" + body);
        if (finish)
            socket->disconnectFromHost();
    }

    void json(QTcpSocket *socket, const QJsonObject &object, const QByteArray &status = "200 OK")
    {
        reply(socket, status, QJsonDocument(object).toJson(QJsonDocument::Compact),
              "Content-Type: application/json\r\n");
    }

    void route(QTcpSocket *socket, const QByteArray &path, bool authorized)
    {
        if (!authorized || path.endsWith("/denied/")) {
            json(socket, {{QStringLiteral("error"), QJsonObject{{QStringLiteral("code"),
                  QStringLiteral("invalid_token")}}}}, "401 Unauthorized");
        } else if (path == "/api/v1/") {
            json(socket, session());
        } else if (path == "/api/v1/folders/") {
            json(socket, folders());
        } else if (path.contains("/folders/") && path.contains("/pictures/")) {
            json(socket, path.contains("offset=1") ? page(2, false) : page(1, true));
        } else if (path.endsWith("/thumbnail/")) {
            ++thumbnails;
            reply(socket, "200 OK", "thumb");
        } else if (path.endsWith("/original/")) {
            ++originals;
            if (path.contains("/2/"))
                reply(socket, "200 OK", "half", {}, 8, false);
            else
                reply(socket, "200 OK", "original");
        } else if (path.endsWith("/cut/")) {
            reply(socket, "200 OK", "half", {}, 50);
        } else if (path.endsWith("/missing/")) {
            json(socket, {{QStringLiteral("error"), QJsonObject{{QStringLiteral("code"),
                  QStringLiteral("file_not_found")}}}}, "404 Not Found");
        } else if (path.endsWith("/rate/")) {
            reply(socket, "429 Too Many Requests", "{}", "Retry-After: 1\r\n");
        } else if (path.endsWith("/proxy/")) {
            reply(socket, "200 OK", "<html>proxy</html>");
        } else if (path.endsWith("/failure/")) {
            reply(socket, "503 Service Unavailable", "<html>proxy</html>");
        } else if (!path.endsWith("/slow/")) {
            reply(socket, "404 Not Found", "{}");
        }
    }

    QTcpServer server;
    bool listening = false;
    int thumbnails = 0;
    int originals = 0;
};

bool protocol()
{
    bool ok = true;
    const auto base = QUrl(QStringLiteral("https://example.test/api/v1/"));
    auto data = session();
    data.insert(QStringLiteral("unknown"), true);
    ok &= check(IprProtocol::readSession(data).has_value(), "extra fields are accepted");
    data.insert(QStringLiteral("api_version"), 2);
    ok &= check(!IprProtocol::readSession(data), "wrong API version is rejected");
    data.remove(QStringLiteral("limits"));
    data.insert(QStringLiteral("api_version"), 1);
    ok &= check(!IprProtocol::readSession(data), "missing limits are rejected");
    const auto listed = IprProtocol::readFolders(folders());
    ok &= check(listed && listed->first().owner == QStringLiteral("Test"), "folder owner matches documented JSON");
    auto pictures = page(1, true);
    pictures.insert(QStringLiteral("next"), QStringLiteral("https://foreign.test/api/v1/"));
    ok &= check(!IprProtocol::readPage(pictures, base, QUuid(folder)), "cross-origin pages are rejected");
    ok &= check(IprProtocol::safeUrl(base, QStringLiteral("https://example.test:444/api/v1/")).isEmpty(),
                "origin includes the port");
    ok &= check(IprProtocol::safeUrl(base, QStringLiteral("/api/v1/../../other/")).isEmpty(),
                "links cannot leave the API");
    ok &= check(!RemoteService::parse(R"({"id":"../x","name":"Unsafe","base_url":"https://example.test","protocol":"ipr-v1","auth":"token"})"),
                "unsafe service ID is rejected");
    ok &= check(!RemoteService::fromAddress(QStringLiteral("http://127.0.0.1/api/v1/")),
                "production does not accept HTTP loopback");
    ok &= check(RemoteService::fromAddress(QStringLiteral("https://example.test"))->base == base,
                "bare server address resolves to the v1 endpoint");
    for (const char *name : {"invalid_page", "file_missing", "checksum_mismatch", "invalid_token",
                            "password_change_required", "insufficient_scope", "folder_forbidden",
                            "folder_not_found", "picture_not_found", "file_not_found",
                            "method_not_allowed", "file_too_large", "unsupported_type",
                            "invalid_image", "rate_limited"}) {
        const auto code = QString::fromLatin1(name);
        const QJsonObject response{{QStringLiteral("error"), QJsonObject{{QStringLiteral("code"), code}}}};
        ok &= check(IprProtocol::errorCode(response) == code && IprProtocol::message(code)
                    != IprProtocol::message(QStringLiteral("unknown")), name);
    }
    return ok;
}

std::optional<RemoteClient::Result> get(RemoteClient &client, const QUrl &url)
{
    std::optional<RemoteClient::Result> result;
    client.get(url, [&](auto value) { result = std::move(value); });
    if (!waitFor([&] { return result.has_value(); }))
        client.cancelAll();
    return result;
}

bool transport(Server &server)
{
    RemoteClient client(RemoteClient::LoopbackForTests{150});
    client.configure(server.base(), token);
    bool ok = true;
    for (const auto &test : {std::pair{"denied/", "invalid_token"}, {"missing/", "file_not_found"},
                            {"proxy/", "response"}, {"failure/", "server"}, {"slow/", "timeout"},
                            {"rate/", "rate_limited"}, {"folders/", "rate_limited"}}) {
        const auto result = get(client, server.base().resolved(QUrl(QString::fromLatin1(test.first))));
        if (result && result->error != QString::fromLatin1(test.second))
            std::cerr << "Received " << result->error.toStdString() << " for " << test.first << '\n';
        ok &= check(result && result->error == QString::fromLatin1(test.second), test.first);
    }
    ok &= check(waitFor([&] {
        const auto result = get(client, server.base().resolved(QUrl(QStringLiteral("folders/"))));
        return result && bool(*result);
    }), "Retry-After expires");

    QTemporaryDir temporary;
    RemoteCache cache(temporary.path(), 60);
    const auto path = cache.path(QStringLiteral("test/hash/1"), folder, 9, QStringLiteral("sample.cr3"), false);
    std::optional<RemoteClient::Result> result;
    client.getFile(server.base().resolved(QUrl(QStringLiteral("cut/"))), cache.download(path),
                   [&](auto value) { result = std::move(value); });
    ok &= check(waitFor([&] { return result.has_value(); }) && !*result
                && !QFileInfo::exists(path) && !QFileInfo::exists(path + QStringLiteral(".part")),
                "truncated original is cleaned up");
    client.cancelAll();
    return ok;
}

bool cacheContract()
{
    QTemporaryDir temporary;
    RemoteCache cache(temporary.path(), 10);
    const auto first = cache.path(QStringLiteral("test/hash/1"), folder, 1, QStringLiteral("../../NUL é.cr3"), false);
    const auto second = cache.path(QStringLiteral("test/hash/1"), folder, 2, QStringLiteral("second.cr3"), false);
    const auto third = cache.path(QStringLiteral("test/hash/1"), folder, 3, QStringLiteral("third.cr3"), true);
    const auto write = [&](const QString &path) {
        const auto transfer = cache.download(path);
        return transfer && !cache.download(path) && transfer->begin(5)
            && transfer->write("12345") && transfer->complete();
    };
    bool ok = check(first.startsWith(temporary.path() + u'/') && !first.contains(QStringLiteral("..")),
                    "hostile name stays within managed cache");
    ok &= check(write(first) && write(second), "originals complete exactly once");
    const auto timestamp = QFileInfo(first).lastModified();
    QFile companion(first + QStringLiteral(".ipr"));
    ok &= check(companion.open(QIODevice::WriteOnly), "create companion");
    companion.write("settings");
    companion.close();
    const auto stamp = first + QStringLiteral(".access");
    QFile age(stamp);
    if (age.open(QIODevice::ReadWrite))
        age.setFileTime(QDateTime::fromSecsSinceEpoch(1000000000), QFileDevice::FileModificationTime);
    age.close();
    ok &= check(write(third) && !QFileInfo::exists(first) && QFileInfo::exists(second)
                && companion.exists(), "oldest original evicted without its companion");
    ok &= check(cache.path(QStringLiteral("test/hash/1"), folder, 1, QStringLiteral("renamed.cr3"), false) == first
                && write(first) && cache.contains(first) && QFileInfo(first).lastModified() == timestamp,
                "redownload keeps the companion identity and timestamp");
    return ok;
}

bool panel(Server &server)
{
    QTemporaryDir temporary;
    QHash<QString, QByteArray> tokens;
    const CredentialStore::Vault vault{
        [&](const QString &key) { return tokens.value(key); },
        [&](const QString &key, const QByteArray &value) { tokens.insert(key, value); return true; },
        [&](const QString &key) { return tokens.remove(key); }};
    const auto settings = temporary.filePath(QStringLiteral("remote.ini"));
    const auto cache = temporary.filePath(QStringLiteral("cache"));
    const auto address = server.base().toString();
    const auto openFirst = [&](RemoteSources &sources, QUrl &ready) {
        QObject::connect(&sources, &RemoteSources::fileReady, &sources, [&](const QUrl &url) { ready = url; });
        sources.openPhoto(QStringLiteral("1"));
        return waitFor([&] { return !ready.isEmpty(); }) && QFileInfo::exists(ready.toLocalFile());
    };
    bool ok = true;
    QUrl original;
    QString account;
    {
        ImageListModel model;
        RemoteSources sources(model, cache, settings, RemoteSources::LoopbackForTests{vault, 500});
        sources.connectAccount(address, QString::fromLatin1(token));
        ok &= check(waitFor([&] { return sources.folders().size() == 1; }), "account and folders reach the panel");
        account = sources.account();
        sources.selectFolder(folder);
        ok &= check(waitFor([&] { return model.rowCount() == 2; }) && server.originals == 0,
                    "pagination fills the same model without requesting originals");
        sources.requestThumbnail(QStringLiteral("1"));
        ok &= check(waitFor([&] {
            return !model.index(0).data(ImageListModel::RemoteThumbnailRole).toUrl().isEmpty();
        }) && server.thumbnails == 1 && server.originals == 0, "server thumbnail populates the model");
        ok &= check(openFirst(sources, original) && server.originals == 1, "opening transfers the original");
        sources.openPhoto(QStringLiteral("2"));
        ok &= check(waitFor([&] {
            return sources.downloading() && server.originals == 2
                && QFileInfo::exists(model.index(1).data(ImageListModel::FileUrlRole).toUrl().toLocalFile()
                                     + QStringLiteral(".part"));
        }), "second original is partially written");
        sources.cancelDownload();
        ok &= check(waitFor([&] { return !sources.downloading(); })
                    && !QFileInfo::exists(model.index(1).data(ImageListModel::FileUrlRole).toUrl().toLocalFile()
                                         + QStringLiteral(".part")),
                    "cancelling the original removes the part");
        sources.leave();
    }
    {
        QFile metadata(settings);
        ok &= check(metadata.open(QIODevice::ReadOnly) && !metadata.readAll().contains(token),
                    "configuration contains no token");
    }
    server.server.close();
    {
        ImageListModel model;
        RemoteSources sources(model, cache, settings, RemoteSources::LoopbackForTests{vault, 250});
        ok &= check(waitFor([&] { return sources.accounts().size() == 1; }), "accounts survive restart");
        sources.selectAccount(account);
        ok &= check(waitFor([&] { return sources.folders().size() == 1 && !sources.message().isEmpty(); }),
                    "offline folders and error are available after restart");
        sources.selectFolder(folder);
        QUrl offline;
        ok &= check(waitFor([&] { return model.rowCount() == 2; })
                    && openFirst(sources, offline) && original == offline && server.originals == 2,
                    "original opens from the cache offline");
        sources.removeAccount(account);
        ok &= check(waitFor([&] { return sources.accounts().isEmpty(); }), "remove account from injected vault");
    }
    ok &= check(tokens.isEmpty(), "fake vault was emptied");
    return ok;
}

} // namespace

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    Server server;
    bool ok = check(server.listening, "loopback server starts");
    ok &= protocol();
    ok &= transport(server);
    ok &= cacheContract();
    ok &= panel(server);
    return ok ? 0 : 1;
}
