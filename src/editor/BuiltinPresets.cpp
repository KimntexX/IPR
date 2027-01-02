#include "BuiltinPresets.h"

#include <QCoreApplication>

#include <functional>

namespace BuiltinPresets {
namespace {

using Group = Preset::Group;
using Settings = EditRecipe::Settings;

QString tr(const char *text)
{
    return QCoreApplication::translate("BuiltinPresets", text);
}

// A preset of `groups` holding the values `set` gives; the fields it leaves are neutral.
Entry make(const char *key, const char *category, const char *name, std::vector<Group> groups,
           const std::function<void(Settings &)> &set)
{
    Settings settings;
    set(settings);
    return {QString::fromLatin1(key), Preset::capture(settings, groups, tr(name), tr(category))};
}

// Every group but the white balance, which stays each photo's own.
std::vector<Group> allButWhiteBalance()
{
    std::vector<Group> groups;
    for (const Group group : Preset::groups())
        if (group != Group::WhiteBalance)
            groups.push_back(group);
    return groups;
}

} // namespace

const std::vector<Entry> &all()
{
    static const std::vector<Entry> presets{
        make("no-correction", QT_TRANSLATE_NOOP("BuiltinPresets", "Général"),
             QT_TRANSLATE_NOOP("BuiltinPresets", "Aucune correction"), allButWhiteBalance(), [](Settings &) {}),
        make("soft-contrast", QT_TRANSLATE_NOOP("BuiltinPresets", "Général"),
             QT_TRANSLATE_NOOP("BuiltinPresets", "Contraste doux"), {Group::Light}, [](Settings &s) {
                 s.contrast = -15; s.highlights = -20; s.shadows = 15;
             }),
        make("vivid", QT_TRANSLATE_NOOP("BuiltinPresets", "Général"),
             QT_TRANSLATE_NOOP("BuiltinPresets", "Éclatant"), {Group::Light, Group::Color, Group::Effects},
             [](Settings &s) { s.contrast = 15; s.vibrance = 25; s.clarity = 10; }),
        make("hdr-realistic", QT_TRANSLATE_NOOP("BuiltinPresets", "Général"),
             QT_TRANSLATE_NOOP("BuiltinPresets", "HDR réaliste"), {Group::Light, Group::Color, Group::Effects},
             [](Settings &s) {
                 s.highlights = -70; s.shadows = 60; s.whites = 10; s.blacks = -10;
                 s.vibrance = 10; s.clarity = 20;
             }),
        make("landscape-bright", QT_TRANSLATE_NOOP("BuiltinPresets", "Paysage"),
             QT_TRANSLATE_NOOP("BuiltinPresets", "Paysage lumineux"), {Group::Light, Group::Color, Group::Effects},
             [](Settings &s) {
                 s.contrast = 10; s.highlights = -30; s.shadows = 20;
                 s.vibrance = 20; s.clarity = 15; s.dehaze = 10;
             }),
        make("landscape-haze", QT_TRANSLATE_NOOP("BuiltinPresets", "Paysage"),
             QT_TRANSLATE_NOOP("BuiltinPresets", "Voile réduit"), {Group::Light, Group::Color, Group::Effects},
             [](Settings &s) { s.contrast = 5; s.vibrance = 10; s.dehaze = 30; }),
        make("portrait-soft", QT_TRANSLATE_NOOP("BuiltinPresets", "Portrait"),
             QT_TRANSLATE_NOOP("BuiltinPresets", "Portrait doux"), {Group::Light, Group::Color, Group::Effects},
             [](Settings &s) { s.highlights = -15; s.vibrance = 5; s.texture = -20; s.clarity = -10; }),
        make("portrait-bright", QT_TRANSLATE_NOOP("BuiltinPresets", "Portrait"),
             QT_TRANSLATE_NOOP("BuiltinPresets", "Portrait lumineux"), {Group::Light, Group::Color, Group::Effects},
             [](Settings &s) { s.brightness = 0.3f; s.shadows = 20; s.vibrance = 10; s.texture = -10; }),
        make("bw-neutral", QT_TRANSLATE_NOOP("BuiltinPresets", "Noir et blanc"),
             QT_TRANSLATE_NOOP("BuiltinPresets", "Noir et blanc neutre"), {Group::BlackAndWhite},
             [](Settings &s) { s.grayscale = true; }),
        make("bw-contrast", QT_TRANSLATE_NOOP("BuiltinPresets", "Noir et blanc"),
             QT_TRANSLATE_NOOP("BuiltinPresets", "Noir et blanc contrasté"),
             {Group::BlackAndWhite, Group::Light, Group::Effects}, [](Settings &s) {
                 s.grayscale = true; s.contrast = 30; s.whites = 15; s.blacks = -20; s.clarity = 20;
             }),
        make("bw-soft", QT_TRANSLATE_NOOP("BuiltinPresets", "Noir et blanc"),
             QT_TRANSLATE_NOOP("BuiltinPresets", "Noir et blanc doux"),
             {Group::BlackAndWhite, Group::Light, Group::Effects}, [](Settings &s) {
                 s.grayscale = true; s.contrast = -15; s.highlights = -20; s.shadows = 20; s.clarity = -10;
             }),
        make("bw-grain", QT_TRANSLATE_NOOP("BuiltinPresets", "Noir et blanc"),
             QT_TRANSLATE_NOOP("BuiltinPresets", "Noir et blanc granuleux"),
             {Group::BlackAndWhite, Group::Light, Group::Effects},
             [](Settings &s) { s.grayscale = true; s.contrast = 20; s.grain = 35; }),
    };
    return presets;
}

} // namespace BuiltinPresets
