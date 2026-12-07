#ifndef IPR_REMOTE_REMOTESOURCES_H
#define IPR_REMOTE_REMOTESOURCES_H

#include <QObject>
#include <QThread>
#include <QUrl>
#include <QVariantList>

#include "CredentialStore.h"
#include "RemoteService.h"

#include <functional>

class ImageListModel;
class RemoteClient;

class RemoteSources final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantList accounts READ accounts NOTIFY accountsChanged)
    Q_PROPERTY(QVariantList folders READ folders NOTIFY foldersChanged)
    Q_PROPERTY(QString account READ account NOTIFY accountChanged)
    Q_PROPERTY(QString message READ message NOTIFY messageChanged)
    Q_PROPERTY(bool active READ active NOTIFY activeChanged)
    Q_PROPERTY(bool downloading READ downloading NOTIFY transferChanged)
    Q_PROPERTY(double progress READ progress NOTIFY transferChanged)
    Q_PROPERTY(QString serviceAddress READ serviceAddress CONSTANT)
    Q_PROPERTY(QVariantList services READ services CONSTANT)

public:
    RemoteSources(ImageListModel &images, const QString &cacheRoot, const QString &settingsFile);
    struct LoopbackForTests {
        CredentialStore::Vault vault;
        int timeoutMs = 1000;
    };
    RemoteSources(ImageListModel &images, const QString &cacheRoot, const QString &settingsFile,
                  LoopbackForTests options);
    ~RemoteSources() override;

    QVariantList accounts() const { return m_accounts; }
    QVariantList folders() const { return m_folders; }
    QString account() const { return m_account; }
    QString message() const;
    bool active() const { return m_active; }
    bool downloading() const { return m_downloading; }
    double progress() const { return m_progress; }
    QString serviceAddress() const { return m_serviceAddress; }
    QVariantList services() const;

    Q_INVOKABLE void connectAccount(const QString &address, const QString &token);
    Q_INVOKABLE void selectAccount(const QString &key);
    Q_INVOKABLE void removeAccount(const QString &key);
    Q_INVOKABLE void selectFolder(const QString &id);
    Q_INVOKABLE void openPhoto(const QString &id);
    Q_INVOKABLE void requestThumbnail(const QString &id);
    Q_INVOKABLE void cancelDownload();
    Q_INVOKABLE void leave();

    void setCacheLimit(qint64 bytes);

signals:
    void accountsChanged();
    void foldersChanged();
    void accountChanged();
    void messageChanged();
    void activeChanged();
    void transferChanged();
    void fileReady(const QUrl &file);

private:
    class Worker;
    RemoteSources(ImageListModel &images, const QString &cacheRoot, const QString &settingsFile,
                  CredentialStore::Vault vault, int loopbackTimeout);
    void send(std::function<void(Worker &)> task);
    void showMessage(const QString &code);
    void transfer(bool downloading, double fraction);
    void setActive(bool active);

    ImageListModel &m_images;
    QThread m_thread;
    Worker *m_worker;
    QVariantList m_accounts;
    QVariantList m_folders;
    QString m_account;
    QString m_code;
    QString m_serviceAddress;
    QList<RemoteService::Definition> m_services;
    const bool m_loopback;
    quint64 m_revision = 0;
    bool m_active = false;
    bool m_downloading = false;
    double m_progress = -1;
};

#endif // IPR_REMOTE_REMOTESOURCES_H
