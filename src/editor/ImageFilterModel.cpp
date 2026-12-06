#include "ImageFilterModel.h"

#include "ColorLabel.h"
#include "ImageListModel.h"

#include <QUrl>

#include <algorithm>

ImageFilterModel::ImageFilterModel(QObject *parent)
    : QSortFilterProxyModel(parent)
{
    // A photo whose stars or label change is filtered again at once.
    setDynamicSortFilter(true);
    for (auto signal : {&QAbstractItemModel::rowsInserted, &QAbstractItemModel::rowsRemoved})
        connect(this, signal, this, &ImageFilterModel::countChanged);
    connect(this, &QAbstractItemModel::modelReset, this, &ImageFilterModel::countChanged);
    connect(this, &QAbstractItemModel::layoutChanged, this, &ImageFilterModel::countChanged);
    connect(this, &QAbstractProxyModel::sourceModelChanged, this, [this] {
        if (QAbstractItemModel *source = sourceModel()) {
            // The total moves with the folder even when no shown row does.
            for (auto signal : {&QAbstractItemModel::rowsInserted, &QAbstractItemModel::rowsRemoved})
                connect(source, signal, this, &ImageFilterModel::countChanged);
            connect(source, &QAbstractItemModel::modelReset, this, &ImageFilterModel::countChanged);
        }
        emit countChanged();
    });
}

void ImageFilterModel::setMinimumRating(int rating)
{
    rating = std::clamp(rating, 0, 5);
    if (rating == m_minimumRating)
        return;
    beginFilterChange();
    m_minimumRating = rating;
    endCriteriaChange();
}

void ImageFilterModel::setColorLabels(const QStringList &labels)
{
    QStringList chosen;
    for (const QString &key : ColorLabel::keys()) {
        if (labels.contains(key))
            chosen.append(key);
    }
    if (chosen == m_colorLabels)
        return;
    beginFilterChange();
    m_colorLabels = chosen;
    endCriteriaChange();
}

void ImageFilterModel::setFlaggedOnly(bool flaggedOnly)
{
    if (flaggedOnly == m_flaggedOnly)
        return;
    beginFilterChange();
    m_flaggedOnly = flaggedOnly;
    endCriteriaChange();
}

bool ImageFilterModel::active() const
{
    return m_minimumRating > 0 || !m_colorLabels.isEmpty() || m_flaggedOnly;
}

int ImageFilterModel::totalCount() const
{
    return sourceModel() ? sourceModel()->rowCount() : 0;
}

void ImageFilterModel::toggleColorLabel(const QString &label)
{
    QStringList labels = m_colorLabels;
    if (!labels.removeAll(label))
        labels.append(label);
    setColorLabels(labels);
}

void ImageFilterModel::clear()
{
    if (!active())
        return;
    beginFilterChange();
    m_minimumRating = 0;
    m_colorLabels.clear();
    m_flaggedOnly = false;
    endCriteriaChange();
}

void ImageFilterModel::setPinnedFile(const QString &localFile)
{
    if (localFile == m_pinnedFile)
        return;
    beginFilterChange();
    m_pinnedFile = localFile;
    endFilterChange(Direction::Rows);
}

QStringList ImageFilterModel::localFiles(int first, int last) const
{
    QStringList files;
    first = std::max(0, first);
    last = std::min(last, rowCount() - 1);
    for (int row = first; row <= last; ++row)
        files.append(index(row, 0).data(ImageListModel::FileUrlRole).toUrl().toLocalFile());
    return files;
}

bool ImageFilterModel::filterAcceptsRow(int sourceRow, const QModelIndex &sourceParent) const
{
    if (!active())
        return true;
    const QModelIndex row = sourceModel()->index(sourceRow, 0, sourceParent);
    if (!m_pinnedFile.isEmpty() && row.data(ImageListModel::FileUrlRole).toUrl().toLocalFile() == m_pinnedFile)
        return true;
    return row.data(ImageListModel::RatingRole).toInt() >= m_minimumRating
           && (m_colorLabels.isEmpty() || m_colorLabels.contains(row.data(ImageListModel::ColorLabelRole).toString()))
           && (!m_flaggedOnly || row.data(ImageListModel::FlaggedRole).toBool());
}

void ImageFilterModel::endCriteriaChange()
{
    endFilterChange(Direction::Rows);
    emit criteriaChanged();
}
