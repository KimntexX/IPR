#ifndef IPR_REMOTE_REMOTECLIENT_H
#define IPR_REMOTE_REMOTECLIENT_H

#include "RemoteCache.h"

#include <QDeadlineTimer>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QPointer>

#include <functional>

class RemoteClient final : public QObject {
    Q_OBJECT

public:
    struct Result {
        QJsonObject data;
        QString error;
        explicit operator bool() const { return error.isEmpty(); }
    };

    using Completion = std::function<void(Result)>;
    using Progress = std::function<void(qint64, qint64)>;

    explicit RemoteClient(QObject *parent = nullptr);
    struct LoopbackForTests {
        int timeoutMs = 1000;
    };
    explicit RemoteClient(LoopbackForTests options, QObject *parent = nullptr);
    ~RemoteClient() override;

    void configure(QUrl base, QByteArray token);
    void get(const QUrl &url, Completion complete);
    QPointer<QNetworkReply> getFile(const QUrl &url,
                                   std::shared_ptr<RemoteCache::Download> transfer,
                                   Completion complete, Progress progress = {});
    void cancelAll();

private:
    QPointer<QNetworkReply> request(const QUrl &url,
                                    std::shared_ptr<RemoteCache::Download> transfer,
                                    Completion complete, Progress progress);

    QNetworkAccessManager m_manager;
    QUrl m_base;
    QByteArray m_token;
    QByteArray m_requestKey;
    QHash<QByteArray, QDeadlineTimer> m_retry;
    int m_timeoutMs = 30000;
    bool m_loopback = false;
};

#endif // IPR_REMOTE_REMOTECLIENT_H
