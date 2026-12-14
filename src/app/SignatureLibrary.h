#ifndef IPR_APP_SIGNATURELIBRARY_H
#define IPR_APP_SIGNATURELIBRARY_H

#include "PhotoSignature.h"

#include <QObject>
#include <QString>
#include <QTimer>
#include <QVariantList>
#include <QVector>

#include <optional>

// The user's named signatures (Édition > Signatures…), and the one written on every export when
// the user asks for it. Kept in a JSON file of the configuration folder; a change is saved after
// a short pause, and at the latest when the library is destroyed.
class SignatureLibrary : public QObject
{
    Q_OBJECT
    // Each signature: id, then the style of PhotoSignature::toVariant.
    Q_PROPERTY(QVariantList signatures READ signatures NOTIFY changed)
    Q_PROPERTY(QString defaultId READ defaultId WRITE setDefaultId NOTIFY changed)
    // Every export of a photo without a signature of its own carries the default one.
    Q_PROPERTY(bool automatic READ automatic WRITE setAutomatic NOTIFY changed)
    // Why the last save failed; empty once a save succeeds.
    Q_PROPERTY(QString saveError READ saveError NOTIFY saveErrorChanged)

public:
    explicit SignatureLibrary(QString path, QObject *parent = nullptr);
    ~SignatureLibrary() override;

    QVariantList signatures() const;
    QString defaultId() const { return m_defaultId; }
    void setDefaultId(const QString &id);
    bool automatic() const { return m_automatic; }
    void setAutomatic(bool automatic);
    QString saveError() const { return m_saveError; }

    // A new signature, a copy of one, its removal; each returns or takes its id.
    Q_INVOKABLE QString create();
    Q_INVOKABLE QString duplicate(const QString &id);
    Q_INVOKABLE void remove(const QString &id);
    // Changes the values given (keys of PhotoSignature::toVariant); false for an unknown id.
    Q_INVOKABLE bool update(const QString &id, const QVariantMap &values);
    // The style of a signature, empty for an unknown id.
    Q_INVOKABLE QVariantMap signature(const QString &id) const;

    // The style written on every export, none when the user did not ask for it.
    std::optional<PhotoSignature::Style> automaticStyle() const;
    // Writes the pending change now; false when the file could not be written.
    bool save();

signals:
    void changed();
    void automaticStyleChanged();
    void saveErrorChanged();

private:
    struct Entry
    {
        QString id;
        PhotoSignature::Style style;
    };
    void load();
    void touch();
    int indexOf(const QString &id) const;
    QString uniqueName(const QString &base) const;

    QString m_path;
    QVector<Entry> m_entries;
    QString m_defaultId;
    bool m_automatic = false;
    QString m_saveError;
    QTimer m_saveDelay;
};

#endif // IPR_APP_SIGNATURELIBRARY_H
