#include "ApplicationLog.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QLoggingCategory>
#include <QMutex>
#include <QTemporaryDir>
#include <QThread>

#include <iostream>
#include <memory>
#include <vector>

// The log file of #97: one line per message, secrets masked, bounded by rotation, safe from
// several threads, and never in the way when its folder cannot be written.
namespace {

int failures = 0;

bool check(bool condition, const char *message)
{
    if (!condition) {
        std::cerr << "FAILED: " << message << '\n';
        ++failures;
    }
    return condition;
}

QString contentOf(const QString &path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? QString::fromUtf8(file.readAll()) : QString{};
}

// Messages received by the handler installed before the log: the console must keep them. Called
// from the writing threads too, hence the lock.
QMutex s_consoleMutex;
QStringList s_console;
void consoleHandler(QtMsgType, const QMessageLogContext &, const QString &message)
{
    QMutexLocker lock(&s_consoleMutex);
    s_console.append(message);
}

void testLine()
{
    const QDateTime time(QDate(2026, 12, 30), QTime(9, 5, 7, 42));
    const QString line = ApplicationLog::line(time, QtWarningMsg, "ipr.tasks", 0x1a2b, QStringLiteral("first\nsecond"));
    check(line == QStringLiteral("2026-12-30 09:05:07.042 WARNING [ipr.tasks] 1a2b first\n    second"),
          "a line holds time, level, category, thread and an indented continuation");
    check(ApplicationLog::line(time, QtInfoMsg, nullptr, 1, QStringLiteral("x")).contains(QStringLiteral("INFO [default] 1 x")),
          "a message without category is filed under default");
    const QString header = ApplicationLog::sessionHeader(QStringLiteral("1.3.240, commit abc"), time);
    check(header.startsWith(QStringLiteral("===== IPR 1.3.240, commit abc, session started 2026-12-30T09:05:07.042")),
          "the session header names the version and the start");
    check(header.contains(QString::fromLatin1(qVersion())), "the session header names the Qt version");
}

void testMasking()
{
    const struct { const char *input; const char *secret; } cases[] = {
        {"Authorization: Bearer abcdefghijklmnop", "abcdefghijklmnop"},
        {"Authorization: Basic dXNlcjpwYXNz", "dXNlcjpwYXNz"},
        {"sent with Bearer abcdefghijklmnop", "abcdefghijklmnop"},
        {"POST /api?token=s3cr3tvalue&x=1", "s3cr3tvalue"},
        {"{\"access_token\": \"zzzzyyyyxxxx\"}", "zzzzyyyyxxxx"},
        {"password=hunter22 user=me", "hunter22"},
        {"api_key: K-123456789", "K-123456789"},
        {"https://alice:p4ssw0rd@drive-photo.fr/upload", "p4ssw0rd"},
        {"push with ghp_ABCDEFGHIJKLMNOPQRSTUVWXYZ0123", "ghp_ABCDEFGHIJKLMNOPQRSTUVWXYZ0123"},
    };
    for (const auto &c : cases) {
        const QString shown = ApplicationLog::masked(QString::fromUtf8(c.input));
        if (!check(!shown.contains(QString::fromUtf8(c.secret)) && shown.contains(QStringLiteral("***")), c.input))
            std::cerr << "  masked as: " << shown.toStdString() << '\n';
    }
    for (const char *ordinary : {"C:/Photos/token-trip/IMG_0001.CR2 decoded in 812 ms",
                                 "Basic settings restored", "the token expired: sign in again"}) {
        const QString text = QString::fromUtf8(ordinary);
        check(ApplicationLog::masked(text) == text, ordinary);
    }
}

void testWriteAndRotate()
{
    QTemporaryDir dir;
    if (!check(dir.isValid(), "temporary folder"))
        return;
    const QString folder = dir.filePath(QStringLiteral("logs"));
    {
        LogFile log(folder, {2048, 3});
        check(log.open(QStringLiteral("test")), "the log opens in a new folder");
        check(log.isEnabled(), "the log is on after opening");
        const QMessageLogContext context;
        log.write(QtDebugMsg, context, QStringLiteral("debug noise"));
        log.write(QtWarningMsg, context, QStringLiteral("first warning"));
        const QString text = contentOf(ApplicationLog::currentFile(folder));
        check(text.contains(QStringLiteral("===== IPR test")), "the session header is written");
        check(text.contains(QStringLiteral("first warning")), "a warning is written and flushed at once");
        check(!text.contains(QStringLiteral("debug noise")), "debug messages stay out of the file");
        for (int i = 0; i < 200; ++i)
            log.write(QtInfoMsg, context, QStringLiteral("message %1 with some padding to fill the file").arg(i));
    }
    check(QFile::exists(ApplicationLog::previousFile(folder, 1)), "a full file is kept as ipr.1.log");
    check(QFile::exists(ApplicationLog::previousFile(folder, 2)), "and its predecessor as ipr.2.log");
    check(!QFile::exists(ApplicationLog::previousFile(folder, 3)), "no more than three files are kept");
    for (const QString &path : {ApplicationLog::currentFile(folder), ApplicationLog::previousFile(folder, 1)})
        check(QFileInfo(path).size() <= 2048, "no file passes the cap");
    check(contentOf(ApplicationLog::currentFile(folder)).contains(QStringLiteral("message 199")),
          "the newest message is in the current file");

    LogFile again(folder, {2048, 3});
    check(again.open(QStringLiteral("second")), "a second session appends to the same folder");
}

void testUnwritableFolder()
{
    QTemporaryDir dir;
    if (!check(dir.isValid(), "temporary folder"))
        return;
    // A file where the folder should be: the folder cannot be created on any system.
    const QString blocked = dir.filePath(QStringLiteral("blocked"));
    QFile file(blocked);
    check(file.open(QIODevice::WriteOnly) && file.write("x") == 1, "blocking file");
    file.close();
    s_console.clear();
    const QtMessageHandler before = qInstallMessageHandler(consoleHandler);
    {
        LogFile log(blocked + QStringLiteral("/logs"));
        check(!log.open(QStringLiteral("test")), "a folder that cannot be created leaves the log off");
        check(!log.isEnabled(), "the log stays off");
        log.write(QtWarningMsg, QMessageLogContext(), QStringLiteral("ignored"));
        log.install();
        qWarning("still shown on the console");
    }
    qInstallMessageHandler(before);
    check(s_console.size() == 2, "one warning about the log, then the message itself on the console");
    check(!s_console.isEmpty() && s_console.first().contains(QStringLiteral("Log turned off")),
          "the warning says the log is off");
}

void testInstalledHandler()
{
    QTemporaryDir dir;
    if (!check(dir.isValid(), "temporary folder"))
        return;
    const QString folder = dir.filePath(QStringLiteral("logs"));
    s_console.clear();
    const QtMessageHandler before = qInstallMessageHandler(consoleHandler);
    {
        LogFile log(folder);
        log.install();
        check(log.open(QStringLiteral("handler")), "the log opens once installed");
        qWarning("routed %d", 1);
        // A named category: qCInfo keeps a pointer to it for the whole statement.
        const QLoggingCategory category("ipr.test");
        qCInfo(category) << "with category";
        // Many threads at once: every line arrives whole.
        std::vector<std::unique_ptr<QThread>> threads;
        for (int t = 0; t < 8; ++t) {
            threads.emplace_back(QThread::create([t] {
                for (int i = 0; i < 200; ++i)
                    qWarning("thread %d line %d end", t, i);
            }));
            threads.back()->start();
        }
        for (auto &thread : threads)
            check(thread->wait(30000), "a writing thread ends");
    }
    qWarning("after uninstall");
    qInstallMessageHandler(before);

    const QString text = contentOf(ApplicationLog::currentFile(folder));
    check(text.contains(QStringLiteral("WARNING [default]")) && text.contains(QStringLiteral("routed 1")),
          "a warning reaches the file through the handler");
    check(text.contains(QStringLiteral("INFO [ipr.test]")), "the category is written");
    check(!text.contains(QStringLiteral("after uninstall")), "nothing is written once the log is gone");
    check(s_console.contains(QStringLiteral("routed 1")) && s_console.contains(QStringLiteral("after uninstall")),
          "the console keeps every message");
    int whole = 0;
    for (const QString &line : text.split(QLatin1Char('\n')))
        if (line.contains(QStringLiteral(" thread ")))
            whole += line.endsWith(QStringLiteral(" end")) ? 1 : 0;
    check(whole == 8 * 200, "1600 lines written from 8 threads, none cut or mixed");
}

} // namespace

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    testLine();
    testMasking();
    testWriteAndRotate();
    testUnwritableFolder();
    testInstalledHandler();
    if (failures)
        std::cerr << failures << " check(s) failed\n";
    else
        std::cout << "applicationLogTests: all checks passed\n";
    return failures ? 1 : 0;
}
