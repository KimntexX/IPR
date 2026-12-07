#include "ExportDestinations.h"
#include "IprDestination.h"
#include "IprProtocol.h"
#include "RemoteService.h"
#include "controlled_memory.h"
#include "imageeditor.h"
#include "imageprovider.h"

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
const QString readOnlyGallery = QStringLiteral("801eb95c-6ba4-46da-80bf-a5e543ddbaf0");
const QUuid folder(gallery);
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
    return {{QStringLiteral("folders"), QJsonArray{row(gallery, true), row(readOnlyGallery, false)}}};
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
        const bool reader = headers.contains("Authorization: Bearer " + readToken);
        if (!reader && !headers.contains("Authorization: Bearer " + token)) {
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
            const auto destination = "/api/v1/folders/" + gallery.toUtf8() + "/pictures/";
            validPosts &= path == destination && headers.contains("multipart/form-data; boundary=")
                       && data.contains("name=\"file\"; filename=") && data.contains(expected)
                       && !QImage::fromData(jpeg, "JPEG").isNull();
            names.append(data.split('\n').value(1));
            const QJsonObject picture{{QStringLiteral("id"), posts}, {QStringLiteral("folder"), gallery}};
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
    ok &= check(!RemoteService::fromAddress(QStringLiteral("http://127.0.0.1")), "HTTP is rejected in production");
    const auto base = QUrl(QStringLiteral("https://example.test/api/v1/"));
    const auto definitions = IprProtocol::readFolders(folders(), base);
    ok &= check(definitions && definitions->size() == 2 && definitions->first().webUrl.host() == base.host()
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
    IprDestination client(IprDestination::LoopbackForTests{200});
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
    ok &= check(listed.second.isEmpty() && listed.first.size() == 1 && listed.first.first().id == folder,
                "only writable folders are listed");

    QTemporaryDir temporary;
    const auto path = temporary.filePath(QStringLiteral("test-été.jpg"));
    makeImage(path);
    const auto send = [&](const QUuid &id, auto progress = ExportDestination::Progress{}) {
        return receive<qint64>(client, [&](auto done) {
            client.send(id, path, std::make_shared<std::atomic_bool>(false), progress, std::move(done));
        });
    };
    ok &= check(send(QUuid(readOnlyGallery), ExportDestination::Progress{}).second == QStringLiteral("folder_forbidden"),
                "read-only folder rejected before transport");
    ok &= check(send(folder, ExportDestination::Progress{}).second == QStringLiteral("file_too_large") && server.posts == 0,
                "large file rejected before transport");
    server.limit = 65536;
    ok &= check(readAccount(client).isEmpty(), "new size limit");
    bool progressed = false;
    const auto uploaded = send(folder, ExportDestination::Progress([&](qint64 sent, qint64) { progressed |= sent > 0; }));
    ok &= check(uploaded.first > 0 && uploaded.second.isEmpty() && server.posts == 1
                && server.validPosts && progressed, "JPEG, checksum and progress reach the mock server");

    server.response = Server::Cut;
    ok &= check(send(folder, ExportDestination::Progress{}).second == QStringLiteral("delivery_uncertain")
                && server.posts == 2, "connection cut reports uncertainty without a retry");

    server.response = Server::Hold;
    std::optional<QString> cancelled;
    client.send(folder, path, std::make_shared<std::atomic_bool>(false), {},
                [&](qint64, QString error) { cancelled = std::move(error); });
    ok &= check(waitFor([&] { return server.posts == 3; }), "upload reached the server before cancellation");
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
        ok &= check(waitFor([&] { return !exports.loading() && exports.folders().size() == 1; })
                    && server.posts == 0, "preparing the dialog sends nothing");
        exports.sendTo(gallery);
        ok &= check(waitFor([&] { return exports.finished() && tempEmpty(); })
                    && exports.failures().isEmpty() && server.posts == 1 && server.validPosts,
                    "open photo round trip cleans temporary export");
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
        ok &= check(waitFor([&] { return !exports.loading() && exports.folders().size() == 1; })
                    && exports.lastFolder() == gallery && exports.total() == 2, "last destination and batch restored");
        exports.sendTo(gallery);
        ok &= check(waitFor([&] { return exports.finished() && tempEmpty(); })
                    && exports.failures().isEmpty() && server.posts == 3 && server.validPosts,
                    "selected JPEGs sent in sequence and removed");
        ok &= check(server.names.value(1).contains("a-IPR.jpg") && server.names.value(2).contains("b-IPR.jpg"),
                    "each selection file keeps its own name");

        server.response = Server::Hold;
        exports.prepare(true, 90);
        const bool foldersReady = waitFor([&] { return !exports.loading() && exports.folders().size() == 1; });
        ok &= check(foldersReady, "reload folders for cancellation");
        exports.sendTo(gallery);
        ok &= check(waitFor([&] { return server.posts == 4; }), "first item reached the waiting server");
        exports.cancel();
        ok &= check(waitFor([&] { return exports.finished() && tempEmpty(); })
                    && exports.failures().size() == 1 && exports.completed() == 1 && server.posts == 4,
                    "cancellation reports the uncertain image and skips the next item");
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
