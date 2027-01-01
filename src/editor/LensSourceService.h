#ifndef IPR_EDITOR_LENSSOURCESERVICE_H
#define IPR_EDITOR_LENSSOURCESERVICE_H

#include "LensfunDatabase.h"

#include <QNetworkAccessManager>
#include <QObject>
#include <QPointer>
#include <QProcess>
#include <QStringList>
#include <QUrl>

#include <memory>
#include <vector>

class QNetworkReply;

// The "Objectifs" page of the Preferences: which lens profile sources are on this computer, and their
// installation at the user's request. Lensfun's database is downloaded file by file and checked
// against the pinned list. Adobe's DNG Converter is installed by the system's own installer, in its
// window: the user reads and accepts Adobe's terms there. Nothing is fetched before a button is pressed.
class LensSourceService final : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool adobeInstalled READ adobeInstalled NOTIFY stateChanged)
    Q_PROPERTY(bool lensfunInstalled READ lensfunInstalled NOTIFY stateChanged)
    // The installed database is older than the one this IPR offers.
    Q_PROPERTY(bool lensfunOutdated READ lensfunOutdated NOTIFY stateChanged)
    // The database the Windows installer put beside IPR: only the brands chosen there (#89).
    Q_PROPERTY(bool lensfunWithIpr READ lensfunWithIpr NOTIFY stateChanged)
    Q_PROPERTY(QString lensfunDate READ lensfunDate CONSTANT)
    Q_PROPERTY(double lensfunMegabytes READ lensfunMegabytes CONSTANT)
    Q_PROPERTY(QString lensfunNotice READ lensfunNotice CONSTANT)
    // Whether the system can install DNG Converter itself; otherwise the button opens Adobe's page.
    Q_PROPERTY(bool adobeInstallable READ adobeInstallable CONSTANT)
    // "", "adobe" or "lensfun": what is being installed.
    Q_PROPERTY(QString task READ task NOTIFY stateChanged)
    Q_PROPERTY(double progress READ progress NOTIFY progressChanged)
    Q_PROPERTY(QString message READ message NOTIFY stateChanged)

public:
    // What is fetched and run; replaced in the tests, which neither download nor install.
    struct Setup
    {
        LensfunDatabase::Release lensfun;
        QStringList adobeInstaller;   // program, then its arguments; empty when the system has none
        QUrl adobePage;
    };
    static Setup systemSetup();

    explicit LensSourceService(QObject *parent = nullptr);
    explicit LensSourceService(Setup setup, QObject *parent = nullptr);
    ~LensSourceService() override;

    bool adobeInstalled() const { return m_adobe; }
    bool lensfunInstalled() const { return !m_lensfun.isEmpty(); }
    bool lensfunOutdated() const { return lensfunInstalled() && m_lensfun != m_setup.lensfun.commit; }
    bool lensfunWithIpr() const { return m_lensfunWithIpr; }
    QString lensfunDate() const { return m_setup.lensfun.date; }
    double lensfunMegabytes() const { return double(m_setup.lensfun.bytes) / 1e6; }
    QString lensfunNotice() const;
    bool adobeInstallable() const { return !m_setup.adobeInstaller.isEmpty(); }
    QString task() const { return m_task; }
    double progress() const { return m_progress; }
    QString message() const { return m_message; }

    // Looks again at what is installed, for example when the page opens.
    Q_INVOKABLE void refresh();
    Q_INVOKABLE void installLensfun();
    // Starts the system's installer, or opens Adobe's page where there is none.
    Q_INVOKABLE void installAdobe();
    Q_INVOKABLE void openAdobePage();
    // Stops the download; Adobe's installer is stopped in its own window.
    Q_INVOKABLE void cancel();

signals:
    void stateChanged();
    void progressChanged();

private:
    void startFile();
    void fileFinished();
    static QString refused(const LensfunDatabase::File &file);
    void finish(const QString &message);
    void adobeFinished(int code, QProcess::ExitStatus status);

    const Setup m_setup;
    QNetworkAccessManager m_network;
    QPointer<QNetworkReply> m_reply;
    std::vector<QByteArray> m_contents;
    qint64 m_received = 0;             // of the files already whole
    std::unique_ptr<QProcess> m_installer;
    bool m_adobe = false;
    QString m_lensfun;                 // the installed commit
    bool m_lensfunWithIpr = false;
    QString m_task, m_message;
    double m_progress = 0;
};

#endif // IPR_EDITOR_LENSSOURCESERVICE_H
