#ifndef IPR_CORE_PRESET_H
#define IPR_CORE_PRESET_H

#include "EditRecipe.h"

#include <QByteArray>
#include <QCborMap>
#include <QString>
#include <QStringList>

#include <optional>
#include <vector>

// A development preset (#50): a name, a category and the values of some groups of settings, applied
// to a photo only when the user chooses it. The photo keeps every other setting, and what belongs to
// it alone: framing, masks, retouches and signature never travel in a preset.
//
// The .iprpreset file is a self-described CBOR document, as the .ipr sidecar: a header ("iprPreset":
// format, writer, format of its settings), the name, the category, the group keys and the settings,
// by the field names of RecipeCodec. Fields are read by name, so a preset of an older IPR converts on
// reading (decision of 2 January 2027, extending the audit C-13 exception); one of a newer IPR is
// read but never written.
namespace Preset {

inline constexpr int FormatVersion = 1;
inline const QString Suffix = QStringLiteral("iprpreset");
// Far above any preset: its settings weigh a few kilobytes.
inline constexpr qsizetype MaxBytes = 1024 * 1024;

// The groups a preset may carry, in the order of the settings panel.
enum class Group {
    Light,
    BlackAndWhite,
    ToneCurve,
    WhiteBalance,
    Color,
    ColorMixer,
    PointColor,
    ColorGrading,
    Effects,
    NoiseReduction,
    Sharpening
};

const std::vector<Group> &groups();
// The key written in a preset file, and the group it names.
QString key(Group group);
std::optional<Group> groupNamed(const QString &key);
// The name shown in the interface.
QString label(Group group);
// The recipe fields (the names of RecipeCodec::encodeSettings) a group carries.
QStringList fields(Group group);
// The recipe fields of each photo, which no preset carries.
const QStringList &photoFields();
// Checked when a preset is created: every group but the white balance, set by the light of each photo.
bool checkedByDefault(Group group);

// Where a preset file stands against this IPR.
enum class Format { Current, Older, Newer };

struct Document
{
    QString name;
    QString category;
    std::vector<Group> groups;   // in the order of groups(), without repetition
    QCborMap settings;           // the fields of its groups only
    Format format = Format::Current;   // set by decode(); encode() writes the current format
};

// The groups of `settings` as a preset. Groups are put in order; the name and category are trimmed.
Document capture(const EditRecipe::Settings &settings, const std::vector<Group> &groups,
                 const QString &name, const QString &category);
// The photo with the preset's groups, within the editor's ranges. A field of one of its groups that
// the preset lacks (saved before the field existed) takes its neutral value. Nothing for damaged values.
std::optional<EditRecipe::Settings> applied(const Document &preset, const EditRecipe::Settings &photo);

QByteArray encode(const Document &preset);
// Nothing for a damaged file, one without a name, or one whose settings cannot be read. Fields outside
// its groups are dropped, and so are the groups this IPR does not know.
std::optional<Document> decode(const QByteArray &bytes);

} // namespace Preset

#endif // IPR_CORE_PRESET_H
