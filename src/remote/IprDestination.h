#ifndef IPR_REMOTE_IPRDESTINATION_H
#define IPR_REMOTE_IPRDESTINATION_H

#include "ExportDestination.h"

#include <QDeadlineTimer>
#include <QHash>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QSet>

#include <optional>

class QHttpMultiPart;

class IprDestination final : public QObject, public ExportDestination::Client {
public:
    explicit IprDestination(QObject *parent = nullptr);
    struct LoopbackForTests {
        int timeoutMs = 1000;
    };
    explicit IprDestination(LoopbackForTests options, QObject *parent = nullptr);
    ~IprDestination() override;

    void configure(QUrl base, QByteArray token) override;
    void account(ExportDestination::Receive<ExportDestination::Account> done) override;
    void folders(ExportDestination::Receive<QList<ExportDestination::Folder>> done) override;
    void send(const QString &folder, const QString &jpeg, const ExportDestination::CancelFlag &cancel,
              ExportDestination::Progress progress, ExportDestination::Receive<qint64> done) override;
    void abort() override;

private:
    using Reply = ExportDestination::Receive<QJsonObject>;
    void request(const QUrl &url, std::unique_ptr<QHttpMultiPart> body,
                 ExportDestination::Progress progress, Reply done);

    QNetworkAccessManager m_network;
    QUrl m_base;
    QByteArray m_token;
    QByteArray m_requestKey;
    QHash<QByteArray, QDeadlineTimer> m_retry;
    std::optional<ExportDestination::Account> m_account;
    QSet<QString> m_writable;
    int m_timeoutMs = 30000;
    bool m_loopback = false;
};

#endif // IPR_REMOTE_IPRDESTINATION_H
