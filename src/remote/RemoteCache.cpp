#include "RemoteCache.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QRegularExpression>
#include <QTimeZone>
#include <QUuid>

#include <algorithm>
#include <utility>

namespace {

QString cleanedName(QString name)
{
    static const QRegularExpression unsafe(QStringLiteral("[/\\\\:<>\"|?*\\p{C}]"));
    name.replace(unsafe, QStringLiteral("_"));
    while (name.contains(QStringLiteral("..")))
        name.replace(QStringLiteral(".."), QStringLiteral("_"));
    name = name.trimmed();
    while (name.endsWith(u'.'))
        name.chop(1);
    const auto suffix = QFileInfo(name).suffix();
    if (name.size() > 120 || name.toUtf8().size() > 180) {
        const auto stem = QFileInfo(name).completeBaseName().left(40);
        name = suffix.size() < 12 && !suffix.isEmpty() ? stem + u'.' + suffix : stem;
    }
    if (name.endsWith(QStringLiteral(".ipr"), Qt::CaseInsensitive)
        || name.endsWith(QStringLiteral(".ipr-data"), Qt::CaseInsensitive)
        || name.endsWith(QStringLiteral(".part"), Qt::CaseInsensitive)
        || name.endsWith(QStringLiteral(".access"), Qt::CaseInsensitive)
        || name.endsWith(QStringLiteral(".lock"), Qt::CaseInsensitive)) {
        name.append(QStringLiteral(".image"));
    }
    return name.isEmpty() ? QStringLiteral("photo") : name;
}

bool managedFile(const QString &name)
{
    static const QRegularExpression managed(QStringLiteral("\\A[1-9][0-9]*-(?:original|thumb)-"));
    return managed.match(name).hasMatch()
        && !name.endsWith(QStringLiteral(".ipr"), Qt::CaseInsensitive)
        && !name.endsWith(QStringLiteral(".ipr-data"), Qt::CaseInsensitive)
        && !name.endsWith(QStringLiteral(".part"), Qt::CaseInsensitive)
        && !name.endsWith(QStringLiteral(".access"), Qt::CaseInsensitive)
        && !name.endsWith(QStringLiteral(".lock"), Qt::CaseInsensitive);
}

} // namespace

RemoteCache::Download::Download(QString path, std::function<bool(qint64)> reserve)
    : m_path(std::move(path)), m_partial(m_path + QStringLiteral(".part")),
      m_lock(m_path + QStringLiteral(".lock")),
      m_reserve(std::move(reserve))
{
}

RemoteCache::Download::~Download()
{
    if (m_owned)
        m_partial.remove();
}

bool RemoteCache::Download::begin(qint64 expected)
{
    if (expected <= 0 || !m_reserve || !m_reserve(expected))
        return false;
    m_lock.setStaleLockTime(0);
    if (!QDir().mkpath(QFileInfo(m_path).absolutePath()) || !m_lock.tryLock(0))
        return false;
    if (QFileInfo::exists(m_path))
        return false;
    if (QFileInfo(m_partial).isSymLink() || m_partial.exists())
        m_partial.remove();
    if (!m_partial.open(QIODevice::WriteOnly | QIODevice::NewOnly)) {
        return false;
    }
    m_owned = true;
    m_expected = expected;
    return true;
}

bool RemoteCache::Download::write(const QByteArray &bytes)
{
    if (!m_owned || bytes.size() > m_expected - m_written || m_partial.write(bytes) != bytes.size())
        return false;
    m_written += bytes.size();
    return true;
}

bool RemoteCache::Download::complete()
{
    if (!m_owned || m_written != m_expected || !m_partial.flush())
        return false;
    // Keep the sidecar's source timestamp stable when its image is fetched again.
    const auto stableDate = QDateTime::fromSecsSinceEpoch(946684800, QTimeZone::UTC);
    if (!m_partial.setFileTime(stableDate, QFileDevice::FileModificationTime))
        return false;
    m_partial.close();
    if (QFileInfo::exists(m_path) || !QFile::rename(m_path + QStringLiteral(".part"), m_path))
        return false;
    m_owned = false;
    QFile stamp(m_path + QStringLiteral(".access"));
    if (stamp.open(QIODevice::WriteOnly | QIODevice::NewOnly))
        stamp.close();
    return true;
}

RemoteCache::RemoteCache(QString root, qint64 limit)
    : m_root(QDir::cleanPath(std::move(root))), m_limit(std::max<qint64>(0, limit))
{
}

void RemoteCache::setLimit(qint64 bytes)
{
    bytes = std::max<qint64>(0, bytes);
    if (m_limit != bytes) {
        m_limit = bytes;
        makeRoom(0);
    }
}

void RemoteCache::pin(const QString &path)
{
    m_pinned = path;
}

QString RemoteCache::path(const QString &accountKey, const QString &folder, qint64 photo,
                          const QString &name, bool thumbnail) const
{
    const QUuid id(folder);
    if (id.isNull() || photo <= 0)
        return {};
    const auto hash = QCryptographicHash::hash(accountKey.toUtf8(), QCryptographicHash::Sha256);
    const auto service = accountKey.section(u'/', 0, 0);
    static const QRegularExpression serviceId(QStringLiteral("\\A[a-z][a-z0-9-]{0,62}\\z"));
    if (!serviceId.match(service).hasMatch())
        return {};
    const QDir directory(m_root + u'/' + service + u'-' + QString::fromLatin1(hash.toHex().left(24))
                         + u'/' + id.toString(QUuid::WithoutBraces));
    const auto prefix = QString::number(photo) + (thumbnail ? QStringLiteral("-thumb-")
                                                           : QStringLiteral("-original-"));
    if (!safePath(directory.filePath(prefix + QStringLiteral("photo"))))
        return {};
    const auto entries = directory.entryList({prefix + u'*'}, QDir::Files | QDir::NoSymLinks);
    // Keep an existing companion's basename even after its image is evicted or renamed remotely.
    for (const auto &entry : entries) {
        if (entry.endsWith(QStringLiteral(".ipr"), Qt::CaseInsensitive))
            return directory.filePath(entry.chopped(4));
    }
    for (const auto &entry : entries) {
        if (managedFile(entry))
            return directory.filePath(entry);
    }
    return directory.filePath(prefix + cleanedName(name));
}

bool RemoteCache::safePath(const QString &path) const
{
    if (m_root.isEmpty() || !path.startsWith(m_root + u'/') || QDir::cleanPath(path) != path)
        return false;
    auto component = path;
    while (component.size() >= m_root.size()) {
        const QFileInfo info(component);
        if (info.isSymLink() || info.isJunction())
            return false;
        if (component == m_root)
            break;
        const auto parent = info.absolutePath();
        if (parent == component)
            return false;
        component = parent;
    }
    return true;
}

bool RemoteCache::contains(const QString &path) const
{
    if (!safePath(path) || !managedFile(QFileInfo(path).fileName()))
        return false;
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly) || file.size() <= 0)
        return false;
    QFile stamp(path + QStringLiteral(".access"));
    if (safePath(stamp.fileName()) && stamp.open(QIODevice::WriteOnly | QIODevice::Truncate))
        stamp.close();
    return true;
}

std::shared_ptr<RemoteCache::Download> RemoteCache::download(const QString &path)
{
    if (!safePath(path) || !managedFile(QFileInfo(path).fileName()) || QFileInfo::exists(path))
        return {};
    for (auto it = m_active.begin(); it != m_active.end();) {
        if (it.value().expired())
            it = m_active.erase(it);
        else
            ++it;
    }
    if (m_active.contains(path))
        return {};
    auto transfer = std::shared_ptr<Download>(new Download(path, [this](qint64 requested) {
        return makeRoom(requested);
    }));
    m_active.insert(path, transfer);
    return transfer;
}

bool RemoteCache::makeRoom(qint64 bytes)
{
    if (bytes > m_limit || bytes < 0)
        return false;
    QList<QFileInfo> candidates;
    qint64 available = m_limit - bytes;
    for (const auto &weak : std::as_const(m_active)) {
        if (const auto transfer = weak.lock(); transfer && transfer->m_owned)
            available -= transfer->m_expected;
    }
    QDirIterator entries(m_root, QDir::Files | QDir::NoSymLinks, QDirIterator::Subdirectories);
    while (entries.hasNext()) {
        const QFileInfo entry(entries.next());
        const auto relative = QDir(m_root).relativeFilePath(entry.filePath()).split(u'/');
        if (relative.size() != 3 || QUuid(relative[1]).isNull()
            || !managedFile(entry.fileName()) || !safePath(entry.filePath()))
            continue;
        available -= entry.size();
        if (entry.filePath() != m_pinned)
            candidates.append(entry);
    }
    if (available >= 0)
        return true;
    std::sort(candidates.begin(), candidates.end(), [](const auto &left, const auto &right) {
        const auto leftUse = QFileInfo(left.filePath() + QStringLiteral(".access")).lastModified();
        const auto rightUse = QFileInfo(right.filePath() + QStringLiteral(".access")).lastModified();
        if (leftUse != rightUse)
            return leftUse < rightUse;
        return left.filePath() < right.filePath();
    });
    for (const auto &entry : candidates) {
        if (QFile::remove(entry.filePath())) {
            QFile::remove(entry.filePath() + QStringLiteral(".access"));
            available += entry.size();
        }
        if (available >= 0)
            return true;
    }
    return false;
}
