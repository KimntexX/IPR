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
    default:
        return {};
    }
}

QHash<int, QByteArray> ImageListModel::roleNames() const
{
    return {{FileNameRole, "fileName"}, {FileUrlRole, "fileUrl"}};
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
    m_folderPath = folder.toLocalFile();
    m_entries = listFolder(m_folderPath);
    if (!m_folderPath.isEmpty())
        m_watcher.addPath(m_folderPath);
    endResetModel();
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
    for (int row = 0; row < int(current.size()); ++row) {
        if (row < int(m_entries.size()) && m_entries.at(row).fileName == current.at(row).fileName)
            continue;
        beginInsertRows({}, row, row);
        m_entries.insert(row, current.at(row));
        endInsertRows();
    }
    if (!removed.isEmpty())
        emit entriesRemoved(removed);
}

int ImageListModel::count() const
{
    return m_entries.size();
}

QStringList ImageListModel::localFiles(int first, int last) const
{
    QStringList files;
    const int entryCount = static_cast<int>(m_entries.size());
    first = std::max(0, first);
    last = std::min(last, entryCount - 1);
    for (int index = first; index <= last; ++index)
        files.append(m_entries.at(index).fileUrl.toLocalFile());
    return files;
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
