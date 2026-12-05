#ifndef IPR_EDITOR_IMAGELISTMODEL_H
#define IPR_EDITOR_IMAGELISTMODEL_H

#include <QAbstractListModel>
#include <QFileSystemWatcher>
#include <QList>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <QUrl>

// The images of the open folder, for the film strip: kept up to date when files are added, removed
// or renamed outside IPR.
class ImageListModel final : public QAbstractListModel
{
    Q_OBJECT

public:
    enum Role
    {
        FileNameRole = Qt::UserRole + 1,
        FileUrlRole
    };
    Q_ENUM(Role)

    explicit ImageListModel(QObject *parent = nullptr);

    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    void setFolder(const QUrl &folder);
    int count() const;
    QStringList localFiles(int first, int last) const;
    // The file patterns of the images IPR opens, for a folder or a file dialog.
    static QStringList patterns();

signals:
    // Images that left the folder outside IPR (deleted, moved or renamed).
    void entriesRemoved(const QStringList &localFiles);

private:
    struct Entry
    {
        QString fileName;
        QUrl fileUrl;
    };
    static QList<Entry> listFolder(const QString &path);
    void refresh();

    QList<Entry> m_entries;
    QString m_folderPath;
    QFileSystemWatcher m_watcher;
    QTimer m_refreshTimer;
};

#endif // IPR_EDITOR_IMAGELISTMODEL_H
