#include "NoiseQualificationService.h"

#include "NoiseLaw.h"
#include "RawDecoder.h"
#include "UserMessage.h"

#include <QDateTime>
#include <QFileInfo>
#include <QHash>
#include <QSaveFile>
#include <QThread>
#include <QThreadPool>
#include <QUnhandledException>
#include <QtConcurrent>

#include <algorithm>
#include <exception>
#include <new>
#include <numeric>
#include <utility>

namespace {

// RAW files read at once while planning: each holds the LibRaw data and a copy of the mosaic
// (some 130 MB for 24 Mpx), and the interface keeps its share of the processor.
int readThreads()
{
    return std::clamp(QThread::idealThreadCount() / 2, 1, 4);
}

QString cameraName(const NoiseReport::Camera &camera)
{
    return (camera.make + QLatin1Char(' ') + camera.model).trimmed();
}

QString localPath(const QUrl &url)
{
    return url.isLocalFile() ? url.toLocalFile() : url.toString();
}

QVariantMap planView(const NoiseAssistant::Session &session)
{
    const NoiseSession::Plan &plan = session.plan;
    QVariantList excluded;
    for (const auto &row : plan.files)
        if (row.role == QStringLiteral("excluded"))
            excluded.append(QVariantMap{{"name", row.name}, {"reason", row.reason}});
    QVariantList isos;
    int ready = 0;
    for (const auto &iso : plan.isos) {
        ready += iso.reasons.isEmpty() ? 1 : 0;
        isos.append(QVariantMap{{"iso", iso.iso},
                                {"ready", iso.reasons.isEmpty()},
                                {"reasons", iso.reasons},
                                {"darkPairs", int(iso.darkFit.size())},
                                {"darkReserved", int(iso.darkReserved.size())},
                                {"flatLevels", int(iso.flatFit.size())},
                                {"flatReserved", int(iso.flatReserved.size())}});
    }
    return {{"reason", plan.reason},
            {"camera", cameraName(session.camera)},
            {"format", session.raw.format},
            {"mode", session.raw.mode},
            {"files", int(plan.files.size())},
            {"excluded", excluded},
            {"isos", isos},
            {"ready", ready}};
}

QVariantMap resultView(const NoiseReport::Report &report, const std::vector<NoiseAssistant::PairIssue> &issues)
{
    // By ISO: the pairs to take again, and the number of pairs kept although unevenly lit.
    QHash<int, QVariantList> retakes;
    QHash<int, int> unevenKept;
    for (const auto &issue : issues) {
        if (issue.reason.isEmpty())
            ++unevenKept[issue.iso];
        else
            retakes[issue.iso].append(QVariantMap{{"first", issue.first}, {"second", issue.second}, {"reason", issue.reason},
                                                  {"detail", issue.detail}, {"unevenLight", issue.unevenLight}});
    }
    QVariantList isos;
    for (const auto &iso : report.qualified) {
        QVariantList slopes, reads;
        for (const auto &law : iso.positions) {
            slopes.append(law.shotSlope);
            reads.append(law.readVariance);
        }
        isos.append(QVariantMap{{"iso", iso.iso}, {"qualified", true}, {"reasons", QStringList()},
                                {"white", iso.white}, {"slopes", slopes}, {"reads", reads},
                                {"retakes", retakes.value(iso.iso)}, {"unevenKept", unevenKept.value(iso.iso)}});
    }
    for (const auto &iso : report.rejected)
        isos.append(QVariantMap{{"iso", iso.iso}, {"qualified", false}, {"reasons", iso.reasons},
                                {"retakes", retakes.value(iso.iso)}, {"unevenKept", unevenKept.value(iso.iso)}});
    std::sort(isos.begin(), isos.end(), [](const QVariant &a, const QVariant &b) {
        return a.toMap().value("iso").toInt() < b.toMap().value("iso").toInt();
    });
    return {{"status", report.status}, {"saved", false}, {"isos", isos}};
}

QVariantList catalogueView(const QString &path)
{
    QVariantList cameras;
    QString reason;
    const auto catalog = NoiseLaw::loadCatalog(path, &reason);
    if (!catalog)
        return cameras;
    for (const auto &camera : catalog->cameras) {
        QStringList isos;
        for (const auto &iso : camera.isos)
            isos.append(QString::number(iso.iso));
        cameras.append(QVariantMap{{"camera", (camera.make + QLatin1Char(' ') + camera.model).trimmed()},
                                   {"mode", camera.mode},
                                   {"isos", isos.join(QStringLiteral(", "))}});
    }
    return cameras;
}

} // namespace

NoiseQualificationService::NoiseQualificationService(QObject *parent)
    : NoiseQualificationService(
          [](const QString &path, QString *reason) { return RawDecoder::readSensor(path, reason); },
          NoiseProfiles::defaultFolder(), QStringLiteral(":/config/noise-laws.json"), parent)
{
}

NoiseQualificationService::NoiseQualificationService(NoiseAssistant::Read read, const QString &profileFolder,
                                                     const QString &cataloguePath, QObject *parent)
    : QObject(parent), m_read(std::move(read)), m_profileFolder(profileFolder), m_catalogue(catalogueView(cataloguePath))
{
    refreshProfiles();
}

NoiseQualificationService::~NoiseQualificationService()
{
    m_cancel = true;
    m_task.waitForFinished();
}

bool NoiseQualificationService::busy() const
{
    return m_stage == QStringLiteral("planning") || m_stage == QStringLiteral("measuring");
}

void NoiseQualificationService::setStage(const QString &stage, const QString &message)
{
    m_stage = stage;
    m_message = message;
    emit stateChanged();
}

void NoiseQualificationService::setProgress(double progress)
{
    if (progress == m_progress)
        return;
    m_progress = progress;
    emit progressChanged();
}

// Runs `work` on the interface thread; dropped when the service is gone.
void NoiseQualificationService::post(std::function<void()> work)
{
    QMetaObject::invokeMethod(this, std::move(work), Qt::QueuedConnection);
}

// What the user reads of a failed task. The parallel reading of Qt wraps the first exception.
QString NoiseQualificationService::failureMessage(const std::exception_ptr &failure)
{
    const QString stopped = tr("L'opération s'est arrêtée sur une erreur. Rien n'a été enregistré : vous pouvez recommencer.");
    try {
        std::rethrow_exception(failure);
    } catch (const QUnhandledException &wrapped) {
        return wrapped.exception() ? failureMessage(wrapped.exception()) : UserMessage::logged(stopped, wrapped.what());
    } catch (const std::bad_alloc &error) {
        return UserMessage::logged(tr("Mémoire insuffisante pour le moment : fermez d'autres applications, puis recommencez."),
                                   error.what());
    } catch (const std::exception &error) {
        return UserMessage::logged(stopped, error.what());
    } catch (...) {
        return UserMessage::logged(stopped, "unknown exception");
    }
}

// Runs `work` in the background. A task that throws gives the window back with a message: left
// alone, it would stay busy, with no way out, and throw again from the destructor.
void NoiseQualificationService::start(std::function<void()> work, const QString &stageAfterFailure)
{
    m_task = QtConcurrent::run([this, work = std::move(work), stageAfterFailure] {
        try {
            work();
        } catch (...) {
            const QString message = failureMessage(std::current_exception());
            post([this, stageAfterFailure, message] { setStage(stageAfterFailure, message); });
        }
    });
}

void NoiseQualificationService::planFolder(const QUrl &folderUrl)
{
    if (busy() || !m_read)
        return;
    const QString folder = localPath(folderUrl);
    m_folder = folder;
    m_session.reset();
    m_report.reset();
    m_saved = false;
    m_planView.clear();
    m_resultView.clear();
    m_cancel = false;
    setProgress(0.0);
    setStage(QStringLiteral("planning"), tr("Lecture des RAW de la séance…"));
    start([this, folder, read = m_read] {
        const QStringList files = NoiseSession::rawFiles(folder);
        const qsizetype total = files.size();
        std::vector<std::optional<NoiseSession::Capture>> captures(static_cast<size_t>(total));
        std::vector<std::optional<std::pair<NoiseReport::Camera, NoiseReport::Raw>>> identities(static_cast<size_t>(total));
        std::vector<int> indices(static_cast<size_t>(total));
        std::iota(indices.begin(), indices.end(), 0);
        std::atomic_int done{0};
        {
            QThreadPool pool;
            pool.setMaxThreadCount(readThreads());
            QtConcurrent::blockingMap(&pool, indices, [&](int index) {
                if (m_cancel)
                    return;
                QString reason;
                if (const auto reading = read(files[index], &reason)) {
                    captures[size_t(index)] = NoiseAssistant::capture(*reading);
                    identities[size_t(index)] = std::make_pair(NoiseAssistant::camera(*reading), NoiseAssistant::raw(*reading));
                }
                const double fraction = 0.9 * double(++done) / double(total);
                post([this, fraction] { setProgress(fraction); });
            });
        }
        if (m_cancel) {
            post([this] { setStage(QString(), tr("Lecture annulée.")); });
            return;
        }
        QHash<QString, size_t> byName;
        for (qsizetype index = 0; index < total; ++index)
            byName.insert(QFileInfo(files[index]).fileName(), size_t(index));
        NoiseAssistant::Session session;
        session.folder = folder;
        session.plan = NoiseSession::planFolder(folder, [&](const QString &path) -> std::optional<NoiseSession::Capture> {
            const auto found = byName.constFind(QFileInfo(path).fileName());
            return found != byName.cend() ? captures[*found] : std::nullopt;
        });
        // The identity of the report: the first planned file's, else the first readable one's.
        std::optional<std::pair<NoiseReport::Camera, NoiseReport::Raw>> identity, fallback;
        for (const auto &row : session.plan.files) {
            const auto found = byName.constFind(row.name);
            if (found == byName.cend() || !identities[*found])
                continue;
            if (row.role != QStringLiteral("excluded")) {
                identity = identities[*found];
                break;
            }
            if (!fallback)
                fallback = identities[*found];
        }
        if (!identity)
            identity = fallback;
        if (identity) {
            session.camera = identity->first;
            session.raw = identity->second;
        }
        const QVariantMap view = planView(session);
        post([this, session = std::move(session), view] {
            m_session = session;
            m_planView = view;
            setProgress(1.0);
            const int ready = view.value("ready").toInt();
            setStage(QStringLiteral("planned"),
                     view.value("files").toInt() == 0 ? tr("Aucun RAW dans ce dossier.")
                     : ready == 0                     ? tr("Aucun ISO n'a encore les prises demandées.")
                                                      : tr("%n ISO prêt(s) à mesurer.", nullptr, ready));
        });
    }, QString());
}

void NoiseQualificationService::qualify()
{
    if (busy() || !m_session || m_planView.value("ready").toInt() == 0)
        return;
    m_report.reset();
    m_saved = false;
    m_resultView.clear();
    m_cancel = false;
    setProgress(0.0);
    setStage(QStringLiteral("measuring"), tr("Mesure des paires…"));
    start([this, session = *m_session, read = m_read] {
        NoiseAssistant::Hooks hooks;
        hooks.read = read;
        hooks.progress = [this](int done, int total) {
            const double fraction = total > 0 ? double(done) / double(total) : 1.0;
            post([this, fraction] { setProgress(fraction); });
        };
        hooks.cancelled = [this] { return m_cancel.load(); };
        const QString now = QDateTime::currentDateTimeUtc().toString(Qt::ISODate);
        std::vector<NoiseAssistant::PairIssue> issues;
        NoiseReport::Report report = NoiseAssistant::qualify(session, hooks, now, &issues);
        post([this, report = std::move(report), issues = std::move(issues)] {
            if (report.status == QStringLiteral("cancelled")) {
                setStage(QStringLiteral("planned"), tr("Mesure annulée."));
                return;
            }
            m_report = report;
            m_resultView = resultView(report, issues);
            const int qualified = int(report.qualified.size());
            setStage(QStringLiteral("measured"),
                     qualified ? tr("%n ISO qualifié(s).", nullptr, qualified) : tr("Aucun ISO qualifié."));
        });
    }, QStringLiteral("planned"));
}

void NoiseQualificationService::cancel()
{
    if (busy())
        m_cancel = true;
}

void NoiseQualificationService::reset()
{
    if (busy())
        return;
    m_folder.clear();
    m_session.reset();
    m_report.reset();
    m_saved = false;
    m_planView.clear();
    m_resultView.clear();
    setProgress(0.0);
    setStage(QString(), QString());
}

bool NoiseQualificationService::saveProfile()
{
    if (busy() || !m_report || m_saved)
        return false;
    QString reason;
    const QString path = NoiseProfiles::save(m_profileFolder, *m_report, &reason);
    if (path.isEmpty()) {
        setStage(m_stage, reason);
        return false;
    }
    m_saved = true;
    m_resultView.insert(QStringLiteral("saved"), true);
    refreshProfiles();
    setStage(m_stage, tr("Profil local enregistré : %1").arg(QFileInfo(path).fileName()));
    return true;
}

bool NoiseQualificationService::writeFile(const QUrl &file, const QByteArray &data)
{
    QSaveFile out(localPath(file));
    if (!out.open(QIODevice::WriteOnly) || out.write(data) != data.size() || !out.commit()) {
        setStage(m_stage, tr("Écriture impossible : %1").arg(out.errorString()));
        return false;
    }
    setStage(m_stage, tr("Fichier écrit : %1").arg(QFileInfo(out.fileName()).fileName()));
    return true;
}

bool NoiseQualificationService::exportReport(const QUrl &file)
{
    return !busy() && m_report && writeFile(file, NoiseReport::write(*m_report));
}

bool NoiseQualificationService::exportContribution(const QUrl &file)
{
    if (busy() || !m_report)
        return false;
    const QByteArray contribution = NoiseReport::contribution(*m_report);
    if (contribution.isEmpty()) {
        setStage(m_stage, tr("Aucun ISO qualifié : rien à partager."));
        return false;
    }
    return writeFile(file, contribution);
}

bool NoiseQualificationService::importProfile(const QUrl &file)
{
    QString reason;
    const QString path = NoiseProfiles::import(m_profileFolder, localPath(file), &reason);
    refreshProfiles();
    setStage(m_stage, path.isEmpty() ? reason : tr("Profil importé : %1").arg(QFileInfo(path).fileName()));
    return !path.isEmpty();
}

bool NoiseQualificationService::exportProfile(int index, const QUrl &file)
{
    if (index < 0 || size_t(index) >= m_profiles.size())
        return false;
    QString reason;
    const QString target = localPath(file);
    const bool done = NoiseProfiles::exportTo(m_profiles[size_t(index)], target, &reason);
    setStage(m_stage, done ? tr("Profil exporté : %1").arg(QFileInfo(target).fileName()) : reason);
    return done;
}

bool NoiseQualificationService::setProfileEnabled(int index, bool enabled)
{
    if (index < 0 || size_t(index) >= m_profiles.size())
        return false;
    QString reason;
    const bool done = NoiseProfiles::setEnabled(m_profileFolder, m_profiles[size_t(index)], enabled, &reason);
    refreshProfiles();
    if (!done)
        setStage(m_stage, reason);
    return done;
}

bool NoiseQualificationService::removeProfile(int index)
{
    if (index < 0 || size_t(index) >= m_profiles.size())
        return false;
    QString reason;
    const bool done = NoiseProfiles::remove(m_profiles[size_t(index)], &reason);
    refreshProfiles();
    if (!done)
        setStage(m_stage, reason);
    return done;
}

void NoiseQualificationService::refreshProfiles()
{
    m_profileProblems.clear();
    m_profiles = NoiseProfiles::list(m_profileFolder, &m_profileProblems);
    m_profileView.clear();
    for (const auto &entry : m_profiles) {
        QStringList isos;
        for (const auto &iso : entry.report.qualified)
            isos.append(QString::number(iso.iso));
        m_profileView.append(QVariantMap{{"name", QFileInfo(entry.path).fileName()},
                                         {"camera", cameraName(entry.report.camera)},
                                         {"mode", entry.report.raw.mode},
                                         {"isos", isos.join(QStringLiteral(", "))},
                                         {"status", entry.report.status},
                                         {"measuredAt", entry.report.measuredAtUtc},
                                         {"enabled", entry.enabled}});
    }
    emit profilesChanged();
}
