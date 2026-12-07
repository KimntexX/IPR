#include "RemoteClient.h"

#include "IprProtocol.h"
#include "RemoteService.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QJsonDocument>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QVariant>

#include <algorithm>
#include <utility>

namespace {

constexpr qsizetype maxJson = 8 * 1024 * 1024;
constexpr qint64 readBlock = 64 * 1024;

struct Body {
    std::shared_ptr<RemoteCache::Download> transfer;
    QByteArray json;
    QString error;
    bool started = false;
};

int statusOf(QNetworkReply &reply)
{
    return reply.attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
}

void consume(QNetworkReply &reply, Body &body)
{
    const int status = statusOf(reply);
    if (status >= 300 && status < 400) {
        while (reply.bytesAvailable())
            reply.read(readBlock);
        return;
    }
    const bool success = status >= 200 && status < 300;
    if (body.transfer && success && !body.started) {
        bool ok = false;
        const auto length = reply.header(QNetworkRequest::ContentLengthHeader).toLongLong(&ok);
        if (!ok || length <= 0)
            body.error = QStringLiteral("incomplete");
        else if (!body.transfer->begin(length))
            body.error = QStringLiteral("storage");
        else
            body.started = true;
    }
    while (reply.bytesAvailable() && body.error.isEmpty()) {
        const auto bytes = reply.read(readBlock);
        if (bytes.isEmpty())
            break;
        if (body.transfer && success) {
            if (!body.transfer->write(bytes))
                body.error = QStringLiteral("storage");
        } else if (bytes.size() > maxJson - body.json.size()) {
            body.error = QStringLiteral("response");
        } else {
            body.json.append(bytes);
        }
    }
}

QString failure(QNetworkReply &reply, int status, const QJsonObject &data)
{
    if (status == 429)
        return QStringLiteral("rate_limited");
    if (status >= 500)
        return QStringLiteral("server");
    if (status >= 400) {
        const auto code = IprProtocol::errorCode(data);
        if (!code.isEmpty())
            return code;
        return status == 401 ? QStringLiteral("invalid_token") : QStringLiteral("response");
    }
    switch (reply.error()) {
    case QNetworkReply::NoError: return {};
    case QNetworkReply::OperationCanceledError: return QStringLiteral("cancelled");
    case QNetworkReply::TimeoutError: return QStringLiteral("timeout");
    default: return QStringLiteral("network");
    }
}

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

} // namespace

RemoteClient::RemoteClient(QObject *parent) : QObject(parent)
{
}

RemoteClient::RemoteClient(LoopbackForTests options, QObject *parent)
    : QObject(parent), m_timeoutMs(options.timeoutMs), m_loopback(true)
{
}

RemoteClient::~RemoteClient()
{
    for (auto *reply : m_manager.findChildren<QNetworkReply *>())
        disconnect(reply, nullptr, this, nullptr);
    cancelAll();
}

void RemoteClient::configure(QUrl base, QByteArray token)
{
    cancelAll();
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

void RemoteClient::get(const QUrl &url, Completion complete)
{
    request(url, {}, std::move(complete), {});
}

QPointer<QNetworkReply> RemoteClient::getFile(const QUrl &url,
                                            std::shared_ptr<RemoteCache::Download> transfer,
                                            Completion complete, Progress progress)
{
    if (!transfer) {
        complete({{}, QStringLiteral("storage")});
        return {};
    }
    return request(url, std::move(transfer), std::move(complete), std::move(progress));
}

void RemoteClient::cancelAll()
{
    for (auto *reply : m_manager.findChildren<QNetworkReply *>()) {
        if (!reply->isFinished())
            reply->abort();
        reply->deleteLater();
    }
}

QPointer<QNetworkReply> RemoteClient::request(const QUrl &url,
                                            std::shared_ptr<RemoteCache::Download> transfer,
                                            Completion complete, Progress progress)
{
    const bool supported = m_base.scheme() == QStringLiteral("https")
        || (m_loopback && m_base.scheme() == QStringLiteral("http")
            && m_base.host() == QStringLiteral("127.0.0.1"));
    const auto destination = IprProtocol::safeUrl(m_base, url.toString(QUrl::FullyEncoded));
    const bool waiting = !m_retry.value(m_requestKey).hasExpired();
    if (!supported || destination.isEmpty() || !RemoteService::validToken(QString::fromLatin1(m_token))
        || waiting) {
        transfer.reset();
        complete({{}, waiting ? QStringLiteral("rate_limited") : QStringLiteral("response")});
        return {};
    }

    QNetworkRequest request(destination);
    request.setTransferTimeout(m_timeoutMs);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::SameOriginRedirectPolicy);
    request.setAttribute(QNetworkRequest::CookieLoadControlAttribute, QNetworkRequest::Manual);
    request.setAttribute(QNetworkRequest::CookieSaveControlAttribute, QNetworkRequest::Manual);
    request.setRawHeader("Authorization", "Bearer " + m_token);
    request.setRawHeader("Accept", transfer ? "*/*" : "application/json");
    request.setRawHeader("Accept-Encoding", "identity");

    auto *reply = m_manager.get(request);
    reply->setReadBufferSize(256 * 1024);
    auto body = std::make_shared<Body>();
    body->transfer = std::move(transfer);
    connect(reply, &QNetworkReply::readyRead, this, [reply, body] {
        consume(*reply, *body);
        if (!body->error.isEmpty())
            reply->abort();
    });
    if (progress)
        connect(reply, &QNetworkReply::downloadProgress, this, std::move(progress));
    connect(reply, &QNetworkReply::finished, this,
            [this, reply, body, key = m_requestKey, complete = std::move(complete)] {
        if (reply->isOpen() && body->error.isEmpty())
            consume(*reply, *body);
        const auto status = statusOf(*reply);
        if (status == 429)
            m_retry.insert(key, QDeadlineTimer(retryDelay(reply->rawHeader("Retry-After"))));
        Result result;
        if (!body->error.isEmpty()) {
            result.error = body->error;
        } else {
            result.data = QJsonDocument::fromJson(body->json).object();
            result.error = failure(*reply, status, result.data);
            if (result && (status < 200 || status >= 300))
                result.error = QStringLiteral("response");
            if (result && body->transfer && !body->transfer->complete())
                result.error = QStringLiteral("incomplete");
            if (result && !body->transfer && result.data.isEmpty())
                result.error = QStringLiteral("response");
        }
        body->transfer.reset();
        reply->deleteLater();
        complete(std::move(result));
    });
    return reply;
}
