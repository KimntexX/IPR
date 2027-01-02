#include "Preset.h"

#include "RecipeCodec.h"
#include "Sidecar.h"

#include <QCborArray>
#include <QCborValue>
#include <QCoreApplication>

#include <algorithm>

namespace Preset {
namespace {

struct GroupInfo
{
    Group group;
    const char *key;
    const char *label;   // translated in the "Preset" context
    QStringList fields;
    bool checked;
};

const std::vector<GroupInfo> &table()
{
    static const std::vector<GroupInfo> groups{
        {Group::Light, "light", QT_TRANSLATE_NOOP("Preset", "Lumière"),
         {QStringLiteral("brightness"), QStringLiteral("contrast"), QStringLiteral("highlights"),
          QStringLiteral("shadows"), QStringLiteral("whites"), QStringLiteral("blacks")}, true},
        {Group::BlackAndWhite, "blackAndWhite", QT_TRANSLATE_NOOP("Preset", "Noir et blanc"),
         {QStringLiteral("grayscale")}, true},
        {Group::ToneCurve, "toneCurve", QT_TRANSLATE_NOOP("Preset", "Courbe de tonalité"),
         {QStringLiteral("toneCurves")}, true},
        {Group::WhiteBalance, "whiteBalance", QT_TRANSLATE_NOOP("Preset", "Balance des blancs"),
         {QStringLiteral("temperature"), QStringLiteral("tint")}, false},
        {Group::Color, "color", QT_TRANSLATE_NOOP("Preset", "Vibrance et saturation"),
         {QStringLiteral("vibrance"), QStringLiteral("saturation")}, true},
        {Group::ColorMixer, "colorMixer", QT_TRANSLATE_NOOP("Preset", "Mélangeur de couleurs"),
         {QStringLiteral("mixerHue"), QStringLiteral("mixerSaturation"), QStringLiteral("mixerLuminance")}, true},
        {Group::PointColor, "pointColor", QT_TRANSLATE_NOOP("Preset", "Couleur du point"),
         {QStringLiteral("pointColor")}, true},
        {Group::ColorGrading, "colorGrading", QT_TRANSLATE_NOOP("Preset", "Color grading"),
         {QStringLiteral("gradingHue"), QStringLiteral("gradingSaturation"), QStringLiteral("gradingLuminance"),
          QStringLiteral("gradingBlending"), QStringLiteral("gradingBalance")}, true},
        {Group::Effects, "effects", QT_TRANSLATE_NOOP("Preset", "Effets"),
         {QStringLiteral("texture"), QStringLiteral("clarity"), QStringLiteral("dehaze"),
          QStringLiteral("grain"), QStringLiteral("blur")}, true},
        {Group::NoiseReduction, "noiseReduction", QT_TRANSLATE_NOOP("Preset", "Réduction du bruit"),
         {QStringLiteral("denoiseLuminance"), QStringLiteral("denoiseChrominance")}, true},
        {Group::Sharpening, "sharpening", QT_TRANSLATE_NOOP("Preset", "Netteté"),
         {QStringLiteral("sharpeningAmount"), QStringLiteral("sharpeningRadius"),
          QStringLiteral("sharpeningMasking")}, true},
    };
    return groups;
}

const GroupInfo &info(Group group)
{
    const auto &groups = table();
    return *std::find_if(groups.begin(), groups.end(), [group](const GroupInfo &entry) { return entry.group == group; });
}

// In the order of groups(), each once.
std::vector<Group> ordered(const std::vector<Group> &chosen)
{
    std::vector<Group> result;
    for (const Group group : Preset::groups())
        if (std::find(chosen.begin(), chosen.end(), group) != chosen.end())
            result.push_back(group);
    return result;
}

// The fields of `source` that belong to `groups`.
QCborMap fieldsOf(const QCborMap &source, const std::vector<Group> &groups)
{
    QCborMap result;
    for (const Group group : groups)
        for (const QString &field : fields(group))
            if (source.contains(field))
                result.insert(field, source.value(field));
    return result;
}

} // namespace

const std::vector<Group> &groups()
{
    static const std::vector<Group> all = [] {
        std::vector<Group> result;
        for (const GroupInfo &entry : table())
            result.push_back(entry.group);
        return result;
    }();
    return all;
}

QString key(Group group)
{
    return QString::fromLatin1(info(group).key);
}

std::optional<Group> groupNamed(const QString &key)
{
    for (const GroupInfo &entry : table())
        if (key == QLatin1String(entry.key))
            return entry.group;
    return std::nullopt;
}

QString label(Group group)
{
    return QCoreApplication::translate("Preset", info(group).label);
}

QStringList fields(Group group)
{
    return info(group).fields;
}

const QStringList &photoFields()
{
    static const QStringList fields{QStringLiteral("geometry"), QStringLiteral("localMasks"),
                                    QStringLiteral("retouches"), QStringLiteral("signature")};
    return fields;
}

bool checkedByDefault(Group group)
{
    return info(group).checked;
}

Document capture(const EditRecipe::Settings &settings, const std::vector<Group> &groups,
                 const QString &name, const QString &category)
{
    Document preset;
    preset.name = name.trimmed();
    preset.category = category.trimmed();
    preset.groups = ordered(groups);
    preset.settings = fieldsOf(RecipeCodec::encodeSettings(settings), preset.groups);
    return preset;
}

std::optional<EditRecipe::Settings> applied(const Document &preset, const EditRecipe::Settings &photo)
{
    static const QCborMap neutral = RecipeCodec::encodeSettings(EditRecipe::Settings{});
    QCborMap merged = RecipeCodec::encodeSettings(photo);
    for (const Group group : preset.groups)
        for (const QString &field : fields(group))
            merged.insert(field, preset.settings.contains(field) ? preset.settings.value(field) : neutral.value(field));
    EditRecipe::Settings result = photo;
    if (!RecipeCodec::decodeSettings(merged, result) || !RecipeCodec::bound(result))
        return std::nullopt;
    return result;
}

QByteArray encode(const Document &preset)
{
    QCborArray groupKeys;
    for (const Group group : ordered(preset.groups))
        groupKeys.append(key(group));
    const QCborMap map{
        {QStringLiteral("iprPreset"), QCborMap{
            {QStringLiteral("format"), FormatVersion},
            {QStringLiteral("writer"), QCoreApplication::applicationVersion()},
            {QStringLiteral("settingsFormat"), Sidecar::FormatVersion}}},
        {QStringLiteral("name"), preset.name},
        {QStringLiteral("category"), preset.category},
        {QStringLiteral("groups"), groupKeys},
        {QStringLiteral("settings"), fieldsOf(preset.settings, ordered(preset.groups))}};
    return QCborValue(QCborKnownTags::Signature, map).toCbor();
}

std::optional<Document> decode(const QByteArray &bytes)
{
    if (bytes.size() > MaxBytes)
        return std::nullopt;
    QCborParserError error;
    QCborValue value = QCborValue::fromCbor(bytes, &error);
    if (error.error != QCborError::NoError)
        return std::nullopt;
    if (value.isTag() && value.tag() == QCborTag(QCborKnownTags::Signature))
        value = value.taggedValue();
    const QCborMap map = value.toMap();
    const qint64 format = map.value(QStringLiteral("iprPreset")).toMap().value(QStringLiteral("format")).toInteger(-1);
    if (format < 1)
        return std::nullopt;
    Document preset;
    preset.format = format > FormatVersion ? Format::Newer : format < FormatVersion ? Format::Older : Format::Current;
    preset.name = map.value(QStringLiteral("name")).toString().trimmed();
    preset.category = map.value(QStringLiteral("category")).toString().trimmed();
    if (preset.name.isEmpty())
        return std::nullopt;
    std::vector<Group> chosen;
    for (const QCborValue &entry : map.value(QStringLiteral("groups")).toArray())
        if (const std::optional<Group> group = groupNamed(entry.toString()))
            chosen.push_back(*group);
    preset.groups = ordered(chosen);
    preset.settings = fieldsOf(map.value(QStringLiteral("settings")).toMap(), preset.groups);
    // Read once as a recipe: a value out of type or bounds refuses the file, not the photo it reaches.
    EditRecipe::Settings probe;
    if (!RecipeCodec::decodeSettings(preset.settings, probe))
        return std::nullopt;
    return preset;
}

} // namespace Preset
