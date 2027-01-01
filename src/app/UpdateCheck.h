#ifndef IPR_APP_UPDATECHECK_H
#define IPR_APP_UPDATECHECK_H

#include <QByteArray>
#include <QDateTime>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QStringList>
#include <QUrl>

#include <optional>

class QNetworkAccessManager;
class QNetworkReply;
class UiPreferences;

// Whether a newer IPR exists (#36): the site's updates/latest.json, a static file, read at most once
// a day when the user agreed, or on demand. The request carries nothing about the user: no
// identifier, no version, no camera, no usage. A broken or unreachable file never stops IPR.
namespace UpdateCheck {

inline constexpr char FeedUrl[] = "https://ipr.drive-photo.fr/updates/latest.json";
inline constexpr qint64 LargestFeed = 1024 * 1024;

struct Offer
{
    QString version;
    QUrl notes;
    QUrl downloadFrench, downloadEnglish;
};

// The newest release of a channel ("stable", "beta"); nothing for a damaged file, an unknown
// schema or a missing channel. Only https addresses are kept.
std::optional<Offer> parse(const QByteArray &json, const QString &channel, QString *error = nullptr);
// The numeric release, 1.4.244 for "1.4.244", "v1.4.244", "0.9.211-beta" or "1.4.244+dev.3";
// nothing for anything else.
std::optional<QList<int>> release(const QString &label);
// Whether offered is newer than running; false when either is not a release.
bool newer(const QString &offered, const QString &running);
// Whether a day has passed since the last check, or it never happened or lies in the future.
bool due(const QDateTime &last, const QDateTime &now);

}

// The check and what follows it, for QML: the preference asked at the first start, the notice, and
// the maintenance tool of the Windows installer that installs the update or changes the components.
class UpdateService : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool enabled READ enabled WRITE setEnabled NOTIFY stateChanged)
    // The first start asked the question.
    Q_PROPERTY(bool asked READ asked NOTIFY stateChanged)
    Q_PROPERTY(bool checking READ checking NOTIFY stateChanged)
    Q_PROPERTY(bool available READ available NOTIFY stateChanged)
    Q_PROPERTY(QString currentVersion READ currentVersion CONSTANT)
    Q_PROPERTY(QString latestVersion READ latestVersion NOTIFY stateChanged)
    Q_PROPERTY(QUrl notesUrl READ notesUrl NOTIFY stateChanged)
    // What the last check found, said for the window that asked.
    Q_PROPERTY(QString message READ message NOTIFY stateChanged)
    // IPR came from the installer: its maintenance tool installs updates and components.
    Q_PROPERTY(bool managed READ managed CONSTANT)
    // Adobe's profiles were chosen in the installer and IPR has not offered them yet.
    Q_PROPERTY(bool adobeRequested READ adobeRequested NOTIFY stateChanged)

public:
    UpdateService(UiPreferences &preferences, const QString &applicationDirectory, const QString &currentVersion,
                  const QUrl &feed = QUrl(QString::fromLatin1(UpdateCheck::FeedUrl)), QObject *parent = nullptr);
    ~UpdateService() override;

    bool enabled() const;
    void setEnabled(bool enabled);
    bool asked() const;
    bool checking() const { return !m_reply.isNull(); }   // isNull: QNetworkReply stays incomplete here
    bool available() const { return m_available; }
    QString currentVersion() const { return m_currentVersion; }
    QString latestVersion() const { return m_offer.version; }
    QUrl notesUrl() const { return m_offer.notes; }
    QString message() const { return m_message; }
    bool managed() const { return !m_maintenanceTool.isEmpty(); }
    bool adobeRequested() const;

    // At start: checks when the user agreed and a day has passed.
    Q_INVOKABLE void checkIfDue();
    // On demand, from the Help menu.
    Q_INVOKABLE void check();
    // The download: the maintenance tool's updater where there is one, else the site's page in the
    // interface's language. False when nothing could start.
    Q_INVOKABLE bool install(const QString &language);
    // The maintenance tool, to add or remove components.
    Q_INVOKABLE bool manageComponents();
    Q_INVOKABLE void dismissAdobe();

signals:
    void stateChanged();
    // The maintenance tool started: IPR closes so that it can replace its files.
    void maintenanceStarted();
    // A check ended; manual is true when the user asked for it.
    void checkFinished(bool manual);

private:
    void start(bool manual);
    void finished();
    bool startMaintenance(const QStringList &arguments);

    UiPreferences &m_preferences;
    QString m_currentVersion;
    QUrl m_feed;
    QString m_installationFolder;
    QString m_maintenanceTool;
    QStringList m_components;
    QNetworkAccessManager *m_network = nullptr;
    QPointer<QNetworkReply> m_reply;
    bool m_manual = false;
    bool m_available = false;
    UpdateCheck::Offer m_offer;
    QString m_message;
};

#endif // IPR_APP_UPDATECHECK_H
