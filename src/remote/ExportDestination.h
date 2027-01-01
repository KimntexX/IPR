#ifndef IPR_REMOTE_EXPORTDESTINATION_H
#define IPR_REMOTE_EXPORTDESTINATION_H

#include <QList>
#include <QStringList>
#include <QUrl>

#include <atomic>
#include <functional>
#include <memory>

namespace ExportDestination {

struct Account {
    qint64 userId;
    QString userName;
    qsizetype pageMax;
    qint64 uploadMaxBytes;
    int requestsPerMinute;
    QStringList scopes;
    QStringList uploadTypes;
};

struct Folder {
    QString id;   // the drive's own identifier, opaque to IPR
    QString name;
    QString owner;
    bool canUpload;
    QUrl webUrl;
};

template<typename T>
using Receive = std::function<void(T value, QString error)>;

using CancelFlag = std::shared_ptr<std::atomic_bool>;
using Progress = std::function<void(qint64 sent, qint64 total)>;

// What IPR asks of a drive to send photos to it: one implementation per protocol
// (RemoteService::Protocol), created by ExportDestinations for the accounts using it.
class Client {
public:
    virtual ~Client() = default;
    virtual void configure(QUrl base, QByteArray token) = 0;
    virtual void account(Receive<Account> done) = 0;
    virtual void folders(Receive<QList<Folder>> done) = 0;
    virtual void send(const QString &folder, const QString &jpeg, const CancelFlag &cancel,
                      Progress progress, Receive<qint64> done) = 0;
    virtual void abort() = 0;
};

} // namespace ExportDestination

#endif // IPR_REMOTE_EXPORTDESTINATION_H
