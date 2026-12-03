#include "NoiseProfiles.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QStandardPaths>

#include <algorithm>

namespace NoiseProfiles {
namespace {

constexpr qint64 MaximumReportBytes = 4 * 1024 * 1024;

QString disabledFolder(const QString &folder)
{
    return QDir(folder).filePath(QStringLiteral("disabled"));
}

std::optional<NoiseReport::Report> read(const QString &path, QString *reason)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        if (reason) *reason = QStringLiteral("cannot open %1").arg(QFileInfo(path).fileName());
        return std::nullopt;
    }
    if (file.size() > MaximumReportBytes) {
        if (reason) *reason = QStringLiteral("%1: larger than 4 MiB").arg(QFileInfo(path).fileName());
        return std::nullopt;
    }
    return NoiseReport::parse(file.readAll(), reason);
}

void collect(const QString &folder, bool enabled, std::vector<Entry> &entries, QStringList *problems)
{
    QDir dir(folder);
    for (const QString &name : dir.entryList({QStringLiteral("*.json")}, QDir::Files, QDir::Name)) {
        QString reason;
        const QString path = dir.filePath(name);
        if (std::optional<NoiseReport::Report> report = read(path, &reason))
            entries.push_back({path, std::move(*report), enabled});
        else if (problems)
            problems->append(QStringLiteral("%1: %2").arg(name, reason));
    }
}

// A file name of its own: make-model-mode-date, letters and digits only, never replacing a file.
QString freeName(const QString &folder, const NoiseReport::Report &report)
{
    static const QRegularExpression unsafe(QStringLiteral("[^A-Za-z0-9]+"));
    QString stem = QStringLiteral("%1-%2-%3-%4").arg(report.camera.make, report.camera.model, report.raw.mode,
                                                     report.measuredAtUtc.left(10));
    stem = stem.replace(unsafe, QStringLiteral("-")).toLower();
    const QDir dir(folder);
    QString path = dir.filePath(stem + QStringLiteral(".json"));
    for (int index = 2; QFileInfo::exists(path) || QFileInfo::exists(QDir(disabledFolder(folder)).filePath(QFileInfo(path).fileName())); ++index)
        path = dir.filePath(QStringLiteral("%1-%2.json").arg(stem).arg(index));
    return path;
}

QString bareModel(const QString &make, const QString &model)
{
    QString bare = model.trimmed();
    if (bare.startsWith(make.trimmed() + QLatin1Char(' '), Qt::CaseInsensitive))
        bare = bare.mid(make.trimmed().size() + 1).trimmed();
    return bare;
}

} // namespace

QString defaultFolder()
{
    return QDir(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)).filePath(QStringLiteral("noise-profiles"));
}

std::vector<Entry> list(const QString &folder, QStringList *problems)
{
    std::vector<Entry> entries;
    collect(folder, true, entries, problems);
    collect(disabledFolder(folder), false, entries, problems);
    return entries;
}

QString save(const QString &folder, const NoiseReport::Report &report, QString *reason)
{
    if (report.qualified.empty()) {
        if (reason) *reason = QStringLiteral("no qualified ISO to keep");
        return {};
    }
    if (!QDir().mkpath(folder)) {
        if (reason) *reason = QStringLiteral("cannot create %1").arg(folder);
        return {};
    }
    const QString path = freeName(folder, report);
    QFile file(path);
    const QByteArray json = NoiseReport::write(report);
    if (!file.open(QIODevice::NewOnly | QIODevice::WriteOnly) || file.write(json) != json.size()) {
        if (reason) *reason = QStringLiteral("cannot write %1").arg(QFileInfo(path).fileName());
        file.remove();
        return {};
    }
    return path;
}

QString import(const QString &folder, const QString &file, QString *reason)
{
    const std::optional<NoiseReport::Report> report = read(file, reason);
    if (!report)
        return {};
    return save(folder, *report, reason);
}

bool exportTo(const Entry &entry, const QString &target, QString *reason)
{
    if (QFileInfo::exists(target)) {
        if (reason) *reason = QStringLiteral("%1 already exists").arg(QFileInfo(target).fileName());
        return false;
    }
    if (!QFile::copy(entry.path, target)) {
        if (reason) *reason = QStringLiteral("cannot copy to %1").arg(target);
        return false;
    }
    return true;
}

bool setEnabled(const QString &folder, const Entry &entry, bool enabled, QString *reason)
{
    if (entry.enabled == enabled)
        return true;
    const QString destination = enabled ? folder : disabledFolder(folder);
    if (!QDir().mkpath(destination)) {
        if (reason) *reason = QStringLiteral("cannot create %1").arg(destination);
        return false;
    }
    const QString target = QDir(destination).filePath(QFileInfo(entry.path).fileName());
    if (QFileInfo::exists(target) || !QFile::rename(entry.path, target)) {
        if (reason) *reason = QStringLiteral("cannot move %1").arg(QFileInfo(entry.path).fileName());
        return false;
    }
    return true;
}

bool remove(const Entry &entry, QString *reason)
{
    if (!QFile::remove(entry.path)) {
        if (reason) *reason = QStringLiteral("cannot remove %1").arg(QFileInfo(entry.path).fileName());
        return false;
    }
    return true;
}

std::optional<NoiseLaw::CatalogCamera> camera(const NoiseReport::Report &report, const QString &proof)
{
    if (report.qualified.empty())
        return std::nullopt;
    NoiseLaw::CatalogCamera camera;
    camera.make = report.camera.make.trimmed();
    camera.model = bareModel(report.camera.make, report.camera.model);
    camera.mode = report.raw.mode;
    camera.proof = proof;
    for (const NoiseReport::QualifiedIso &qualified : report.qualified) {
        NoiseLaw::CatalogIso iso;
        iso.iso = qualified.iso;
        for (size_t site = 0; site < 4; ++site) {
            iso.shotSlope[site] = qualified.positions[site].shotSlope;
            iso.readVariance[site] = qualified.positions[site].readVariance;
        }
        camera.isos.push_back(iso);
    }
    std::sort(camera.isos.begin(), camera.isos.end(),
              [](const NoiseLaw::CatalogIso &a, const NoiseLaw::CatalogIso &b) { return a.iso < b.iso; });
    return camera;
}

NoiseLaw::Catalog withLocal(const NoiseLaw::Catalog &shipped, const std::vector<Entry> &entries)
{
    NoiseLaw::Catalog merged = shipped;
    for (const Entry &entry : entries) {
        if (!entry.enabled)
            continue;
        const auto local = camera(entry.report, QStringLiteral("local profile %1").arg(QFileInfo(entry.path).fileName()));
        if (!local)
            continue;
        auto same = std::find_if(merged.cameras.begin(), merged.cameras.end(), [&](const NoiseLaw::CatalogCamera &c) {
            return c.make.compare(local->make, Qt::CaseInsensitive) == 0 &&
                   c.model.compare(local->model, Qt::CaseInsensitive) == 0 && c.mode == local->mode;
        });
        if (same == merged.cameras.end()) {
            merged.cameras.push_back(*local);
            continue;
        }
        for (const NoiseLaw::CatalogIso &iso : local->isos) {
            auto existing = std::find_if(same->isos.begin(), same->isos.end(),
                                         [&](const NoiseLaw::CatalogIso &e) { return e.iso == iso.iso; });
            if (existing != same->isos.end()) *existing = iso;
            else same->isos.push_back(iso);
        }
        std::sort(same->isos.begin(), same->isos.end(),
                  [](const NoiseLaw::CatalogIso &a, const NoiseLaw::CatalogIso &b) { return a.iso < b.iso; });
        same->proof += QStringLiteral(" + ") + local->proof;
    }
    return merged;
}

std::optional<NoiseLaw::Catalog> catalog(QString *reason, const QString &shippedPath, const QString &folder)
{
    std::optional<NoiseLaw::Catalog> shipped = NoiseLaw::loadCatalog(shippedPath, reason);
    if (!shipped)
        return std::nullopt;
    return withLocal(*shipped, list(folder));
}

} // namespace NoiseProfiles
