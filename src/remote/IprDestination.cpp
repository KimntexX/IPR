#include "IprDestination.h"

#include "IprProtocol.h"
#include "RemoteService.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QFile>
#include <QFileInfo>
#include <QHttpMultiPart>
#include <QJsonDocument>
#include <QNetworkReply>
#include <QRegularExpression>

#include <algorithm>
#include <utility>

namespace {

constexpr qint64 maxJson = 8 * 1024 * 1024;
// Set on a reply that IPR aborts itself (the user cancels): any other cancellation is an expired
// transfer timeout, which Qt before 6.11 reports as OperationCanceledError too.
constexpr char abortedByIpr[] = "iprAborted";

qint64 retryDelay(const QByteArray &header)
{
    bool ok = false;
    const auto seconds = header.toLongLong(&ok);
    if (ok && seconds >= 0)
        return std::min<qint64>(seconds, 86400) * 1000;
    const auto date = QDateTime::fromString(QString::fromLatin1(header), Qt::RFC2822Date);
    if (date.isValid())
        return std::clamp(QDateTime::currentDateTimeUtc().msecsTo(date), qint64(0), qint64(86400000));
    return 60000;
}

QString failure(QNetworkReply &reply, int status, const QJsonObject &data, bool upload)
{
    if (status == 429)
        return QStringLiteral("rate_limited");
    if (status >= 500)
        return upload ? QStringLiteral("delivery_uncertain") : QStringLiteral("server");
    if (status >= 400) {
        const auto code = IprProtocol::errorCode(data);
        if (!code.isEmpty())
            return code;
        switch (status) {
        case 401: return QStringLiteral("invalid_token");
        case 403: return QStringLiteral("folder_forbidden");
        case 413: return QStringLiteral("file_too_large");
        case 415: return QStringLiteral("unsupported_type");
        default: return QStringLiteral("response");
        }
    }
    if (reply.error() == QNetworkReply::NoError)
        return {};
    if (upload)
        return QStringLiteral("delivery_uncertain");
    switch (reply.error()) {
    case QNetworkReply::OperationCanceledError:
        return reply.property(abortedByIpr).toBool() ? QStringLiteral("cancelled") : QStringLiteral("timeout");
    case QNetworkReply::TimeoutError: return QStringLiteral("timeout");
    default: return QStringLiteral("network");
    }
}

struct Upload {
    std::unique_ptr<QHttpMultiPart> body;
    QString error;
};

Upload prepareUpload(const QString &path, const ExportDestination::Account &account,
                     const ExportDestination::CancelFlag &cancel)
{
    const QFileInfo info(path);
    if (!account.uploadTypes.contains(QStringLiteral("image/jpeg"))
        || !QStringList{QStringLiteral("jpg"), QStringLiteral("jpeg")}.contains(info.suffix().toLower())) {
        return {{}, QStringLiteral("unsupported_type")};
    }
    auto file = std::make_unique<QFile>(path);
    if (!file->open(QIODevice::ReadOnly))
        return {{}, QStringLiteral("file_missing")};
    if (file->size() > account.uploadMaxBytes)
        return {{}, QStringLiteral("file_too_large")};
    if (file->peek(3) != QByteArray::fromHex("ffd8ff"))
        return {{}, QStringLiteral("invalid_image")};

    QCryptographicHash hash(QCryptographicHash::Sha256);
    while (!file->atEnd()) {
        if (cancel && cancel->load())
            return {{}, QStringLiteral("cancelled")};
        const auto bytes = file->read(128 * 1024);
        if (bytes.isEmpty())
            return {{}, QStringLiteral("file_missing")};
        hash.addData(bytes);
    }
    if (!file->seek(0))
        return {{}, QStringLiteral("file_missing")};

    auto multipart = std::make_unique<QHttpMultiPart>(QHttpMultiPart::FormDataType);
    QString name = info.fileName();
    static const QRegularExpression unsafe(QStringLiteral("[\"\\\\\\p{C}]"));
    name.replace(unsafe, QStringLiteral("_"));
    QHttpPart data;
    data.setRawHeader("Content-Disposition", "form-data; name=\"file\"; filename=\"" + name.toUtf8() + '"');
    data.setRawHeader("Content-Type", "image/jpeg");
    data.setBodyDevice(file.get());
    file->setParent(multipart.get());
    file.release();
    multipart->append(data);

    QHttpPart checksum;
    checksum.setRawHeader("Content-Disposition", "form-data; name=\"sha256\"");
    checksum.setBody(hash.result().toHex());
    multipart->append(checksum);
    return {std::move(multipart), {}};
}

} // namespace

IprDestination::IprDestination(QObject *parent) : QObject(parent)
{
}

IprDestination::IprDestination(LoopbackForTests options, QObject *parent)
    : QObject(parent), m_timeoutMs(options.timeoutMs), m_loopback(true)
{
}

IprDestination::~IprDestination()
{
    for (auto *reply : m_network.findChildren<QNetworkReply *>())
        disconnect(reply, nullptr, this, nullptr);
    abort();
}

void IprDestination::configure(QUrl base, QByteArray token)
{
    abort();
    m_account.reset();
    m_writable.clear();
    m_base = std::move(base);
    m_token = std::move(token);
    m_requestKey = QCryptographicHash::hash(m_base.toEncoded() + '\n' + m_token,
                                            QCryptographicHash::Sha256);
    for (auto it = m_retry.begin(); it != m_retry.end();) {
        if (it->hasExpired())
            it = m_retry.erase(it);
        else
            ++it;
    }
}

void IprDestination::account(ExportDestination::Receive<ExportDestination::Account> done)
{
    request(m_base, {}, {}, [this, done = std::move(done)](const auto &data, QString error) {
        if (error.isEmpty()) {
            m_account = IprProtocol::readSession(data);
            if (!m_account) {
                const auto version = data.value(QStringLiteral("api_version"));
                error = version.isDouble() && version.toInteger() != 1
                    ? QStringLiteral("version") : QStringLiteral("response");
            } else if (!m_account->scopes.contains(QStringLiteral("upload"))) {
                error = QStringLiteral("insufficient_scope");
            }
        }
        done(m_account.value_or(ExportDestination::Account{}), std::move(error));
    });
}

void IprDestination::folders(ExportDestination::Receive<QList<ExportDestination::Folder>> done)
{
    if (!m_account || !m_account->scopes.contains(QStringLiteral("upload"))) {
        done({}, QStringLiteral("insufficient_scope"));
        return;
    }
    request(m_base.resolved(QUrl(QStringLiteral("folders/"))), {}, {},
            [this, done = std::move(done)](const auto &data, QString error) {
        QList<ExportDestination::Folder> writable;
        m_writable.clear();
        if (error.isEmpty()) {
            const auto response = IprProtocol::readFolders(data, m_base);
            if (!response) {
                error = QStringLiteral("response");
            } else {
                for (const auto &folder : *response) {
                    if (folder.canUpload) {
                        m_writable.insert(folder.id);
                        writable.append(folder);
                    }
                }
            }
        }
        done(std::move(writable), std::move(error));
    });
}

void IprDestination::send(const QString &folder, const QString &jpeg, const ExportDestination::CancelFlag &cancel,
                          ExportDestination::Progress progress, ExportDestination::Receive<qint64> done)
{
    const QUuid id(folder);
    if (!m_account || id.isNull() || !m_writable.contains(folder)) {
        done(0, QStringLiteral("folder_forbidden"));
        return;
    }
    if (cancel && cancel->load()) {
        done(0, QStringLiteral("cancelled"));
        return;
    }
    auto upload = prepareUpload(jpeg, *m_account, cancel);
    if (!upload.body || (cancel && cancel->load())) {
        done(0, upload.error.isEmpty() ? QStringLiteral("cancelled") : upload.error);
        return;
    }
    const auto url = IprProtocol::folderPictures(m_base, id);
    request(url, std::move(upload.body), std::move(progress),
            [done = std::move(done), id](const auto &data, QString error) {
        const auto picture = IprProtocol::readCreatedPicture(data, id);
        if (error.isEmpty() && !picture)
            error = QStringLiteral("delivery_uncertain");
        done(picture.value_or(0), std::move(error));
    });
}

void IprDestination::abort()
{
    for (auto *reply : m_network.findChildren<QNetworkReply *>()) {
        if (!reply->isFinished()) {
            reply->setProperty(abortedByIpr, true);
            reply->abort();
        }
        reply->deleteLater();
    }
}

void IprDestination::request(const QUrl &url, std::unique_ptr<QHttpMultiPart> multipart,
                             ExportDestination::Progress progress, Reply done)
{
    const bool https = m_base.scheme() == QStringLiteral("https")
        || (m_loopback && m_base.scheme() == QStringLiteral("http") && m_base.host() == QStringLiteral("127.0.0.1"));
    const auto destination = IprProtocol::safeUrl(m_base, url.toString(QUrl::FullyEncoded));
    const bool waiting = !m_retry.value(m_requestKey).hasExpired();
    if (!https || destination.isEmpty() || !RemoteService::validToken(QString::fromLatin1(m_token)) || waiting) {
        done({}, waiting ? QStringLiteral("rate_limited") : QStringLiteral("invalid_token"));
        return;
    }

    QNetworkRequest request(destination);
    request.setTransferTimeout(m_timeoutMs);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::SameOriginRedirectPolicy);
    request.setAttribute(QNetworkRequest::CookieLoadControlAttribute, QNetworkRequest::Manual);
    request.setAttribute(QNetworkRequest::CookieSaveControlAttribute, QNetworkRequest::Manual);
    request.setRawHeader("Authorization", "Bearer " + m_token);
    request.setRawHeader("Accept", "application/json");
    const bool upload = bool(multipart);
    auto *form = multipart.get();
    auto *reply = upload ? m_network.post(request, form) : m_network.get(request);
    if (upload)
        multipart.release()->setParent(reply);
    reply->setReadBufferSize(256 * 1024);
    struct Response {
        QByteArray data;
        bool tooBig = false;
    };
    auto response = std::make_shared<Response>();
    connect(reply, &QNetworkReply::readyRead, this, [reply, response] {
        if (reply->bytesAvailable() > maxJson - response->data.size()) {
            response->tooBig = true;
            reply->abort();
        } else {
            response->data.append(reply->readAll());
        }
    });
    if (progress)
        connect(reply, &QNetworkReply::uploadProgress, this, std::move(progress));
    connect(reply, &QNetworkReply::finished, this,
            [this, reply, response, upload, form, key = m_requestKey, done = std::move(done)] {
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if (reply->isOpen() && reply->bytesAvailable() <= maxJson - response->data.size())
            response->data.append(reply->readAll());
        else if (reply->bytesAvailable() > maxJson - response->data.size())
            response->tooBig = true;
        const auto data = QJsonDocument::fromJson(response->data).object();
        if (status == 429)
            m_retry.insert(key, QDeadlineTimer(retryDelay(reply->rawHeader("Retry-After"))));
        // An oversized reply is aborted on purpose: report it as such, not as a timeout.
        auto error = response->tooBig ? (upload ? QStringLiteral("delivery_uncertain") : QStringLiteral("response"))
                                      : failure(*reply, status, data, upload);
        if (error.isEmpty() && (response->tooBig || data.isEmpty() || status != (upload ? 201 : 200)))
            error = upload ? QStringLiteral("delivery_uncertain") : QStringLiteral("response");
        if (form) {
            for (auto *file : form->findChildren<QFile *>(Qt::FindDirectChildrenOnly))
                file->close();
        }
        reply->deleteLater();
        done(data, std::move(error));
    });
}
