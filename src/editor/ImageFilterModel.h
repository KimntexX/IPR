#ifndef IPR_EDITOR_IMAGEFILTERMODEL_H
#define IPR_EDITOR_IMAGEFILTERMODEL_H

#include <QSortFilterProxyModel>
#include <QString>
#include <QStringList>

// The film strip as filtered by the user: the photos with at least some stars, one of the chosen
// colour labels and, if asked, the flag; all the criteria together. The open photo stays shown even
// when it no longer matches, so that changing its stars does not take it from under the user: it
// leaves the strip when another photo opens. The filter holds for the session, across folders.
class ImageFilterModel final : public QSortFilterProxyModel
{
    Q_OBJECT
    Q_PROPERTY(int minimumRating READ minimumRating WRITE setMinimumRating NOTIFY criteriaChanged)
    Q_PROPERTY(QStringList colorLabels READ colorLabels WRITE setColorLabels NOTIFY criteriaChanged)
    Q_PROPERTY(bool flaggedOnly READ flaggedOnly WRITE setFlaggedOnly NOTIFY criteriaChanged)
    Q_PROPERTY(bool active READ active NOTIFY criteriaChanged)
    Q_PROPERTY(int count READ count NOTIFY countChanged)
    Q_PROPERTY(int totalCount READ totalCount NOTIFY countChanged)

public:
    explicit ImageFilterModel(QObject *parent = nullptr);

    int minimumRating() const { return m_minimumRating; }
    void setMinimumRating(int rating);
    QStringList colorLabels() const { return m_colorLabels; }
    // Unknown keys and repeats are dropped; the order is ColorLabel::keys().
    void setColorLabels(const QStringList &labels);
    bool flaggedOnly() const { return m_flaggedOnly; }
    void setFlaggedOnly(bool flaggedOnly);
    bool active() const;
    int count() const { return rowCount(); }
    int totalCount() const;
    Q_INVOKABLE void toggleColorLabel(const QString &label);
    Q_INVOKABLE void clear();

    // The open photo, shown whatever the criteria; empty when none is open.
    void setPinnedFile(const QString &localFile);
    // The local files of the shown rows first to last, bounded to the rows there are.
    QStringList localFiles(int first, int last) const;

signals:
    void criteriaChanged();
    void countChanged();

protected:
    bool filterAcceptsRow(int sourceRow, const QModelIndex &sourceParent) const override;

private:
    // Filters again after a criterion changed (invalidateRowsFilter: Qt 6.8 has no begin/endFilterChange).
    void endCriteriaChange();

    int m_minimumRating = 0;
    QStringList m_colorLabels;
    bool m_flaggedOnly = false;
    QString m_pinnedFile;
};

#endif // IPR_EDITOR_IMAGEFILTERMODEL_H
