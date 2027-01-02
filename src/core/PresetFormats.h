#ifndef IPR_CORE_PRESETFORMATS_H
#define IPR_CORE_PRESETFORMATS_H

#include "Preset.h"

#include <QByteArray>
#include <QString>
#include <QStringList>

#include <functional>
#include <optional>
#include <vector>

// The preset formats IPR reads and writes: importing converts a file into an IPR preset, exporting
// converts an IPR preset into the format chosen. Only IPR's own format is known today; another
// application's (Lightroom's .xmp, DxO's .preset) is added here as one more Format, read as a black box
// from the files the user exports, with what it could not convert said in the notes.
namespace PresetFormats {

// A file read: the preset, or why it was refused; notes list what was approximated or left out.
struct Conversion
{
    std::optional<Preset::Document> preset;
    QString error;
    QStringList notes;
};

struct Format
{
    QString id;          // "ipr"
    QString name;        // shown in the file dialogs
    QStringList suffixes;   // lower case, without the dot
    std::function<Conversion(const QByteArray &bytes)> read;
    // The file's bytes, or nothing when the preset cannot be written in this format; may be empty
    // for a format that is only read.
    std::function<std::optional<QByteArray>(const Preset::Document &preset, QStringList &notes)> write;
};

const std::vector<Format> &formats();
// The format of a file, by its suffix; null for none.
const Format *formatOf(const QString &fileName);
// For the file dialogs: "IPR presets (*.iprpreset)", one per format, reading or writing.
QStringList readFilters();
QStringList writeFilters();

} // namespace PresetFormats

#endif // IPR_CORE_PRESETFORMATS_H
