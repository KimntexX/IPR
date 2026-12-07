#ifndef IPR_EDITOR_IMAGELISTMODEL_H
#define IPR_EDITOR_IMAGELISTMODEL_H

#include <QAbstractListModel>
#include <QFileSystemWatcher>
#include <QHash>
#include <QList>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <QUrl>

// The images of the open folder, for the film strip: kept up to date when files are added, removed
// or renamed outside IPR. Each image also carries its stars, colour label and flag, for the filter
// of the film strip: read from its sidecar in the background (FilmstripAnnotations), or given by the
// editor for the photos changed in IPR.
class ImageListModel final : public QAbstractListModel
{
    Q_OBJECT

public:
    enum Role
    {
        FileNameRole = Qt::UserRole + 1,
        FileUrlRole,
        RatingRole,
        ColorLabelRole,
        FlaggedRole,
        RemoteIdRole,
        RemoteThumbnailRole
    };
    Q_ENUM(Role)

    struct Annotation
    {
        int rating = 0;
        QString colorLabel;   // a ColorLabel key, or empty
        bool flagged = false;
        bool operator==(const Annotation &other) const
        {
            return rating == other.rating && colorLabel == other.colorLabel && flagged == other.flagged;
        }
    };

    explicit ImageListModel(QObject *parent = nullptr);

    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    struct RemoteRow {
        QString id;
        QString name;
        QUrl original;
    };

    void setFolder(const QUrl &folder);
    void appendRemote(const QList<RemoteRow> &rows);
    void setRemoteThumbnail(const QString &id, const QUrl &thumbnail);
    QString folderPath() const { return m_folderPath; }
    int count() const;
    // The images whose annotation is still unknown: neither read nor given.
    QStringList unannotatedFiles() const;
    // What the editor knows of a photo: it wins over any later reading of its sidecar.
    void setAnnotation(const QString &localFile, const Annotation &annotation);
    // What was read from the sidecars of `folder`, keyed by local file. Ignored for another folder
    // and for the images whose annotation is already known.
    void addAnnotations(const QString &folder, const QHash<QString, Annotation> &annotations);
    // The file patterns of the images IPR opens, for a folder or a file dialog.
    static QStringList patterns();

signals:
    // Images that left the folder outside IPR (deleted, moved or renamed).
    void entriesRemoved(const QStringList &localFiles);
    // New images whose annotation must be read: after a folder is opened or images are added.
    void annotationsNeeded();

private:
    struct Entry
    {
        QString fileName;
        QUrl fileUrl;
        Annotation annotation;
        bool annotated = false;
        QString remoteId;
        QUrl remoteThumbnail;
    };
    static QList<Entry> listFolder(const QString &path);
    void refresh();
    void setEntryAnnotation(int row, const Annotation &annotation);

    QList<Entry> m_entries;
    QString m_folderPath;
    QHash<QString, int> m_remoteRows;
    QFileSystemWatcher m_watcher;
    QTimer m_refreshTimer;
};

#endif // IPR_EDITOR_IMAGELISTMODEL_H
