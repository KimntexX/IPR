#ifndef IPR_EDITOR_BUILTINPRESETS_H
#define IPR_EDITOR_BUILTINPRESETS_H

#include "Preset.h"

#include <QString>

#include <vector>

// The presets IPR provides, by category: read-only, never applied unless the user chooses one. A first
// set, to be revised from the intentions of DxO PhotoLab's presets, with IPR's own values.
namespace BuiltinPresets {

struct Entry
{
    QString key;   // stable: "landscape-bright"
    Preset::Document preset;
};

const std::vector<Entry> &all();

} // namespace BuiltinPresets

#endif // IPR_EDITOR_BUILTINPRESETS_H
