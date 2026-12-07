#ifndef IPR_REMOTE_REMOTECACHE_H
#define IPR_REMOTE_REMOTECACHE_H

#include <QFile>
#include <QHash>
#include <QLockFile>
#include <QString>

#include <functional>
#include <memory>

class RemoteCache {
public:
    class Download {
    public:
        ~Download();
        bool write(const QByteArray &bytes);
        bool complete();
        bool begin(qint64 expected);

    private:
        friend class RemoteCache;
        Download(QString path, std::function<bool(qint64)> reserve);

        QString m_path;
        QFile m_partial;
        QLockFile m_lock;
        std::function<bool(qint64)> m_reserve;
        qint64 m_expected = -1;
        qint64 m_written = 0;
        bool m_owned = false;
    };

    RemoteCache(QString root, qint64 limit);
    void setLimit(qint64 bytes);
    void pin(const QString &path);
    QString path(const QString &accountKey, const QString &folder, qint64 photo,
                 const QString &name, bool thumbnail) const;
    bool contains(const QString &path) const;
    std::shared_ptr<Download> download(const QString &path);

private:
    bool makeRoom(qint64 bytes);
    bool safePath(const QString &path) const;

    QString m_root;
    QString m_pinned;
    qint64 m_limit;
    QHash<QString, std::weak_ptr<Download>> m_active;
};

#endif // IPR_REMOTE_REMOTECACHE_H
