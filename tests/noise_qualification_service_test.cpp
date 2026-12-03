#include "NoiseQualificationService.h"
#include "noise_synthetic_session.h"

#include <QCoreApplication>
#include <QEventLoop>
#include <QTemporaryDir>
#include <QThread>
#include <QTimer>

#include <atomic>
#include <functional>
#include <iostream>
#include <memory>
#include <new>
#include <stdexcept>

// The assistant's service on synthetic sessions: planning, measurement, cancellation, local
// profiles, exports, and a destruction while a task runs.
namespace {

using namespace NoiseSyntheticSession;

bool check(bool condition, const QString &message)
{
    if (condition)
        return true;
    std::cerr << "FAILED: " << message.toStdString() << '\n';
    return false;
}

bool waitFor(const std::function<bool()> &done, int milliseconds)
{
    QEventLoop loop;
    QTimer poll;
    QObject::connect(&poll, &QTimer::timeout, &loop, [&] { if (done()) loop.quit(); });
    QTimer::singleShot(milliseconds, &loop, &QEventLoop::quit);
    poll.start(10);
    if (!done()) loop.exec();
    return done();
}

QVariantMap first(const QVariantMap &view, const char *list)
{
    return view.value(QString::fromLatin1(list)).toList().value(0).toMap();
}

} // namespace

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    if (!check(argc > 1, QStringLiteral("catalogue path"))) return 1;
    const QString cataloguePath = QString::fromLocal8Bit(argv[1]);

    Folder folder;
    qint64 sequence = 0;
    addIso(folder.shots, 100, sequence);
    // Lit from one side: a level kept with a warning, another refused for its drift.
    for (const char *name : {"F100_2_0.CR2", "F100_2_1.CR2", "F100_7_0.CR2", "F100_7_1.CR2"})
        folder.shots[QString::fromLatin1(name)].gradient = 0.2;
    folder.shots[QStringLiteral("F100_7_1.CR2")].signal *= 1.03;
    if (!check(folder.write(), QStringLiteral("folder written"))) return 1;
    QTemporaryDir profiles, exports;
    std::atomic_int reads{0};
    std::atomic_int delayMs{0};
    const NoiseAssistant::Read read = [&](const QString &path, QString *) {
        ++reads;
        if (delayMs > 0) QThread::msleep(unsigned(delayMs.load()));
        return folder.read(path);
    };

    {
        NoiseQualificationService service(read, profiles.path(), cataloguePath);
        bool catalogue60D = false;
        for (const QVariant &camera : service.catalogue())
            catalogue60D = catalogue60D || camera.toMap().value("camera").toString().contains(QStringLiteral("60D"));
        if (!check(catalogue60D && service.profiles().isEmpty() && service.stage().isEmpty(),
                   QStringLiteral("catalogue listed, no profile yet")))
            return 1;

        // Planning: 24 files, one ISO ready with 3 + 1 dark pairs and 7 + 1 levels.
        service.planFolder(QUrl::fromLocalFile(folder.directory.path()));
        if (!check(service.busy(), QStringLiteral("planning runs in the background")) ||
            !check(waitFor([&] { return service.stage() == QStringLiteral("planned"); }, 60000), QStringLiteral("planned")))
            return 1;
        const QVariantMap plan = service.plan();
        const QVariantMap iso = first(plan, "isos");
        if (!check(plan.value("files").toInt() == 24 && plan.value("ready").toInt() == 1 &&
                       plan.value("camera").toString() == QStringLiteral("Canon EOS Test") && iso.value("iso").toInt() == 100 &&
                       iso.value("darkPairs").toInt() == 3 && iso.value("darkReserved").toInt() == 1 &&
                       iso.value("flatLevels").toInt() == 7 && iso.value("flatReserved").toInt() == 1 &&
                       service.progress() == 1.0,
                   QStringLiteral("plan view")))
            return 1;

        // A measurement cancelled after its first pair goes back to the plan.
        delayMs = 20;
        reads = 0;
        service.qualify();
        if (!check(waitFor([&] { return reads >= 2; }, 30000), QStringLiteral("measurement started"))) return 1;
        service.cancel();
        if (!check(waitFor([&] { return service.stage() == QStringLiteral("planned"); }, 30000) &&
                       service.result().isEmpty() && reads < 24,
                   QStringLiteral("cancelled measurement, %1 files read").arg(reads.load())))
            return 1;
        delayMs = 0;

        // The full measurement qualifies ISO 100.
        service.qualify();
        if (!check(waitFor([&] { return service.stage() == QStringLiteral("measured"); }, 60000), QStringLiteral("measured")))
            return 1;
        const QVariantMap result = service.result();
        const QVariantMap qualified = first(result, "isos");
        if (!check(result.value("status").toString() == QStringLiteral("qualified") && qualified.value("qualified").toBool() &&
                       std::abs(qualified.value("slopes").toList().value(0).toDouble() / ShotSlope - 1.0) < 0.08,
                   QStringLiteral("result view")))
            return 1;
        const QVariantMap retake = first(qualified, "retakes");
        if (!check(qualified.value("unevenKept").toInt() == 1 && qualified.value("retakes").toList().size() == 1 &&
                       retake.value("first").toString() == QStringLiteral("F100_7_0.CR2") &&
                       retake.value("detail").toString() == QStringLiteral("mean_drift") && retake.value("unevenLight").toBool(),
                   QStringLiteral("a kept pair is counted, a refused one is listed")))
            return 1;

        // Kept once as a local profile, exported, then disabled and removed.
        if (!check(service.saveProfile() && !service.saveProfile() && service.result().value("saved").toBool() &&
                       service.profiles().size() == 1 && service.profiles()[0].toMap().value("enabled").toBool() &&
                       service.profiles()[0].toMap().value("isos").toString() == QStringLiteral("100"),
                   QStringLiteral("profile saved once: ") + service.message()))
            return 1;
        const QString report = QDir(exports.path()).filePath(QStringLiteral("report.json"));
        const QString contribution = QDir(exports.path()).filePath(QStringLiteral("contribution.json"));
        QFile reportFile(report);
        QString reason;
        if (!check(service.exportReport(QUrl::fromLocalFile(report)) && service.exportContribution(QUrl::fromLocalFile(contribution)) &&
                       reportFile.open(QIODevice::ReadOnly) && NoiseReport::parse(reportFile.readAll(), &reason) &&
                       QFileInfo(contribution).size() > 0,
                   QStringLiteral("exports: ") + reason + service.message()))
            return 1;
        const QString copy = QDir(exports.path()).filePath(QStringLiteral("profile.json"));
        if (!check(service.exportProfile(0, QUrl::fromLocalFile(copy)) && QFileInfo(copy).size() > 0 &&
                       !service.exportProfile(0, QUrl::fromLocalFile(copy)) && !service.exportProfile(-1, QUrl::fromLocalFile(copy)),
                   QStringLiteral("profile exported once, never over a file")))
            return 1;
        if (!check(service.setProfileEnabled(0, false) && !service.profiles()[0].toMap().value("enabled").toBool() &&
                       !service.setProfileEnabled(3, true) && service.removeProfile(0) && service.profiles().isEmpty(),
                   QStringLiteral("profile disabled and removed")))
            return 1;
        // The exported report imports back as a profile.
        if (!check(service.importProfile(QUrl::fromLocalFile(report)) && service.profiles().size() == 1,
                   QStringLiteral("report imported: ") + service.message()))
            return 1;

        service.reset();
        if (!check(service.stage().isEmpty() && service.plan().isEmpty() && service.result().isEmpty() && !service.saveProfile(),
                   QStringLiteral("reset")))
            return 1;

        // A folder without RAW: planned, nothing ready, nothing to measure.
        QTemporaryDir empty;
        service.planFolder(QUrl::fromLocalFile(empty.path()));
        if (!check(waitFor([&] { return service.stage() == QStringLiteral("planned"); }, 10000) &&
                       service.plan().value("files").toInt() == 0, QStringLiteral("empty folder planned")))
            return 1;
        service.qualify();
        if (!check(service.stage() == QStringLiteral("planned"), QStringLiteral("nothing to measure"))) return 1;
    }

    // A task that throws gives the window back: the stage before it, a message, and a new try works.
    {
        std::atomic_int failure{0};   // 1: out of memory, 2: another error, 3: not an std::exception
        QTemporaryDir own;
        NoiseQualificationService service([&](const QString &path, QString *) {
            if (failure == 1) throw std::bad_alloc();
            if (failure == 2) throw std::runtime_error("reading broke");
            if (failure == 3) throw 3;
            return folder.read(path);
        }, own.path(), cataloguePath);
        const QUrl session = QUrl::fromLocalFile(folder.directory.path());
        for (int kind = 1; kind <= 3; ++kind) {
            failure = kind;
            service.planFolder(session);
            if (!check(waitFor([&] { return !service.busy(); }, 30000) && service.stage().isEmpty() &&
                           service.message().contains(QStringLiteral("Mémoire")) == (kind == 1) &&
                           service.message().contains(QStringLiteral("recommencer")) == (kind != 1),
                       QStringLiteral("planning failure %1: ").arg(kind) + service.message()))
                return 1;
        }
        failure = 0;
        service.planFolder(session);
        if (!check(waitFor([&] { return service.stage() == QStringLiteral("planned"); }, 60000), QStringLiteral("planned after the failures")))
            return 1;
        failure = 1;
        service.qualify();
        if (!check(waitFor([&] { return !service.busy(); }, 30000) && service.stage() == QStringLiteral("planned") &&
                       service.result().isEmpty() && service.message().contains(QStringLiteral("Mémoire")),
                   QStringLiteral("measurement failure: ") + service.message()))
            return 1;
        failure = 0;
        service.qualify();
        if (!check(waitFor([&] { return service.stage() == QStringLiteral("measured"); }, 60000), QStringLiteral("measured after the failure")))
            return 1;
        // Destroyed right after a failing task started: nothing throws out of the destructor.
        failure = 2;
        service.planFolder(session);
    }

    // Destroyed while planning: the destructor cancels and waits, nothing is left running.
    {
        delayMs = 50;
        reads = 0;
        auto service = std::make_unique<NoiseQualificationService>(read, profiles.path(), cataloguePath);
        service->planFolder(QUrl::fromLocalFile(folder.directory.path()));
        if (!check(waitFor([&] { return reads >= 1; }, 10000), QStringLiteral("planning started"))) return 1;
        service.reset();
        const int after = reads;
        QThread::msleep(200);
        QCoreApplication::processEvents();
        if (!check(after < 24 && reads == after, QStringLiteral("no read after destruction (%1)").arg(after))) return 1;
    }

    std::cout << "noise qualification service tests passed\n";
    return 0;
}
