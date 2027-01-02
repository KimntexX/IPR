#include "PresetLibrary.h"

#include "BuiltinPresets.h"
#include "PresetFormats.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <QStandardPaths>

#include <algorithm>

namespace {

const QString BuiltinPrefix = QStringLiteral("builtin/");

// A file name for a preset's name: the characters no file system takes are replaced.
QString fileStem(const QString &name)
{
    QString stem;
    for (const QChar character : name.trimmed()) {
        const bool forbidden = character.unicode() < 32 || QStringLiteral("\\/:*?\"<>|").contains(character);
        stem.append(forbidden ? QLatin1Char('_') : character);
    }
    stem = stem.left(80);
    while (stem.endsWith(QLatin1Char('.')) || stem.endsWith(QLatin1Char(' ')))
        stem.chop(1);
    return stem.isEmpty() ? QStringLiteral("preset") : stem;
}

QString localPath(const QUrl &url)
{
    return url.isLocalFile() ? url.toLocalFile() : url.toString();
}

} // namespace

PresetLibrary::PresetLibrary(QString folder, QObject *parent)
    : QObject(parent), m_folder(std::move(folder))
{
    reload();
}

QString PresetLibrary::defaultFolder()
{
    const QString data = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    return data.isEmpty() ? QString() : QDir(data).filePath(QStringLiteral("presets"));
}

void PresetLibrary::reload()
{
    std::vector<Entry> entries;
    for (const BuiltinPresets::Entry &builtin : BuiltinPresets::all())
        entries.push_back({BuiltinPrefix + builtin.key, QString(), builtin.preset, true});
    std::vector<Entry> own;
    if (!m_folder.isEmpty()) {
        const QDir folder(m_folder);
        const QFileInfoList files = folder.entryInfoList({QStringLiteral("*.") + Preset::Suffix}, QDir::Files);
        for (const QFileInfo &file : files) {
            if (file.size() > Preset::MaxBytes)
                continue;
            QFile input(file.absoluteFilePath());
            if (!input.open(QIODevice::ReadOnly))
                continue;
            if (std::optional<Preset::Document> preset = Preset::decode(input.readAll()))
                own.push_back({file.fileName(), file.absoluteFilePath(), std::move(*preset), false});
        }
    }
    std::sort(own.begin(), own.end(), [](const Entry &left, const Entry &right) {
        const int category = QString::localeAwareCompare(left.preset.category, right.preset.category);
        return category != 0 ? category < 0 : QString::localeAwareCompare(left.preset.name, right.preset.name) < 0;
    });
    entries.insert(entries.end(), own.begin(), own.end());
    m_entries = std::move(entries);
    emit changed();
}

QVariantList PresetLibrary::presets() const
{
    QVariantList list;
    for (const Entry &entry : m_entries) {
        QStringList keys;
        QStringList labels;
        for (const Preset::Group group : entry.preset.groups) {
            keys.append(Preset::key(group));
            labels.append(Preset::label(group));
        }
        list.append(QVariantMap{
            {QStringLiteral("id"), entry.id},
            {QStringLiteral("name"), entry.preset.name},
            {QStringLiteral("category"), entry.preset.category},
            {QStringLiteral("builtIn"), entry.builtIn},
            {QStringLiteral("readOnly"), entry.builtIn || entry.preset.format == Preset::Format::Newer},
            {QStringLiteral("groups"), keys},
            {QStringLiteral("groupLabels"), labels}});
    }
    return list;
}

QStringList PresetLibrary::categories() const
{
    QStringList categories;
    for (const Entry &entry : m_entries)
        if (!categories.contains(entry.preset.category))
            categories.append(entry.preset.category);
    return categories;
}

QVariantList PresetLibrary::groups()
{
    QVariantList list;
    for (const Preset::Group group : Preset::groups())
        list.append(QVariantMap{{QStringLiteral("key"), Preset::key(group)},
                                {QStringLiteral("label"), Preset::label(group)},
                                {QStringLiteral("checked"), Preset::checkedByDefault(group)}});
    return list;
}

QStringList PresetLibrary::importFilters()
{
    return PresetFormats::readFilters();
}

QStringList PresetLibrary::exportFilters()
{
    return PresetFormats::writeFilters();
}

const PresetLibrary::Entry *PresetLibrary::find(const QString &id) const
{
    const auto found = std::find_if(m_entries.begin(), m_entries.end(),
                                    [&id](const Entry &entry) { return entry.id == id; });
    return found == m_entries.end() ? nullptr : &*found;
}

std::optional<Preset::Document> PresetLibrary::preset(const QString &id) const
{
    const Entry *entry = find(id);
    return entry ? std::optional(entry->preset) : std::nullopt;
}

// Why the name cannot be used in this category, empty when it can.
QString PresetLibrary::nameTaken(const QString &name, const QString &category, const QString &except) const
{
    if (name.trimmed().isEmpty())
        return tr("Donnez un nom au préréglage.");
    for (const Entry &entry : m_entries)
        if (entry.id != except && entry.preset.category.compare(category.trimmed(), Qt::CaseInsensitive) == 0 &&
            entry.preset.name.compare(name.trimmed(), Qt::CaseInsensitive) == 0)
            return tr("Un préréglage « %1 » existe déjà dans « %2 ».").arg(name.trimmed(), category.trimmed());
    return {};
}

QString PresetLibrary::write(const QString &path, const Preset::Document &preset) const
{
    if (m_folder.isEmpty() || !QDir().mkpath(m_folder))
        return tr("Le dossier des préréglages ne peut pas être créé.");
    QSaveFile file(path);
    const QByteArray bytes = Preset::encode(preset);
    if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() || !file.commit())
        return tr("Le préréglage n’a pas pu être enregistré : vérifiez les permissions du dossier %1.")
            .arg(QDir::toNativeSeparators(m_folder));
    return {};
}

QString PresetLibrary::freePath(const QString &name) const
{
    const QDir folder(m_folder);
    const QString stem = fileStem(name);
    QString path = folder.filePath(stem + QLatin1Char('.') + Preset::Suffix);
    for (int copy = 2; QFileInfo::exists(path); ++copy)
        path = folder.filePath(QStringLiteral("%1 (%2).%3").arg(stem).arg(copy).arg(Preset::Suffix));
    return path;
}

QString PresetLibrary::add(const Preset::Document &preset, QString *error)
{
    const auto fail = [error](const QString &message) {
        if (error) *error = message;
        return QString();
    };
    Preset::Document stored = preset;
    stored.format = Preset::Format::Current;
    if (stored.category.trimmed().isEmpty())
        stored.category = tr("Mes préréglages");
    if (stored.groups.empty())
        return fail(tr("Choisissez au moins un groupe de réglages."));
    if (const QString taken = nameTaken(stored.name, stored.category, {}); !taken.isEmpty())
        return fail(taken);
    if (m_folder.isEmpty())
        return fail(tr("Le dossier des préréglages est introuvable."));
    const QString path = freePath(stored.name);
    if (const QString failed = write(path, stored); !failed.isEmpty())
        return fail(failed);
    reload();
    return QFileInfo(path).fileName();
}

QString PresetLibrary::replaceSettings(const QString &id, const Preset::Document &settings)
{
    const Entry *entry = find(id);
    if (!entry)
        return tr("Ce préréglage n’existe plus.");
    if (entry->builtIn || entry->preset.format == Preset::Format::Newer)
        return tr("Les préréglages d’IPR et ceux d’une version plus récente ne se modifient pas.");
    if (settings.groups.empty())
        return tr("Choisissez au moins un groupe de réglages.");
    Preset::Document stored = settings;
    stored.name = entry->preset.name;
    stored.category = entry->preset.category;
    stored.format = Preset::Format::Current;
    if (const QString failed = write(entry->path, stored); !failed.isEmpty())
        return failed;
    reload();
    return {};
}

QString PresetLibrary::rename(const QString &id, const QString &name, const QString &category)
{
    const Entry *entry = find(id);
    if (!entry)
        return tr("Ce préréglage n’existe plus.");
    if (entry->builtIn || entry->preset.format == Preset::Format::Newer)
        return tr("Les préréglages d’IPR et ceux d’une version plus récente ne se modifient pas.");
    const QString shownCategory = category.trimmed().isEmpty() ? tr("Mes préréglages") : category.trimmed();
    if (const QString taken = nameTaken(name, shownCategory, id); !taken.isEmpty())
        return taken;
    Preset::Document stored = entry->preset;
    stored.name = name.trimmed();
    stored.category = shownCategory;
    if (const QString failed = write(entry->path, stored); !failed.isEmpty())
        return failed;
    reload();
    return {};
}

QString PresetLibrary::remove(const QString &id)
{
    const Entry *entry = find(id);
    if (!entry)
        return tr("Ce préréglage n’existe plus.");
    if (entry->builtIn)
        return tr("Les préréglages d’IPR ne se suppriment pas.");
    if (!QFile::remove(entry->path))
        return tr("Le fichier du préréglage n’a pas pu être supprimé.");
    reload();
    return {};
}

QString PresetLibrary::exportFile(const QString &id, const QUrl &target)
{
    const Entry *entry = find(id);
    if (!entry)
        return tr("Ce préréglage n’existe plus.");
    QString path = localPath(target);
    if (path.isEmpty())
        return tr("Choisissez un fichier local.");
    if (QFileInfo(path).suffix().isEmpty())
        path += QLatin1Char('.') + Preset::Suffix;
    const PresetFormats::Format *format = PresetFormats::formatOf(path);
    if (!format || !format->write)
        return tr("IPR n’écrit pas les préréglages dans ce format.");
    QStringList notes;
    const std::optional<QByteArray> bytes = format->write(entry->preset, notes);
    if (!bytes)
        return tr("Ce préréglage ne peut pas être écrit au format %1.").arg(format->name);
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly) || file.write(*bytes) != bytes->size() || !file.commit())
        return tr("Le fichier %1 n’a pas pu être écrit.").arg(QDir::toNativeSeparators(path));
    return {};
}

QVariantMap PresetLibrary::importFile(const QUrl &source)
{
    QVariantMap result;
    const auto fail = [&result](const QString &message) {
        result.insert(QStringLiteral("error"), message);
        return result;
    };
    const QString path = localPath(source);
    const PresetFormats::Format *format = PresetFormats::formatOf(path);
    if (!format || !format->read)
        return fail(tr("IPR ne lit pas les préréglages de ce format."));
    QFile input(path);
    if (QFileInfo(path).size() > Preset::MaxBytes || !input.open(QIODevice::ReadOnly))
        return fail(tr("Le fichier %1 ne peut pas être lu.").arg(QFileInfo(path).fileName()));
    PresetFormats::Conversion conversion = format->read(input.readAll());
    if (!conversion.preset)
        return fail(conversion.error);
    Preset::Document preset = std::move(*conversion.preset);
    if (preset.name.trimmed().isEmpty())
        preset.name = QFileInfo(path).completeBaseName();
    if (preset.category.trimmed().isEmpty())
        preset.category = tr("Mes préréglages");
    // Imported twice, or under the name of one of the user's: kept beside it.
    const QString name = preset.name;
    for (int copy = 2; copy < 1000 && !nameTaken(preset.name, preset.category, {}).isEmpty(); ++copy)
        preset.name = QStringLiteral("%1 (%2)").arg(name).arg(copy);
    QString error;
    const QString id = add(preset, &error);
    if (id.isEmpty())
        return fail(error);
    result.insert(QStringLiteral("id"), id);
    result.insert(QStringLiteral("notes"), conversion.notes);
    return result;
}
