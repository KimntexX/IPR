#ifndef IPR_EDITOR_PRESETLIBRARY_H
#define IPR_EDITOR_PRESETLIBRARY_H

#include "Preset.h"

#include <QObject>
#include <QString>
#include <QStringList>
#include <QUrl>
#include <QVariantList>
#include <QVariantMap>

#include <optional>
#include <vector>

// The presets offered (#50): IPR's, read-only, then the user's, one .iprpreset file each in their
// folder. Édition > Préréglages… manages the user's; the editor applies one and creates one from the
// open photo. A damaged file is left out of the list, never removed.
class PresetLibrary final : public QObject
{
    Q_OBJECT
    // Each preset: id, name, category, builtIn, readOnly (IPR's, or written by a newer IPR), groups
    // (keys) and groupLabels; IPR's first, then the user's by category and name.
    Q_PROPERTY(QVariantList presets READ presets NOTIFY changed)
    // The categories in the order of the list.
    Q_PROPERTY(QStringList categories READ categories NOTIFY changed)
    // Each group a preset may carry: key, label, checked (offered checked on creation).
    Q_PROPERTY(QVariantList groups READ groups CONSTANT)
    Q_PROPERTY(QStringList importFilters READ importFilters CONSTANT)
    Q_PROPERTY(QStringList exportFilters READ exportFilters CONSTANT)

public:
    // `folder`: where the user's presets live, created on the first one.
    explicit PresetLibrary(QString folder, QObject *parent = nullptr);

    // The folder of the configuration, by default.
    static QString defaultFolder();

    QVariantList presets() const;
    QStringList categories() const;
    static QVariantList groups();
    static QStringList importFilters();
    static QStringList exportFilters();

    std::optional<Preset::Document> preset(const QString &id) const;
    // A new preset of the user's; its id, or empty with *error set.
    QString add(const Preset::Document &preset, QString *error);
    // The settings of a preset of the user's, name and category kept; an error, empty when done.
    QString replaceSettings(const QString &id, const Preset::Document &settings);

    // Each returns an error, empty when done.
    Q_INVOKABLE QString rename(const QString &id, const QString &name, const QString &category);
    Q_INVOKABLE QString remove(const QString &id);
    Q_INVOKABLE QString exportFile(const QString &id, const QUrl &target);
    // Converts a file of a known format into a preset of the user's: id, error and notes (what was
    // approximated or left out).
    Q_INVOKABLE QVariantMap importFile(const QUrl &source);
    // Reads the folder again.
    Q_INVOKABLE void reload();

signals:
    void changed();

private:
    struct Entry
    {
        QString id;       // "builtin/<key>" for IPR's, the file name for the user's
        QString path;     // empty for IPR's
        Preset::Document preset;
        bool builtIn = false;
    };
    const Entry *find(const QString &id) const;
    QString nameTaken(const QString &name, const QString &category, const QString &except) const;
    QString write(const QString &path, const Preset::Document &preset) const;
    QString freePath(const QString &name) const;

    QString m_folder;
    std::vector<Entry> m_entries;
};

#endif // IPR_EDITOR_PRESETLIBRARY_H
