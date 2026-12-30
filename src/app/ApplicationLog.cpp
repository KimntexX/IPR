#include "ApplicationLog.h"

#include <QDir>
#include <QFileInfo>
#include <QMutexLocker>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QSysInfo>
#include <QThread>

#include <atomic>

namespace ApplicationLog {

namespace {

const char *levelName(QtMsgType type)
{
    switch (type) {
    case QtDebugMsg: return "DEBUG";
    case QtInfoMsg: return "INFO";
    case QtWarningMsg: return "WARNING";
    case QtCriticalMsg: return "CRITICAL";
    case QtFatalMsg: return "FATAL";
    }
    return "WARNING";
}

} // namespace

QString defaultFolder()
{
    const QString base = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
    return base.isEmpty() ? QString{} : QDir(base).filePath(QStringLiteral("logs"));
}

QString currentFile(const QString &folder)
{
    return QDir(folder).filePath(QStringLiteral("ipr.log"));
}

QString previousFile(const QString &folder, int n)
{
    return QDir(folder).filePath(QStringLiteral("ipr.%1.log").arg(n));
}

QString masked(const QString &message)
{
    // Built once; QRegularExpression is safe to use from several threads.
    static const QRegularExpression header(
        QStringLiteral("\\b((?:proxy-)?authorization|cookie|set-cookie)(\\s*[:=]\\s*)[^\\r\\n]*"),
        QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression bearer(
        QStringLiteral("\\b(Bearer)\\s+[A-Za-z0-9._~+/=-]{8,}"), QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression field(
        QStringLiteral("\\b((?:access_|refresh_|api_|auth_|csrf_?)?token|password|passwd|pwd|secret|"
                       "api[_-]?key|session[_-]?id)(\"?'?\\s*[:=]\\s*\"?'?)([^\\s\"'&,;}]+)"),
        QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression userInfo(
        QStringLiteral("\\b([a-z][a-z0-9+.-]*://)[^/\\s:@]+:[^/\\s@]+@"),
        QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression knownToken(
        QStringLiteral("\\b(gh[pousr]_[A-Za-z0-9]{20,}|github_pat_[A-Za-z0-9_]{20,})"));
    QString text = message;
    text.replace(header, QStringLiteral("\\1\\2***"));
    text.replace(bearer, QStringLiteral("\\1 ***"));
    text.replace(field, QStringLiteral("\\1\\2***"));
    text.replace(userInfo, QStringLiteral("\\1***@"));
    text.replace(knownToken, QStringLiteral("***"));
    return text;
}

QString line(const QDateTime &time, QtMsgType type, const char *category, quintptr thread,
             const QString &message)
{
    QString text = masked(message);
    // A message of several lines stays one entry: its following lines are indented.
    text.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
    text.replace(QLatin1Char('\n'), QStringLiteral("\n    "));
    return QStringLiteral("%1 %2 [%3] %4 %5")
        .arg(time.toString(QStringLiteral("yyyy-MM-dd HH:mm:ss.zzz")),
             QString::fromLatin1(levelName(type)),
             category && *category ? QString::fromUtf8(category) : QStringLiteral("default"),
             QString::number(thread, 16), text);
}

QString sessionHeader(const QString &version, const QDateTime &start)
{
    return QStringLiteral("===== IPR %1, session started %2\n"
                          "      Qt %3 (built with %4), %5, %6 %7")
        .arg(version, start.toString(Qt::ISODateWithMs), QString::fromLatin1(qVersion()),
             QStringLiteral(QT_VERSION_STR), QSysInfo::prettyProductName(),
             QSysInfo::currentCpuArchitecture(), QSysInfo::kernelVersion());
}

} // namespace ApplicationLog

namespace {

// The installed instance. The handler holds s_installMutex while it writes, so that uninstall()
// never returns while a message is being written through the instance it removes.
QMutex s_installMutex;
LogFile *s_installed = nullptr;
// Set while this thread is inside the handler: a message raised by the handler itself (a warning
// of QFile, the log turning off) goes to the previous handler only, never back into the file.
thread_local bool t_inHandler = false;

} // namespace

LogFile::LogFile(const QString &folder, ApplicationLog::Limits limits)
    : m_folder(folder), m_limits({qMax<qint64>(limits.maxFileBytes, 1024), qMax(limits.keptFiles, 1)})
{
}

LogFile::~LogFile()
{
    uninstall();
    QMutexLocker lock(&m_mutex);
    m_enabled = false;
    m_file.close();
}

bool LogFile::open(const QString &version)
{
    QString warning;
    {
        QMutexLocker lock(&m_mutex);
        if (m_enabled)
            return true;
        if (m_folder.isEmpty() || !QDir().mkpath(m_folder)) {
            warning = QStringLiteral("IPR | Log turned off: cannot create the folder %1").arg(m_folder);
        } else if (!openCurrent()) {
            warning = QStringLiteral("IPR | Log turned off: cannot write %1 (%2)")
                          .arg(m_file.fileName(), m_file.errorString());
            m_file.close();
        } else {
            m_enabled = true;
            if (m_size >= m_limits.maxFileBytes)
                rotate();
            if (m_enabled)
                writeRaw((QStringLiteral("\n") + ApplicationLog::sessionHeader(version, QDateTime::currentDateTime())
                          + QLatin1Char('\n')).toUtf8());
        }
    }
    if (!warning.isEmpty())
        qWarning().noquote() << warning;
    return isEnabled();
}

bool LogFile::isEnabled() const
{
    QMutexLocker lock(&m_mutex);
    return m_enabled;
}

void LogFile::write(QtMsgType type, const QMessageLogContext &context, const QString &message)
{
    if (type == QtDebugMsg)
        return;
    QString warning;
    {
        QMutexLocker lock(&m_mutex);
        if (!m_enabled)
            return;
        const QByteArray bytes = (ApplicationLog::line(QDateTime::currentDateTime(), type, context.category,
                                                       quintptr(QThread::currentThreadId()), message)
                                  + QLatin1Char('\n')).toUtf8();
        if (m_size > 0 && m_size + bytes.size() > m_limits.maxFileBytes)
            rotate();
        if (m_enabled)
            writeRaw(bytes);
        if (!m_enabled)
            warning = QStringLiteral("IPR | Log turned off: cannot write %1").arg(m_file.fileName());
    }
    if (!warning.isEmpty())
        qWarning().noquote() << warning;
}

void LogFile::install()
{
    QMutexLocker lock(&s_installMutex);
    if (m_installed)
        return;
    if (s_installed)
        s_installed->m_installed = false;  // the newer instance takes over
    m_previous = qInstallMessageHandler(&LogFile::handler);
    if (s_installed)
        m_previous = s_installed->m_previous;
    s_installed = this;
    m_installed = true;
}

void LogFile::uninstall()
{
    QMutexLocker lock(&s_installMutex);
    if (!m_installed)
        return;
    if (s_installed == this) {
        qInstallMessageHandler(m_previous);
        s_installed = nullptr;
    }
    m_installed = false;
}

void LogFile::handler(QtMsgType type, const QMessageLogContext &context, const QString &message)
{
    if (t_inHandler) {
        // Raised by the handler itself, while this thread holds s_installMutex: the console only.
        if (s_installed && s_installed->m_previous)
            s_installed->m_previous(type, context, message);
        return;
    }
    t_inHandler = true;
    QtMessageHandler previous = nullptr;
    {
        QMutexLocker lock(&s_installMutex);
        if (s_installed) {
            previous = s_installed->m_previous;
            s_installed->write(type, context, message);
        }
    }
    t_inHandler = false;
    if (previous)
        previous(type, context, message);
}

bool LogFile::openCurrent()
{
    m_file.setFileName(ApplicationLog::currentFile(m_folder));
    if (!m_file.open(QIODevice::WriteOnly | QIODevice::Append | QIODevice::Unbuffered))
        return false;
    m_size = m_file.size();
    return true;
}

void LogFile::rotate()
{
    m_file.close();
    const QString current = ApplicationLog::currentFile(m_folder);
    if (m_limits.keptFiles > 1) {
        QFile::remove(ApplicationLog::previousFile(m_folder, m_limits.keptFiles - 1));
        for (int n = m_limits.keptFiles - 2; n >= 1; --n) {
            const QString from = ApplicationLog::previousFile(m_folder, n);
            if (QFileInfo::exists(from))
                QFile::rename(from, ApplicationLog::previousFile(m_folder, n + 1));
        }
        if (!QFile::rename(current, ApplicationLog::previousFile(m_folder, 1)))
            QFile::remove(current);  // held by another program: start again rather than grow
    } else {
        QFile::remove(current);
    }
    if (QFileInfo::exists(current) && QFileInfo(current).size() >= m_limits.maxFileBytes) {
        disable();
        return;
    }
    if (!openCurrent())
        disable();
}

void LogFile::disable()
{
    m_enabled = false;
    m_file.close();
}

void LogFile::writeRaw(const QByteArray &bytes)
{
    const qint64 written = m_file.write(bytes);
    if (written != bytes.size()) {
        disable();
        return;
    }
    m_size += written;
}
