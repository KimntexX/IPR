#include "ImageListModel.h"

#include "RawDecoder.h"

#include <QDir>
#include <QFileInfo>

ImageListModel::ImageListModel(QObject *parent)
    : QAbstractListModel(parent)
{
    // Images added, removed or renamed outside IPR reach the filmstrip. One copy
    // fires several notifications: they are coalesced into one listing.
    m_refreshTimer.setSingleShot(true);
    m_refreshTimer.setInterval(300);
    connect(&m_watcher, &QFileSystemWatcher::directoryChanged, &m_refreshTimer, qOverload<>(&QTimer::start));
    connect(&m_refreshTimer, &QTimer::timeout, this, &ImageListModel::refresh);
}

int ImageListModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : m_entries.size();
}

QVariant ImageListModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() < 0 || index.row() >= m_entries.size())
        return {};

    const Entry &entry = m_entries.at(index.row());
    switch (role) {
    case FileNameRole:
        return entry.fileName;
    case FileUrlRole:
        return entry.fileUrl;
    case RatingRole:
        return entry.annotation.rating;
    case ColorLabelRole:
        return entry.annotation.colorLabel;
    case FlaggedRole:
        return entry.annotation.flagged;
    case RemoteIdRole:
        return entry.remoteId;
    case RemoteThumbnailRole:
        return entry.remoteThumbnail;
    default:
        return {};
    }
}

QHash<int, QByteArray> ImageListModel::roleNames() const
{
    return {{FileNameRole, "fileName"}, {FileUrlRole, "fileUrl"}, {RatingRole, "rating"},
            {ColorLabelRole, "colorLabel"}, {FlaggedRole, "flagged"},
            {RemoteIdRole, "remoteId"}, {RemoteThumbnailRole, "remoteThumbnail"}};
}


QList<ImageListModel::Entry> ImageListModel::listFolder(const QString &path)
{
    QList<Entry> entries;
    if (path.isEmpty())
        return entries;
    const QFileInfoList files = QDir(path).entryInfoList(
        patterns(), QDir::Files | QDir::Readable | QDir::NoSymLinks, QDir::Name | QDir::IgnoreCase);
    for (const QFileInfo &file : files)
        entries.append({file.fileName(), QUrl::fromLocalFile(file.absoluteFilePath())});
    return entries;
}

void ImageListModel::setFolder(const QUrl &folder)
{
    beginResetModel();
    m_refreshTimer.stop();
    if (!m_watcher.directories().isEmpty())
        m_watcher.removePaths(m_watcher.directories());
    m_remoteRows.clear();
    m_folderPath = folder.toLocalFile();
    m_entries = listFolder(m_folderPath);
    if (!m_folderPath.isEmpty())
        m_watcher.addPath(m_folderPath);
    endResetModel();
    if (!m_entries.isEmpty())
        emit annotationsNeeded();
}

void ImageListModel::appendRemote(const QList<RemoteRow> &rows)
{
    if (rows.isEmpty())
        return;
    const auto first = int(m_entries.size());
    beginInsertRows({}, first, first + int(rows.size()) - 1);
    for (const auto &row : rows) {
        m_remoteRows.insert(row.id, int(m_entries.size()));
        m_entries.append(Entry{row.name, row.original, {}, false, row.id, {}});
    }
    endInsertRows();
}

void ImageListModel::setRemoteThumbnail(const QString &id, const QUrl &thumbnail)
{
    const int row = m_remoteRows.value(id, -1);
    if (row < 0 || m_entries[row].remoteThumbnail == thumbnail)
        return;
    m_entries[row].remoteThumbnail = thumbnail;
    const auto item = index(row);
    emit dataChanged(item, item, {RemoteThumbnailRole});
}

// Rows change in place, so the filmstrip keeps its position and thumbnails.
void ImageListModel::refresh()
{
    const QList<Entry> current = listFolder(m_folderPath);
    QSet<QString> present;
    for (const Entry &entry : current)
        present.insert(entry.fileName);
    QStringList removed;
    for (int row = int(m_entries.size()) - 1; row >= 0; --row) {
        if (present.contains(m_entries.at(row).fileName))
            continue;
        removed.prepend(m_entries.at(row).fileUrl.toLocalFile());
        beginRemoveRows({}, row, row);
        m_entries.removeAt(row);
        endRemoveRows();
    }
    // The remaining entries keep the listing's order: each new one goes in its place.
    bool added = false;
    for (int row = 0; row < int(current.size()); ++row) {
        if (row < int(m_entries.size()) && m_entries.at(row).fileName == current.at(row).fileName)
            continue;
        beginInsertRows({}, row, row);
        m_entries.insert(row, current.at(row));
        endInsertRows();
        added = true;
    }
    if (!removed.isEmpty())
        emit entriesRemoved(removed);
    if (added)
        emit annotationsNeeded();
}

int ImageListModel::count() const
{
    return m_entries.size();
}

QStringList ImageListModel::unannotatedFiles() const
{
    QStringList files;
    for (const Entry &entry : m_entries) {
        if (!entry.annotated)
            files.append(entry.fileUrl.toLocalFile());
    }
    return files;
}

void ImageListModel::setEntryAnnotation(int row, const Annotation &annotation)
{
    Entry &entry = m_entries[row];
    const bool changed = !(entry.annotation == annotation);
    entry.annotation = annotation;
    entry.annotated = true;
    if (changed) {
        const QModelIndex at = index(row);
        emit dataChanged(at, at, {RatingRole, ColorLabelRole, FlaggedRole});
    }
}

void ImageListModel::setAnnotation(const QString &localFile, const Annotation &annotation)
{
    for (int row = 0; row < int(m_entries.size()); ++row) {
        if (m_entries.at(row).fileUrl.toLocalFile() == localFile) {
            setEntryAnnotation(row, annotation);
            return;
        }
    }
}

void ImageListModel::addAnnotations(const QString &folder, const QHash<QString, Annotation> &annotations)
{
    if (folder != m_folderPath)
        return;
    for (int row = 0; row < int(m_entries.size()); ++row) {
        const Entry &entry = m_entries.at(row);
        if (entry.annotated)
            continue;
        const auto found = annotations.constFind(entry.fileUrl.toLocalFile());
        if (found != annotations.cend())
            setEntryAnnotation(row, *found);
    }
}

QStringList ImageListModel::patterns()
{
    QStringList patterns = {"*.jpg", "*.jpeg", "*.png", "*.tif", "*.tiff"};
    for (const QString &extension : RawDecoder::supportedExtensions()) {
        patterns.append(QStringLiteral("*.%1").arg(extension));
        patterns.append(QStringLiteral("*.%1").arg(extension.toUpper()));
    }
    return patterns;
}
