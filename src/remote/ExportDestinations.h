#ifndef IPR_REMOTE_EXPORTDESTINATIONS_H
#define IPR_REMOTE_EXPORTDESTINATIONS_H

#include "CredentialStore.h"
#include "ExportDestination.h"
#include "RemoteService.h"

#include <QObject>
#include <QThread>
#include <QVariantList>

class ImageEditor;
class QTemporaryDir;

class ExportDestinations final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantList accounts READ accounts NOTIFY accountsChanged)
    Q_PROPERTY(QVariantList services READ services CONSTANT)
    Q_PROPERTY(QVariantList folders READ folders NOTIFY foldersChanged)
    Q_PROPERTY(QString selectedAccount READ selectedAccount NOTIFY foldersChanged)
    Q_PROPERTY(QStringList selectedFolders READ selectedFolders NOTIFY selectionChanged)
    // The photos to send: {name, url}; url is empty for the open photo, which is exported from memory.
    Q_PROPERTY(QVariantList photos READ photos NOTIFY photosChanged)
    Q_PROPERTY(QString accountMessage READ accountMessage NOTIFY accountsChanged)
    Q_PROPERTY(QString message READ message NOTIFY changed)
    Q_PROPERTY(QStringList failures READ failures NOTIFY changed)
    Q_PROPERTY(QVariantList folderLinks READ folderLinks NOTIFY changed)
    Q_PROPERTY(QString folderName READ folderName NOTIFY changed)
    Q_PROPERTY(int photoNumber READ photoNumber NOTIFY changed)
    Q_PROPERTY(QString photo READ photo NOTIFY changed)
    Q_PROPERTY(int total READ total NOTIFY changed)
    Q_PROPERTY(qint64 completed READ completed NOTIFY changed)
    Q_PROPERTY(double progress READ progress NOTIFY changed)
    Q_PROPERTY(bool configuring READ configuring NOTIFY accountsChanged)
    Q_PROPERTY(bool loading READ loading NOTIFY foldersChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(bool cancelling READ cancelling NOTIFY changed)
    Q_PROPERTY(bool finished READ finished NOTIFY changed)

public:
    ExportDestinations(ImageEditor &editor, const QString &settingsFile);
    struct LoopbackForTests {
        CredentialStore::Vault vault;
        QString scratch;
        int timeoutMs = 1000;
    };
    ExportDestinations(ImageEditor &editor, const QString &settingsFile, LoopbackForTests options);
    ~ExportDestinations() override;

    QVariantList accounts() const { return m_accounts; }
    QVariantList services() const;
    QVariantList folders() const { return m_folders; }
    QString selectedAccount() const { return m_selectedAccount; }
    QStringList selectedFolders() const { return m_selectedFolders; }
    QStringList photoNames() const { return m_photoNames; }
    QVariantList photos() const;
    QString accountMessage() const;
    QString message() const;
    QStringList failures() const { return m_failures; }
    QVariantList folderLinks() const { return m_folderLinks; }
    QString folderName() const { return m_folderName; }
    int photoNumber() const { return m_photoIndex + 1; }
    QString photo() const { return m_photo; }
    int total() const { return int(m_files.size()); }
    qint64 completed() const { return m_completed; }
    double progress() const { return m_progress; }
    bool configuring() const { return m_configuring; }
    bool loading() const { return m_loading; }
    bool busy() const { return m_busy; }
    bool cancelling() const { return m_cancelling; }
    bool finished() const { return m_finished; }

    Q_INVOKABLE void connectAccount(const QString &address, const QString &token);
    Q_INVOKABLE void removeAccount(const QString &key);
    Q_INVOKABLE void prepare(bool selection, int quality, const QUrl &target = {});
    // Prepares the sending of JPEG files already rendered, such as the pages of a carousel.
    Q_INVOKABLE void prepareFiles(const QStringList &jpegs);
    Q_INVOKABLE void selectAccount(const QString &key);
    Q_INVOKABLE void setFolderSelected(const QString &folder, bool selected);
    Q_INVOKABLE void sendSelected();
    Q_INVOKABLE void cancel();

signals:
    void accountsChanged();
    void foldersChanged();
    void selectionChanged();
    void photosChanged();
    void changed();

private:
    class Worker;
    ExportDestinations(ImageEditor &editor, const QString &settingsFile, CredentialStore::Vault vault,
                       QString scratch, int loopbackTimeout);
    void dispatch(std::function<void(Worker &)> operation);
    void reset(int quality);
    void choosePhotos();
    void exportNext();
    void exported(const QString &path, const QString &error);
    void sendToNextFolder();
    void uploadFinished(const QString &error);
    void photoExportFailed(const QString &error);
    void advancePhoto();
    void finish();

    ImageEditor &m_editor;
    QList<RemoteService::Definition> m_services;
    const QString m_scratch;
    const bool m_loopback;
    QThread m_thread;
    Worker *m_worker;
    QVariantList m_accounts;
    QVariantList m_folders;
    QStringList m_files;
    QStringList m_photoNames;
    QStringList m_selectedFolders;
    struct Destination {
        QString id;
        QString label;
    };
    QList<Destination> m_targets;
    QVariantList m_folderLinks;
    QStringList m_failures;
    QString m_selectedAccount;
    QString m_accountError;
    QString m_error;
    QString m_photo;
    QString m_folderName;
    QString m_exportPath;
    std::shared_ptr<QTemporaryDir> m_directory;
    ExportDestination::CancelFlag m_cancel;
    quint64 m_revision = 0;
    int m_quality = 90;
    int m_photoIndex = 0;
    int m_folderIndex = 0;
    qint64 m_completed = 0;
    qint64 m_sent = 0;
    double m_progress = -1;
    bool m_exportFromFiles = false;
    bool m_prerendered = false;
    bool m_configuring = false;
    bool m_loading = false;
    bool m_busy = false;
    bool m_rendering = false;
    bool m_cancelling = false;
    bool m_finished = false;
};

#endif // IPR_REMOTE_EXPORTDESTINATIONS_H
