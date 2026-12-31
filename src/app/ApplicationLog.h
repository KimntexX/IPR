#ifndef IPR_APP_APPLICATIONLOG_H
#define IPR_APP_APPLICATIONLOG_H

#include <QDateTime>
#include <QFile>
#include <QMutex>
#include <QString>
#include <QtGlobal>

// The log file of IPR (#97). The messages that tell the user "the details are in the log" write
// their technical detail through Qt's message handler; on Windows a graphical application has no
// console, so without a file that detail was lost. The file stays on the machine: nothing is sent.
namespace ApplicationLog {

// Bounds of the folder: the current file is renamed once it passes maxFileBytes, and keptFiles in
// all are kept (the current one and its predecessors), the oldest removed.
struct Limits
{
    qint64 maxFileBytes = 2 * 1024 * 1024;
    int keptFiles = 5;
};

// The per-user log folder: AppLocalDataLocation/logs (%LOCALAPPDATA%\IPR\IPR\logs on Windows,
// ~/.local/share/IPR/IPR/logs on Linux, inside the sandbox for the Flatpak).
QString defaultFolder();
// The current file of a folder, and its n-th predecessor (n >= 1).
QString currentFile(const QString &folder);
QString previousFile(const QString &folder, int n);

// Hides what must never reach the file: bearer tokens, the values of token, password, secret,
// API key and authorization fields, and the password of a URL.
QString masked(const QString &message);
// One line of the file, without its line break: time, level, category, thread, message.
QString line(const QDateTime &time, QtMsgType type, const char *category, quintptr thread,
             const QString &message);
// The first lines of a session: version, Qt, system.
QString sessionHeader(const QString &version, const QDateTime &start);

} // namespace ApplicationLog

// Writes the messages of the application to the log folder. One instance at a time may be
// installed as Qt's message handler; the previous handler keeps receiving every message, so the
// console and the debugger output stay as they were. Thread-safe. A folder that cannot be written
// (read-only, full disk) never stops the application: the log turns itself off with one warning.
class LogFile
{
public:
    explicit LogFile(const QString &folder, ApplicationLog::Limits limits = {});
    // Uninstalls the handler if this instance is installed, then closes the file.
    ~LogFile();
    LogFile(const LogFile &) = delete;
    LogFile &operator=(const LogFile &) = delete;

    // Opens the current file and writes the session header. False when the folder cannot be
    // written: the log stays off.
    bool open(const QString &version);
    bool isEnabled() const;
    QString folder() const { return m_folder; }

    // Writes one message; debug messages are left to the console. Never throws.
    void write(QtMsgType type, const QMessageLogContext &context, const QString &message);

    // Routes Qt's messages through this file, the previous handler still called.
    void install();
    void uninstall();

private:
    // Called with m_mutex held.
    bool openCurrent();
    void rotate();
    void disable();
    void writeRaw(const QByteArray &bytes);

    static void handler(QtMsgType type, const QMessageLogContext &context, const QString &message);

    const QString m_folder;
    const ApplicationLog::Limits m_limits;
    mutable QMutex m_mutex;
    QFile m_file;
    qint64 m_size = 0;
    bool m_enabled = false;
    bool m_installed = false;
    QtMessageHandler m_previous = nullptr;
};

#endif // IPR_APP_APPLICATIONLOG_H
