#ifndef IPR_RAW_NOISEPROFILES_H
#define IPR_RAW_NOISEPROFILES_H

#include "NoiseLaw.h"
#include "NoiseReport.h"

#include <QString>
#include <QStringList>

#include <optional>
#include <vector>

// The local noise profiles: the qualification reports the user made or imported, kept in a folder
// of the application data, a disabled one in its "disabled" subfolder. Their qualified laws join
// the shipped catalogue for every consumer (neural development, HDR, stacking): for the same camera
// and RAW mode, a local ISO replaces the shipped one and a new ISO joins it. A local law serves its
// declared RAW mode only.
namespace NoiseProfiles {

struct Entry
{
    QString path;
    NoiseReport::Report report;
    bool enabled = true;
};

// <application data>/noise-profiles.
QString defaultFolder();

// The profiles of a folder, enabled then disabled, each sorted by file name. A file that does not
// read as a report is left aside and named in `problems`.
std::vector<Entry> list(const QString &folder, QStringList *problems = nullptr);

// Writes a report with at least one qualified ISO as an enabled profile; its path, or empty with
// a reason. An existing file is never replaced.
QString save(const QString &folder, const NoiseReport::Report &report, QString *reason);
// Copies a report file into the folder after checking it; its new path, or empty with a reason.
QString import(const QString &folder, const QString &file, QString *reason);
// Copies a profile to `target`, never replacing a file.
bool exportTo(const Entry &entry, const QString &target, QString *reason);
// Moves a profile between the folder and its disabled subfolder.
bool setEnabled(const QString &folder, const Entry &entry, bool enabled, QString *reason);
bool remove(const Entry &entry, QString *reason);

// The qualified laws of a report as a catalogue camera; nullopt when no ISO is qualified.
std::optional<NoiseLaw::CatalogCamera> camera(const NoiseReport::Report &report, const QString &proof);
// The shipped catalogue with the enabled local laws.
NoiseLaw::Catalog withLocal(const NoiseLaw::Catalog &shipped, const std::vector<Entry> &entries);
// What the consumers use: the shipped catalogue (`shippedPath`) with the enabled profiles of the
// default folder; nullopt with a reason when the shipped catalogue does not load.
std::optional<NoiseLaw::Catalog> catalog(QString *reason,
                                         const QString &shippedPath = QStringLiteral(":/config/noise-laws.json"),
                                         const QString &folder = defaultFolder());

} // namespace NoiseProfiles

#endif // IPR_RAW_NOISEPROFILES_H
