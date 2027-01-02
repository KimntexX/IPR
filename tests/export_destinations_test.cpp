#include "ExportDestinations.h"
#include "IprDestination.h"
#include "IprProtocol.h"
#include "RemoteService.h"
#include "controlled_memory.h"
#include "imageeditor.h"
#include "imageprovider.h"
#include "patience.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDeadlineTimer>
#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QThread>

#include <functional>
#include <iostream>

namespace {

const QString gallery = QStringLiteral("3e4c40e7-c339-41c5-8929-bcede9fc1051");
const QString otherGallery = QStringLiteral("b951273a-ef61-4ea6-81d1-a80733be68a4");
const QString readOnlyGallery = QStringLiteral("801eb95c-6ba4-46da-80bf-a5e543ddbaf0");
const QString folder(gallery);
const QByteArray token = QByteArray("dpa_") + QByteArray(43, 'A'); // Synthetic fixture.
const QByteArray readToken = QByteArray("dpa_") + QByteArray(43, 'B');

bool check(bool condition, const char *description)
{
    if (!condition)
        std::cerr << "FAILED: " << description << '\n';
    return condition;
}

bool waitFor(const std::function<bool()> &done, int limit = 4000)
{
    const QDeadlineTimer deadline(limit);
    while (!done() && !deadline.hasExpired()) {
        QCoreApplication::processEvents();
        QThread::msleep(1);
    }
    return done();
}

QJsonObject session(bool upload = true, qint64 limit = 65536)
{
    const auto scopes = upload ? QJsonArray{"read", "upload"} : QJsonArray{"read"};
    return {{QStringLiteral("api_version"), 1},
            {QStringLiteral("user"), QJsonObject{{QStringLiteral("id"), 7},
                                                 {QStringLiteral("name"), QStringLiteral("Test")}}},
            {QStringLiteral("token"), QJsonObject{{QStringLiteral("scopes"), scopes}}},
            {QStringLiteral("limits"), QJsonObject{{QStringLiteral("upload_types"), QJsonArray{"image/jpeg"}},
                                                   {QStringLiteral("upload_max_bytes"), limit},
                                                   {QStringLiteral("page_max"), 500},
                                                   {QStringLiteral("requests_per_minute"), 300}}}};
}

QJsonObject folders()
{
    const auto row = [](const QString &key, bool allowed) {
        return QJsonObject{
            {QStringLiteral("id"), key}, {QStringLiteral("name"), QStringLiteral("Test gallery")},
            {QStringLiteral("owner"), QJsonObject{{QStringLiteral("id"), 7}, {QStringLiteral("name"), QStringLiteral("Test")}}},
            {QStringLiteral("can_upload"), allowed}, {QStringLiteral("web_url"), QStringLiteral("/gallery/") + key + u'/'}};
    };
    return {{QStringLiteral("folders"), QJsonArray{row(gallery, true), row(otherGallery, true), row(readOnlyGallery, false)}}};
}

// A header's value, its name compared without case as HTTP requires: Qt 6.8 sends
// "authorization", later versions "Authorization".
QByteArray headerValue(const QByteArray &headers, const QByteArray &name)
{
    for (const auto &line : headers.split('\n')) {
        const auto colon = line.indexOf(':');
        if (colon > 0 && line.left(colon).trimmed().compare(name, Qt::CaseInsensitive) == 0)
            return line.sliced(colon + 1).trimmed();
    }
    return {};
}

class Server {
public:
    enum Response { Accept, Hold, Cut, RateLimit, Proxy, Slow, Redirect };

    Server()
    {
        listening = tcp.listen(QHostAddress::LocalHost, 0);
        QObject::connect(&tcp, &QTcpServer::newConnection, &tcp, [this] {
            while (auto *socket = tcp.nextPendingConnection()) {
                QObject::connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
                QObject::connect(socket, &QTcpSocket::readyRead, socket,
                                 [this, socket, bytes = QByteArray{}, handled = false]() mutable {
                    bytes.append(socket->readAll());
                    const auto end = bytes.indexOf("\r\n\r\n");
                    if (handled || end < 0)
                        return;
                    const auto headers = bytes.left(end);
                    const auto parts = headers.split(' ');
                    const auto lengthHeader = headers.toLower().indexOf("\r\ncontent-length: ");
                    const auto length = lengthHeader < 0 ? 0
                        : headers.sliced(lengthHeader + QByteArray("\r\ncontent-length: ").size()).split('\r').first().toLongLong();
                    if (parts.size() < 3 || bytes.size() - end - 4 < length)
                        return;
                    handled = true;
                    route(socket, parts[0], parts[1], headers, bytes.sliced(end + 4, length));
                });
            }
        });
    }

    QUrl base() const
    {
        return QUrl(QStringLiteral("http://127.0.0.1:%1/api/v1/").arg(tcp.serverPort()));
    }

    void route(QTcpSocket *socket, const QByteArray &method, const QByteArray &path,
               const QByteArray &headers, const QByteArray &data)
    {
        const auto authorization = headerValue(headers, "authorization");
        const bool reader = authorization == "Bearer " + readToken;
        if (!reader && authorization != "Bearer " + token) {
            reply(socket, "401 Unauthorized", R"({"error":{"code":"invalid_token"}})");
            return;
        }
        if (method == "POST") {
            ++posts;
            if (response == Hold)
                return;
            if (response == Cut) {
                socket->abort();
                return;
            }
            if (response == RateLimit) {
                reply(socket, "429 Too Many Requests", "{}", "Retry-After: 1\r\n");
                return;
            }
            const auto jpegStart = data.indexOf(QByteArray::fromHex("ffd8ff"));
            const auto jpegEnd = data.indexOf(QByteArray::fromHex("ffd9"), jpegStart);
            const auto jpeg = jpegEnd > jpegStart && jpegStart >= 0
                ? data.sliced(jpegStart, jpegEnd + 2 - jpegStart) : QByteArray{};
            const auto hash = QCryptographicHash::hash(jpeg, QCryptographicHash::Sha256).toHex();
            const auto expected = "name=\"sha256\"\r\n\r\n" + hash;
            const auto folderId = QString::fromLatin1(path.split('/').value(4));
            validPosts &= (folderId == gallery || folderId == otherGallery)
                       && path == "/api/v1/folders/" + folderId.toUtf8() + "/pictures/"
                       && headers.contains("multipart/form-data; boundary=")
                       && data.contains("name=\"file\"; filename=") && data.contains(expected)
                       && !QImage::fromData(jpeg, "JPEG").isNull();
            names.append(data.split('\n').value(1));
            destinations.append(folderId);
            checksums.append(hash);
            const QJsonObject picture{{QStringLiteral("id"), posts}, {QStringLiteral("folder"), folderId}};
            reply(socket, "201 Created", QJsonDocument(QJsonObject{
                {QStringLiteral("picture"), picture}}).toJson(QJsonDocument::Compact));
        } else if (response == Proxy) {
            reply(socket, "200 OK", "<html>proxy</html>");
        } else if (response == RateLimit) {
            reply(socket, "429 Too Many Requests", "{}", "Retry-After: 1\r\n");
        } else if (response == Redirect) {
            reply(socket, "302 Found", "{}", "Location: " + redirect + "\r\n");
        } else if (response != Slow) {
            const auto object = path.endsWith("/folders/") ? folders() : session(!reader, limit);
            reply(socket, "200 OK", QJsonDocument(object).toJson(QJsonDocument::Compact));
        }
    }

    static void reply(QTcpSocket *socket, const QByteArray &status, const QByteArray &body,
                      const QByteArray &extra = {})
    {
        socket->write("HTTP/1.1 " + status + "\r\nConnection: close\r\nContent-Type: application/json\r\nContent-Length: "
                      + QByteArray::number(body.size()) + "\r\n" + extra + "\r\n" + body);
        socket->disconnectFromHost();
    }

    QTcpServer tcp;
    Response response = Accept;
    qint64 limit = 65536;
    QByteArray redirect;
    int posts = 0;
    bool validPosts = true;
    bool listening = false;
    QList<QByteArray> names;
    QStringList destinations;
    QList<QByteArray> checksums;
};

template<typename T, typename Call>
std::pair<T, QString> receive(IprDestination &client, Call invoke)
{
    auto result = std::make_shared<std::optional<std::pair<T, QString>>>();
    invoke([result](T value, QString error) { *result = {std::move(value), std::move(error)}; });
    if (!waitFor([&] { return result->has_value(); })) {
        client.abort();
        return {T{}, QStringLiteral("test_deadline")};
    }
    return std::move(**result);
}

QString readAccount(IprDestination &client)
{
    return receive<ExportDestination::Account>(client, [&](auto done) {
        client.account(std::move(done));
    }).second;
}

void makeImage(const QString &path)
{
    QImage image(96, 64, QImage::Format_RGB32);
    image.fill(Qt::red);
    for (int row = 10; row < 38; ++row)
        for (int col = 22; col < 51; ++col)
            image.setPixelColor(col, row, Qt::cyan);
    image.save(path);
}

bool protocol()
{
    auto input = session();
    input.insert(QStringLiteral("future"), true);
    bool ok = check(IprProtocol::readSession(input).has_value(), "extra fields are accepted");
    input.insert(QStringLiteral("api_version"), 2);
    ok &= check(!IprProtocol::readSession(input), "wrong API version is rejected");
    input.insert(QStringLiteral("api_version"), 1);
    input.remove(QStringLiteral("token"));
    ok &= check(!IprProtocol::readSession(input), "missing token claims are rejected");
    ok &= check(!RemoteService::parse(R"({"id":"../x","name":"Unsafe","base_url":"https://example.test","protocol":"ipr-v1","auth":"token"})"),
                "unsafe service ID is rejected");
    const auto known = RemoteService::parse(R"({"id":"known","name":"Known","base_url":"https://example.test","protocol":"ipr-v1","auth":"token"})");
    ok &= check(known && known->protocol == RemoteService::Protocol::IprV1 && known->auth == RemoteService::Auth::Token
                    && RemoteService::protocolName(known->protocol) == QStringLiteral("ipr-v1")
                    && RemoteService::authName(known->auth) == QStringLiteral("token"),
                "protocol and authentication are read and named back");
    ok &= check(!RemoteService::parse(R"({"id":"webdav","name":"Later","base_url":"https://example.test","protocol":"webdav","auth":"token"})")
                    && !RemoteService::parse(R"({"id":"oauth","name":"Later","base_url":"https://example.test","protocol":"ipr-v1","auth":"oauth2"})"),
                "a protocol or authentication IPR lacks is rejected");
    ok &= check(!RemoteService::fromAddress(QStringLiteral("http://127.0.0.1")), "HTTP is rejected in production");
    const auto base = QUrl(QStringLiteral("https://example.test/api/v1/"));
    const auto definitions = IprProtocol::readFolders(folders(), base);
    ok &= check(definitions && definitions->size() == 3 && definitions->first().webUrl.host() == base.host()
                && definitions->first().canUpload && !definitions->last().canUpload,
                "folder rights and site URLs are parsed");
    for (const char *name : {"invalid_page", "file_missing", "checksum_mismatch", "invalid_token",
                            "password_change_required", "insufficient_scope", "folder_forbidden",
                            "folder_not_found", "picture_not_found", "file_not_found",
                            "method_not_allowed", "file_too_large", "unsupported_type",
                            "invalid_image", "rate_limited"}) {
        const auto code = QString::fromLatin1(name);
        const QJsonObject body{{QStringLiteral("error"), QJsonObject{{QStringLiteral("code"), code}}}};
        ok &= check(IprProtocol::errorCode(body) == code && IprProtocol::message(code)
                    != IprProtocol::message(QStringLiteral("unknown")), name);
    }
    return ok;
}

bool transport()
{
    Server server;
    // The mock answers at once, or never (Slow): the sanitizers only slow the first connection.
    IprDestination client(IprDestination::LoopbackForTests{200 * Patience});
    bool ok = check(server.listening, "mock server starts");
    client.configure(server.base(), QByteArray("dpa_") + QByteArray(43, 'C'));
    ok &= check(readAccount(client) == QStringLiteral("invalid_token"), "invalid token");
    client.configure(server.base(), readToken);
    ok &= check(readAccount(client) == QStringLiteral("insufficient_scope"), "read token is refused for uploads");

    client.configure(server.base(), token);
    server.response = Server::Proxy;
    ok &= check(readAccount(client) == QStringLiteral("response"), "proxy HTML was rejected");
    server.response = Server::Slow;
    ok &= check(readAccount(client) == QStringLiteral("timeout"), "timeout");
    server.response = Server::RateLimit;
    ok &= check(readAccount(client) == QStringLiteral("rate_limited"), "rate limit");
    client.configure(server.base(), token);
    server.response = Server::Accept;
    ok &= check(readAccount(client) == QStringLiteral("rate_limited"), "reselecting account preserves Retry-After");
    ok &= check(waitFor([&] { return readAccount(client).isEmpty(); }), "Retry-After expires");

    QTcpServer foreign;
    ok &= check(foreign.listen(QHostAddress::LocalHost, 0), "foreign mock starts");
    server.redirect = QByteArray("http://127.0.0.1:") + QByteArray::number(foreign.serverPort()) + "/api/v1/";
    server.response = Server::Redirect;
    ok &= check(!readAccount(client).isEmpty() && !foreign.hasPendingConnections(),
                "cross-origin redirect cannot receive the token");
    server.response = Server::Accept;

    server.limit = 512;
    ok &= check(readAccount(client).isEmpty(), "account authenticated");
    const auto listed = receive<QList<ExportDestination::Folder>>(client, [&](auto done) {
        client.folders(std::move(done));
    });
    ok &= check(listed.second.isEmpty() && listed.first.size() == 2 && listed.first.first().id == folder,
                "only writable folders are listed");

    QTemporaryDir temporary;
    const auto path = temporary.filePath(QStringLiteral("test-été.jpg"));
    makeImage(path);
    const auto send = [&](const QString &id, auto progress = ExportDestination::Progress{}) {
        return receive<qint64>(client, [&](auto done) {
            client.send(id, path, std::make_shared<std::atomic_bool>(false), progress, std::move(done));
        });
    };
    ok &= check(send(readOnlyGallery, ExportDestination::Progress{}).second == QStringLiteral("folder_forbidden"),
                "read-only folder rejected before transport");
    ok &= check(send(QStringLiteral("not-a-folder"), ExportDestination::Progress{}).second == QStringLiteral("folder_forbidden"),
                "malformed folder ID rejected before transport");
    ok &= check(send(folder, ExportDestination::Progress{}).second == QStringLiteral("file_too_large") && server.posts == 0,
                "large file rejected before transport");
    server.limit = 65536;
    ok &= check(readAccount(client).isEmpty(), "new size limit");
    bool progressed = false;
    const auto uploaded = send(folder, ExportDestination::Progress([&](qint64 sent, qint64) { progressed |= sent > 0; }));
    ok &= check(uploaded.first > 0 && uploaded.second.isEmpty() && server.posts == 1
                && server.validPosts && progressed, "JPEG, checksum and progress reach the mock server");

    server.response = Server::Cut;
    ok &= check(send(folder, ExportDestination::Progress{}).second == QStringLiteral("delivery_uncertain"),
                "connection cut reports uncertainty");
#if QT_VERSION >= QT_VERSION_CHECK(6, 10, 0)
    ok &= check(server.posts == 2, "connection cut is not retried");
#else
    // Before Qt 6.10, Qt itself resends an HTTP/1.1 POST up to three times when the
    // server closes the connection before answering (QTBUG-134694); IPR cannot stop it.
    ok &= check(server.posts >= 2 && server.posts <= 5, "connection cut is resent by Qt at most three times");
#endif

    server.response = Server::Hold;
    const int postsBeforeHold = server.posts;
    std::optional<QString> cancelled;
    client.send(folder, path, std::make_shared<std::atomic_bool>(false), {},
                [&](qint64, QString error) { cancelled = std::move(error); });
    ok &= check(waitFor([&] { return server.posts == postsBeforeHold + 1; }),
                "upload reached the server before cancellation");
    client.abort();
    ok &= check(waitFor([&] { return cancelled.has_value(); })
                && *cancelled == QStringLiteral("delivery_uncertain"), "abort acknowledges possible delivery");
    return ok;
}

bool editorRoundTrip()
{
    Server server;
    QTemporaryDir scratch;
    QTemporaryDir photos;
    QTemporaryDir configuration;
    if (!server.listening || !photos.isValid() || !configuration.isValid() || !scratch.isValid())
        return false;
    const auto a = photos.filePath(QStringLiteral("a.png"));
    const auto b = photos.filePath(QStringLiteral("b.png"));
    makeImage(a);
    makeImage(b);
    ImageProvider provider;
    ImageEditor editor(&provider, nullptr, nullptr, controlledMemory);
    int rendered = 0;
    QObject::connect(&editor, &ImageEditor::destinationExported, &editor, [&](const auto &, const auto &) { ++rendered; });
    editor.openImage(QUrl::fromLocalFile(a));
    if (!check(waitFor([&] { return editor.hasImage() && !editor.busy(); }), "editor loads local image"))
        return false;

    const auto config = configuration.filePath(QStringLiteral("remote.ini"));
    const auto service = RemoteService::loopbackForTests(server.base().toString());
    if (!service)
        return false;
    const auto key = RemoteService::accountKey(*service, 7);
    QHash<QString, QByteArray> tokens;
    const CredentialStore::Vault vault{
        [&](const QString &name) { return tokens.value(name); },
        [&](const QString &name, const QByteArray &value) { tokens.insert(name, value); return true; },
        [&](const QString &name) { return tokens.remove(name); }};
    const auto tempEmpty = [&] { return QDir(scratch.path()).entryList(QDir::AllEntries | QDir::NoDotAndDotDot).isEmpty(); };

    bool ok = true;
    {
        ExportDestinations exports(editor, config, ExportDestinations::LoopbackForTests{vault, scratch.path()});
        exports.connectAccount(server.base().toString(), QString::fromLatin1(token));
        ok &= check(waitFor([&] { return !exports.configuring() && exports.accounts().size() == 1; }),
                    "accounts are verified and persisted through the injected vault");
        exports.prepare(false, 92);
        ok &= check(waitFor([&] { return !exports.loading() && exports.folders().size() == 2; })
                    && server.posts == 0 && exports.photoNames() == QStringList{QStringLiteral("a.png")}
                    && exports.selectedFolders() == QStringList{gallery}, "preparation lists the photo and defaults to one folder");
        ok &= check(exports.photos().size() == 1
                    && exports.photos().first().toMap().value(QStringLiteral("url")).toUrl().isEmpty(),
                    "the open photo, exported from memory, has no file to show as a thumbnail");
        exports.setFolderSelected(gallery, false);
        exports.sendSelected();
        ok &= check(!exports.busy() && server.posts == 0, "no upload when every folder is unchecked");
        exports.setFolderSelected(gallery, true);
        exports.setFolderSelected(otherGallery, true);
        exports.setFolderSelected(readOnlyGallery, true);
        exports.sendSelected();
        ok &= check(waitFor([&] { return exports.finished() && tempEmpty(); })
                    && exports.failures().isEmpty() && exports.completed() == 2 && server.posts == 2
                    && rendered == 1 && server.validPosts && server.checksums.value(0) == server.checksums.value(1)
                    && server.destinations == QStringList{gallery, otherGallery},
                    "open photo is rendered once and sent to both writable folders");
    }

    QFile preferences(config);
    ok &= check(preferences.open(QIODevice::ReadOnly) && !preferences.readAll().contains(token),
                "account metadata excludes token");
    preferences.close();

    editor.setImageSelected(QUrl::fromLocalFile(a), true);
    editor.setImageSelected(QUrl::fromLocalFile(b), true);
    {
        ExportDestinations exports(editor, config, ExportDestinations::LoopbackForTests{vault, scratch.path()});
        ok &= check(waitFor([&] { return exports.accounts().size() == 1; }), "previous account is available");
        exports.prepare(true, 92);
        ok &= check(waitFor([&] { return !exports.loading() && exports.folders().size() == 2; })
                    && exports.selectedFolders() == QStringList{gallery, otherGallery}
                    && exports.photoNames() == QStringList{QStringLiteral("a.png"), QStringLiteral("b.png")},
                    "both previous folders and the source filenames are restored");
        ok &= check(exports.photos().size() == 2
                    && QFileInfo(exports.photos().at(0).toMap().value(QStringLiteral("url")).toUrl().toLocalFile())
                           .canonicalFilePath() == QFileInfo(a).canonicalFilePath()
                    && exports.photos().at(1).toMap().value(QStringLiteral("name")).toString() == QStringLiteral("b.png"),
                    "the selection lists each photo with its file, for its thumbnail");
        exports.sendSelected();
        ok &= check(waitFor([&] { return exports.finished() && tempEmpty(); })
                    && exports.failures().isEmpty() && server.posts == 6 && rendered == 3 && server.validPosts,
                    "two selected photos are each rendered once and sent to both folders");
        ok &= check(server.names.value(2).contains("a-IPR.jpg") && server.names.value(3).contains("a-IPR.jpg")
                    && server.names.value(4).contains("b-IPR.jpg") && server.names.value(5).contains("b-IPR.jpg"),
                    "each selection file keeps its own name in both galleries");

        exports.prepare(false, 92, QUrl::fromLocalFile(b));
        ok &= check(waitFor([&] { return !exports.loading() && exports.folders().size() == 2; })
                    && exports.photoNames() == QStringList{QStringLiteral("b.png")}, "context target is the clicked thumbnail");
        exports.setFolderSelected(otherGallery, false);
        exports.sendSelected();
        ok &= check(waitFor([&] { return exports.finished() && tempEmpty(); })
                    && exports.failures().isEmpty() && server.posts == 7 && rendered == 4
                    && server.names.value(6).contains("b-IPR.jpg")
                    && editor.imageDetails().value(QStringLiteral("name")) == QStringLiteral("a.png"),
                    "context export sends the clicked photo without changing the open photo");

        server.response = Server::Hold;
        exports.prepare(true, 90);
        const bool foldersReady = waitFor([&] { return !exports.loading() && exports.folders().size() == 2; });
        ok &= check(foldersReady, "reload folders for cancellation");
        exports.setFolderSelected(otherGallery, true);
        exports.sendSelected();
        ok &= check(waitFor([&] { return server.posts == 8; }), "first item reached the waiting server");
        exports.cancel();
        ok &= check(waitFor([&] { return exports.finished() && tempEmpty(); })
                    && exports.failures().size() == 1 && exports.completed() == 1 && server.posts == 8,
                    "cancellation reports the uncertain transfer and skips the remaining galleries and photos");
        exports.removeAccount(key);
        ok &= check(waitFor([&] { return !exports.configuring() && exports.accounts().isEmpty(); }),
                    "removing the account updates its list");
    }
    ok &= check(tokens.isEmpty(), "removal emptied the injected vault");
    return ok;
}

} // namespace

int main(int argc, char **argv)
{
    QGuiApplication app(argc, argv);
    bool ok = protocol();
    ok &= transport();
    ok &= editorRoundTrip();
    return ok ? 0 : 1;
}
