#ifndef IPR_EDITOR_NOISEQUALIFICATIONSERVICE_H
#define IPR_EDITOR_NOISEQUALIFICATIONSERVICE_H

#include "NoiseAssistant.h"
#include "NoiseProfiles.h"

#include <QFuture>
#include <QObject>
#include <QUrl>
#include <QVariantList>
#include <QVariantMap>

#include <atomic>
#include <exception>
#include <functional>
#include <optional>
#include <vector>

// The camera qualification assistant of the Preferences menu: a session folder is planned (each
// RAW read, hashed and given its role), then measured and fitted into a report the user keeps as a
// local noise profile, exports, or turns into a public contribution. One task runs at a time on a
// worker thread; cancelling stops it between two files, and the destructor waits for it.
class NoiseQualificationService final : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool busy READ busy NOTIFY stateChanged)
    // "" (choose a folder), "planning", "planned", "measuring", "measured"
    Q_PROPERTY(QString stage READ stage NOTIFY stateChanged)
    Q_PROPERTY(double progress READ progress NOTIFY progressChanged)
    Q_PROPERTY(QString folder READ folder NOTIFY stateChanged)
    // reason, camera, format, mode, files, excluded [{name, reason}],
    // isos [{iso, ready, reasons, darkPairs, darkReserved, flatLevels, flatReserved}], ready (ISO count)
    Q_PROPERTY(QVariantMap plan READ plan NOTIFY stateChanged)
    // status, saved, isos [{iso, qualified, reasons, white, slopes [4], reads [4],
    // retakes [{first, second, reason, detail, unevenLight}], unevenKept (pairs measured with that warning)}]
    Q_PROPERTY(QVariantMap result READ result NOTIFY stateChanged)
    Q_PROPERTY(QString message READ message NOTIFY stateChanged)
    // [{name, camera, mode, isos, status, enabled}]
    Q_PROPERTY(QVariantList profiles READ profiles NOTIFY profilesChanged)
    Q_PROPERTY(QStringList profileProblems READ profileProblems NOTIFY profilesChanged)
    // The shipped catalogue: [{camera, mode, isos}]
    Q_PROPERTY(QVariantList catalogue READ catalogue CONSTANT)
    Q_PROPERTY(QString profileFolder READ profileFolder CONSTANT)

public:
    explicit NoiseQualificationService(QObject *parent = nullptr);
    // The reader, profile folder and shipped catalogue given for the tests.
    NoiseQualificationService(NoiseAssistant::Read read, const QString &profileFolder, const QString &cataloguePath,
                              QObject *parent = nullptr);
    ~NoiseQualificationService() override;

    bool busy() const;
    QString stage() const { return m_stage; }
    double progress() const { return m_progress; }
    QString folder() const { return m_folder; }
    QVariantMap plan() const { return m_planView; }
    QVariantMap result() const { return m_resultView; }
    QString message() const { return m_message; }
    QVariantList profiles() const { return m_profileView; }
    QStringList profileProblems() const { return m_profileProblems; }
    QVariantList catalogue() const { return m_catalogue; }
    QString profileFolder() const { return m_profileFolder; }

    Q_INVOKABLE void planFolder(const QUrl &folder);
    Q_INVOKABLE void qualify();
    Q_INVOKABLE void cancel();
    // Back to the choice of a folder; refused while a task runs.
    Q_INVOKABLE void reset();
    // The measured report as an enabled local profile.
    Q_INVOKABLE bool saveProfile();
    Q_INVOKABLE bool exportReport(const QUrl &file);
    Q_INVOKABLE bool exportContribution(const QUrl &file);
    Q_INVOKABLE bool importProfile(const QUrl &file);
    Q_INVOKABLE bool exportProfile(int index, const QUrl &file);
    Q_INVOKABLE bool setProfileEnabled(int index, bool enabled);
    Q_INVOKABLE bool removeProfile(int index);
    Q_INVOKABLE void refreshProfiles();

signals:
    void stateChanged();
    void progressChanged();
    void profilesChanged();

private:
    void setStage(const QString &stage, const QString &message);
    void setProgress(double progress);
    void post(std::function<void()> work);
    static QString failureMessage(const std::exception_ptr &failure);
    void start(std::function<void()> work, const QString &stageAfterFailure);
    bool writeFile(const QUrl &file, const QByteArray &data);

    NoiseAssistant::Read m_read;
    QString m_profileFolder;
    QString m_stage;
    double m_progress = 0.0;
    QString m_folder;
    QString m_message;
    std::optional<NoiseAssistant::Session> m_session;
    std::optional<NoiseReport::Report> m_report;
    bool m_saved = false;
    QVariantMap m_planView;
    QVariantMap m_resultView;
    std::vector<NoiseProfiles::Entry> m_profiles;
    QVariantList m_profileView;
    QStringList m_profileProblems;
    QVariantList m_catalogue;
    std::atomic_bool m_cancel{false};
    QFuture<void> m_task;
};

#endif // IPR_EDITOR_NOISEQUALIFICATIONSERVICE_H
