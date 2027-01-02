// Development presets (#50): the file format and its conversion, the groups a preset carries and
// leaves, the library of IPR's and the user's presets, and their application to a photo's recipe,
// in the editor and in a batch.
#include "BuiltinPresets.h"
#include "ExportService.h"
#include "Preset.h"
#include "PresetFormats.h"
#include "PresetLibrary.h"
#include "RecipeCodec.h"
#include "Sidecar.h"
#include "controlled_memory.h"
#include "imageeditor.h"
#include "imageprovider.h"

#include <QCborArray>
#include <QCborValue>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QGuiApplication>
#include <QImage>
#include <QTemporaryDir>
#include <QTimer>

#include <cmath>
#include <functional>
#include <limits>
#include <iostream>

namespace {

using Group = Preset::Group;
using Settings = EditRecipe::Settings;

bool check(bool condition, const char *message)
{
    if (!condition)
        std::cerr << "FAILED: " << message << '\n';
    return condition;
}

bool waitFor(const std::function<bool()> &done, int milliseconds = 20000)
{
    QEventLoop loop;
    QTimer poll;
    QObject::connect(&poll, &QTimer::timeout, &loop, [&] { if (done()) loop.quit(); });
    QTimer::singleShot(milliseconds, &loop, &QEventLoop::quit);
    poll.start(10);
    if (!done()) loop.exec();
    return done();
}

bool writeBytes(const QString &path, const QByteArray &bytes)
{
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size();
}

QString writeImage(const QString &directory, const QString &name)
{
    QImage image(32, 24, QImage::Format_RGBA8888);
    image.fill(QColor(90, 120, 150));
    const QString path = QDir(directory).filePath(name);
    return image.save(path, "PNG") ? path : QString();
}

// A photo edited everywhere: each group, and what belongs to the photo alone.
Settings editedPhoto()
{
    Settings photo;
    photo.brightness = 0.7f;
    photo.contrast = 20;
    photo.shadows = 30;
    photo.grayscale = true;
    photo.temperature = 4100;
    photo.tint = 12;
    photo.vibrance = 15;
    photo.mixerHue[2] = 18;
    photo.gradingHue[1] = 200;
    photo.gradingSaturation[1] = 25;
    photo.clarity = 35;
    photo.grain = 10;
    photo.denoiseLuminance = 22;
    photo.sharpeningAmount = 60;
    photo.toneCurves[0] = {{0.0f, 0.05f}, {1.0f, 0.95f}};
    photo.geometry.rotation = 3.5f;
    photo.geometry.cropWidth = 0.8;
    return photo;
}

int coreTests()
{
    // Every recipe field is either carried by one group, or left to each photo.
    QStringList classified = Preset::photoFields();
    bool once = true;
    for (const Group group : Preset::groups())
        for (const QString &field : Preset::fields(group)) {
            once = once && !classified.contains(field);
            classified.append(field);
        }
    Settings everything = editedPhoto();
    everything.localMasks.resize(1);
    everything.retouches.resize(1);
    everything.signature.state = PhotoSignature::State::Removed;
    bool known = true;
    const QCborMap encoded = RecipeCodec::encodeSettings(everything);
    for (const QCborValue &field : encoded.keys())
        known = known && classified.contains(field.toString());
    if (!check(once && known, "each recipe field belongs to one group, or to the photo")) return 1;
    for (const Group group : Preset::groups())
        if (!check(Preset::groupNamed(Preset::key(group)) == group && !Preset::label(group).isEmpty(),
                   "each group has a key read back and a label")) return 1;
    if (!check(!Preset::checkedByDefault(Group::WhiteBalance) && Preset::checkedByDefault(Group::Light),
               "the white balance is offered unchecked, the light checked")) return 1;

    // Capture keeps the fields of its groups only, in order, once each.
    const Settings photo = editedPhoto();
    const Preset::Document light = Preset::capture(photo, {Group::Effects, Group::Light, Group::Light},
                                                   QStringLiteral("  Doux  "), QStringLiteral(" Mes essais "));
    if (!check(light.name == QStringLiteral("Doux") && light.category == QStringLiteral("Mes essais") &&
               light.groups == std::vector<Group>({Group::Light, Group::Effects}) &&
               light.settings.contains(QStringLiteral("contrast")) && light.settings.contains(QStringLiteral("clarity")) &&
               !light.settings.contains(QStringLiteral("temperature")) && !light.settings.contains(QStringLiteral("geometry")),
               "a capture keeps its groups' fields, trimmed and ordered")) return 1;

    // Applied, only its groups change: the framing and the other groups stay the target's.
    Settings target;
    target.temperature = 6100;
    target.saturation = -40;
    target.blacks = 25;   // a field of Light the preset holds at zero
    target.geometry.rotation = -2.0f;
    const std::optional<Settings> applied = Preset::applied(light, target);
    if (!check(applied && applied->contrast == 20 && applied->shadows == 30 && applied->blacks == 0 &&
               std::abs(applied->brightness - 0.7f) < 1e-6f && applied->clarity == 35 && applied->grain == 10 &&
               applied->temperature == 6100 && applied->saturation == -40 && !applied->grayscale &&
               std::abs(applied->geometry.rotation + 2.0f) < 1e-6f,
               "a preset changes its groups only")) return 1;

    // A group whose field the preset lacks (saved before it existed) takes its neutral value.
    Preset::Document older = Preset::capture(photo, {Group::ColorGrading}, QStringLiteral("Ancien"), {});
    older.settings.remove(QStringLiteral("gradingLuminance"));
    older.settings.remove(QStringLiteral("gradingBlending"));
    Settings graded;
    graded.gradingLuminance[0] = 40;
    graded.gradingBlending = 80;
    const std::optional<Settings> fromOlder = Preset::applied(older, graded);
    if (!check(fromOlder && fromOlder->gradingLuminance[0] == 0 && fromOlder->gradingBlending == 50 &&
               fromOlder->gradingHue[1] == 200, "a field missing from an older preset takes its neutral value")) return 1;

    // The file: read back as written, tagged as the sidecars.
    const QByteArray bytes = Preset::encode(light);
    const std::optional<Preset::Document> read = Preset::decode(bytes);
    if (!check(read && read->name == light.name && read->category == light.category && read->groups == light.groups &&
               read->settings == light.settings && read->format == Preset::Format::Current,
               "a preset file is read back as written")) return 1;
    const QCborMap written = QCborValue::fromCbor(bytes).taggedValue().toMap();
    if (!check(written.value(QStringLiteral("iprPreset")).toMap().value(QStringLiteral("format")).toInteger() == 1 &&
               written.value(QStringLiteral("iprPreset")).toMap().value(QStringLiteral("settingsFormat")).toInteger() ==
                   Sidecar::FormatVersion, "the header names the preset and settings formats")) return 1;

    // Older and newer formats; fields outside the groups and unknown groups dropped.
    QCborMap map = written;
    QCborMap header = map.value(QStringLiteral("iprPreset")).toMap();
    header.insert(QStringLiteral("format"), 99);
    map.insert(QStringLiteral("iprPreset"), header);
    map.insert(QStringLiteral("groups"), QCborArray{QStringLiteral("light"), QStringLiteral("hologram")});
    QCborMap smuggled = map.value(QStringLiteral("settings")).toMap();
    smuggled.insert(QStringLiteral("geometry"), QCborMap{{QStringLiteral("rotation"), 45.0}});
    map.insert(QStringLiteral("settings"), smuggled);
    const std::optional<Preset::Document> newer = Preset::decode(QCborValue(map).toCbor());
    if (!check(newer && newer->format == Preset::Format::Newer && newer->groups == std::vector<Group>({Group::Light}) &&
               !newer->settings.contains(QStringLiteral("geometry")) && !newer->settings.contains(QStringLiteral("clarity")),
               "a newer preset is read, its unknown groups and foreign fields dropped")) return 1;

    // Refused: damaged bytes, no header, no name, a value of the wrong kind, an oversized file.
    QCborMap nameless = written;
    nameless.insert(QStringLiteral("name"), QStringLiteral("   "));
    QCborMap headless = written;
    headless.remove(QStringLiteral("iprPreset"));
    QCborMap damaged = written;
    QCborMap badSettings = damaged.value(QStringLiteral("settings")).toMap();
    badSettings.insert(QStringLiteral("brightness"), std::numeric_limits<double>::quiet_NaN());
    damaged.insert(QStringLiteral("settings"), badSettings);
    if (!check(!Preset::decode(QByteArray("not cbor")) && !Preset::decode(QByteArray()) &&
               !Preset::decode(QCborValue(nameless).toCbor()) && !Preset::decode(QCborValue(headless).toCbor()) &&
               !Preset::decode(QCborValue(damaged).toCbor()) &&
               !Preset::decode(QByteArray(Preset::MaxBytes + 1, '\0')),
               "a damaged, nameless, headless or oversized preset is refused")) return 1;

    // The formats: IPR's read and written, no other yet.
    const PresetFormats::Format *ipr = PresetFormats::formatOf(QStringLiteral("C:/x/Doux.IPRPRESET"));
    if (!check(ipr && ipr->id == QStringLiteral("ipr") && !PresetFormats::formatOf(QStringLiteral("doux.xmp")) &&
               PresetFormats::readFilters().size() == 1 && PresetFormats::writeFilters().size() == 1 &&
               PresetFormats::readFilters().first().contains(QStringLiteral("*.iprpreset")),
               "IPR's format is found by its suffix, and offered in the dialogs")) return 1;
    QStringList notes;
    const std::optional<QByteArray> converted = ipr->write(light, notes);
    const PresetFormats::Conversion back = ipr->read(converted.value_or(QByteArray()));
    const PresetFormats::Conversion refused = ipr->read(QByteArray("x"));
    if (!check(back.preset && back.preset->settings == light.settings && back.notes.isEmpty() &&
               !refused.preset && !refused.error.isEmpty(), "the IPR converter reads what it writes, and says a refusal")) return 1;

    // IPR's presets: readable, named, and each changes something within the controls' ranges.
    QStringList keys;
    for (const BuiltinPresets::Entry &entry : BuiltinPresets::all()) {
        keys.append(entry.key);
        const std::optional<Settings> result = Preset::applied(entry.preset, editedPhoto());
        if (!check(!entry.preset.name.isEmpty() && !entry.preset.category.isEmpty() && !entry.preset.groups.empty() &&
                   result && Preset::decode(Preset::encode(entry.preset)).has_value(),
                   "each IPR preset is named, grouped and applicable")) return 1;
        if (!check(std::find(entry.preset.groups.begin(), entry.preset.groups.end(), Group::WhiteBalance) ==
                   entry.preset.groups.end(), "no IPR preset sets the white balance")) return 1;
    }
    keys.removeDuplicates();
    if (!check(keys.size() == int(BuiltinPresets::all().size()), "IPR's presets have distinct keys")) return 1;
    return 0;
}

int libraryTests()
{
    QTemporaryDir directory;
    const QString folder = QDir(directory.path()).filePath(QStringLiteral("presets"));
    PresetLibrary library(folder);
    const int builtIns = int(BuiltinPresets::all().size());
    if (!check(library.presets().size() == builtIns && !QFileInfo::exists(folder),
               "a new library lists IPR's presets and creates no folder")) return 1;
    const QVariantMap first = library.presets().first().toMap();
    if (!check(first.value(QStringLiteral("builtIn")).toBool() && first.value(QStringLiteral("readOnly")).toBool() &&
               !library.remove(first.value(QStringLiteral("id")).toString()).isEmpty() &&
               !library.rename(first.value(QStringLiteral("id")).toString(), QStringLiteral("X"), {}).isEmpty(),
               "IPR's presets are read-only")) return 1;

    int changes = 0;
    QObject::connect(&library, &PresetLibrary::changed, [&changes] { ++changes; });
    QString error;
    const Preset::Document night = Preset::capture(editedPhoto(), {Group::Light}, QStringLiteral("Nuit/ville?"), {});
    const QString id = library.add(night, &error);
    if (!check(!id.isEmpty() && error.isEmpty() && changes == 1 &&
               QFileInfo::exists(QDir(folder).filePath(QStringLiteral("Nuit_ville_.iprpreset"))),
               "a preset of the user's becomes a file, named safely")) return 1;
    const std::optional<Preset::Document> stored = library.preset(id);
    if (!check(stored && stored->category == QStringLiteral("Mes préréglages") && stored->settings == night.settings,
               "a preset without category goes to the user's default one")) return 1;
    if (!check(library.add(night, &error).isEmpty() && !error.isEmpty(),
               "the same name in the same category is refused")) return 1;
    if (!check(library.add(Preset::capture(editedPhoto(), {}, QStringLiteral("Vide"), {}), &error).isEmpty() &&
               !error.isEmpty(), "a preset without any group is refused")) return 1;
    if (!check(library.categories().endsWith(QStringLiteral("Mes préréglages")),
               "the user's categories follow IPR's")) return 1;

    // Renamed, moved to another category, taken again from another photo.
    if (!check(library.rename(id, QStringLiteral("Nuit"), QStringLiteral("Concerts")).isEmpty() &&
               library.preset(id)->name == QStringLiteral("Nuit") && library.preset(id)->category == QStringLiteral("Concerts"),
               "a preset of the user's is renamed and moved")) return 1;
    Settings other;
    other.contrast = -60;
    if (!check(library.replaceSettings(id, Preset::capture(other, {Group::Light}, {}, {})).isEmpty() &&
               library.preset(id)->settings.value(QStringLiteral("contrast")).toInteger() == -60 &&
               library.preset(id)->name == QStringLiteral("Nuit"),
               "its settings are taken again, its name kept")) return 1;

    // Exported, then imported beside itself; a damaged or foreign file refused.
    const QString exported = QDir(directory.path()).filePath(QStringLiteral("partage"));
    if (!check(library.exportFile(id, QUrl::fromLocalFile(exported)).isEmpty() &&
               QFileInfo::exists(exported + QStringLiteral(".iprpreset")),
               "an export without suffix takes IPR's")) return 1;
    const QVariantMap imported = library.importFile(QUrl::fromLocalFile(exported + QStringLiteral(".iprpreset")));
    const QString copyId = imported.value(QStringLiteral("id")).toString();
    if (!check(!copyId.isEmpty() && library.preset(copyId)->name == QStringLiteral("Nuit (2)"),
               "a preset imported twice is kept beside the first")) return 1;
    const QString broken = QDir(directory.path()).filePath(QStringLiteral("abime.iprpreset"));
    const QString foreign = QDir(directory.path()).filePath(QStringLiteral("lightroom.xmp"));
    if (!check(writeBytes(broken, "abc") && writeBytes(foreign, "<x:xmpmeta/>") &&
               !library.importFile(QUrl::fromLocalFile(broken)).value(QStringLiteral("error")).toString().isEmpty() &&
               !library.importFile(QUrl::fromLocalFile(foreign)).value(QStringLiteral("error")).toString().isEmpty() &&
               !library.exportFile(id, QUrl::fromLocalFile(foreign)).isEmpty(),
               "a damaged file and a format IPR does not know are refused")) return 1;

    // A damaged file in the folder is left out of the list, not removed; another library reads the same.
    if (!check(writeBytes(QDir(folder).filePath(QStringLiteral("abime.iprpreset")), "abc"), "damaged file written")) return 1;
    PresetLibrary again(folder);
    if (!check(again.presets().size() == builtIns + 2 &&
               QFileInfo::exists(QDir(folder).filePath(QStringLiteral("abime.iprpreset"))),
               "the folder is read again, a damaged preset left out and kept")) return 1;
    // A preset written by a newer IPR is listed read-only.
    QCborMap newer = QCborValue::fromCbor(Preset::encode(night)).taggedValue().toMap();
    newer.insert(QStringLiteral("iprPreset"), QCborMap{{QStringLiteral("format"), 7}});
    newer.insert(QStringLiteral("name"), QStringLiteral("Futur"));
    if (!check(writeBytes(QDir(folder).filePath(QStringLiteral("futur.iprpreset")), QCborValue(newer).toCbor()), "newer written"))
        return 1;
    again.reload();
    if (!check(!again.rename(QStringLiteral("futur.iprpreset"), QStringLiteral("Autre"), {}).isEmpty() &&
               again.preset(QStringLiteral("futur.iprpreset")).has_value(),
               "a preset of a newer IPR is applied but never rewritten")) return 1;
    if (!check(again.remove(id).isEmpty() && !again.preset(id) && !QFileInfo::exists(QDir(folder).filePath(id)) &&
               !again.remove(id).isEmpty(), "a preset of the user's is removed once")) return 1;
    return 0;
}

int batchTests()
{
    QTemporaryDir directory;
    const QString first = writeImage(directory.path(), QStringLiteral("a.png"));
    const QString second = writeImage(directory.path(), QStringLiteral("b.png"));
    Sidecar::Document saved;
    saved.settings.temperature = 4800;
    saved.settings.geometry.rotation = 5.0f;
    saved.settings.saturation = 30;
    if (!check(!first.isEmpty() && !second.isEmpty() && Sidecar::write(first, saved), "batch photos ready")) return 1;
    const Preset::Document bw = Preset::capture(editedPhoto(), {Group::BlackAndWhite, Group::Effects},
                                                QStringLiteral("N&B"), {});
    const ExportService::BatchResult result = ExportService::applyPresetToFiles({first, second}, bw, {});
    const std::optional<Sidecar::Document> a = Sidecar::read(first);
    const std::optional<Sidecar::Document> b = Sidecar::read(second);
    if (!check(result.written == 2 && result.failed.isEmpty() && a && b &&
               a->settings.grayscale && a->settings.clarity == 35 && a->settings.saturation == 30 &&
               a->settings.temperature == 4800 && std::abs(a->settings.geometry.rotation - 5.0f) < 1e-6f &&
               a->history.size() == 2 && b->settings.grayscale,
               "a preset reaches each file's recipe as one more step, the rest kept")) return 1;
    const ExportService::BatchResult again = ExportService::applyPresetToFiles({first}, bw, {});
    if (!check(again.written == 1 && Sidecar::read(first)->history.size() == 2,
               "applying it again records nothing")) return 1;
    return 0;
}

int editorTests()
{
    QTemporaryDir directory;
    const QString photo = writeImage(directory.path(), QStringLiteral("photo.png"));
    const QString other = writeImage(directory.path(), QStringLiteral("other.png"));
    PresetLibrary library(QDir(directory.path()).filePath(QStringLiteral("presets")));
    ImageProvider provider;
    ImageEditor editor(&provider, nullptr, nullptr, controlledMemory);
    if (!check(editor.createPreset(QStringLiteral("X"), {}, {QStringLiteral("light")}).size() > 0,
               "without a library, no preset is created")) return 1;
    editor.setPresetLibrary(&library);
    if (!check(!editor.createPreset(QStringLiteral("X"), {}, {QStringLiteral("light")}).isEmpty(),
               "without a photo, no preset is created")) return 1;
    editor.loadImage(QUrl::fromLocalFile(photo));
    if (!check(waitFor([&] { return editor.hasImage() && !editor.busy(); }), "photo opened")) return 1;

    editor.setAdjustment(QStringLiteral("contrast"), 45);
    editor.setAdjustment(QStringLiteral("clarity"), 25);
    const QString refused = editor.createPreset(QStringLiteral("Punch"), QStringLiteral("Tests"),
                                                {QStringLiteral("light"), QStringLiteral("hologram")});
    if (!refused.isEmpty()) std::cerr << refused.toStdString() << '\n';
    if (!check(refused.isEmpty(), "a preset is created from the open photo")) return 1;
    const QString id = library.presets().last().toMap().value(QStringLiteral("id")).toString();
    const std::optional<Preset::Document> created = library.preset(id);
    if (!check(created && created->groups == std::vector<Group>({Group::Light}) &&
               created->settings.value(QStringLiteral("contrast")).toInteger() == 45,
               "it keeps the groups chosen, unknown keys ignored")) return 1;

    // Applied to the open photo: one step, undone at once.
    editor.setAdjustment(QStringLiteral("contrast"), -10);
    const int steps = int(editor.historySteps().size());
    editor.applyPreset(id);
    if (!check(editor.adjustmentValue(QStringLiteral("contrast")) == 45 &&
               editor.adjustmentValue(QStringLiteral("clarity")) == 25 &&
               int(editor.historySteps().size()) == steps + 1,
               "a preset reaches the open photo as one step of its history")) return 1;
    editor.undo();
    if (!check(editor.adjustmentValue(QStringLiteral("contrast")) == -10, "and is undone at once")) return 1;

    // Updated from the photo, then applied to another file and the open photo together.
    if (!check(editor.updatePreset(id).isEmpty() &&
               library.preset(id)->settings.value(QStringLiteral("contrast")).toInteger() == -10,
               "a preset is taken again from the open photo")) return 1;
    editor.applyPreset(QStringLiteral("builtin/bw-neutral"), {QUrl::fromLocalFile(photo).toString(), other});
    if (!check(waitFor([&] { return !editor.batchApplying(); }) && editor.adjustmentValue(QStringLiteral("grayscale")) > 0 &&
               Sidecar::read(other) && Sidecar::read(other)->settings.grayscale &&
               editor.statusMessage().contains(QStringLiteral("Noir et blanc neutre")),
               "a preset reaches the open photo and another file")) return 1;
    editor.applyPreset(QStringLiteral("builtin/none"));
    if (!check(editor.statusMessage().contains(QStringLiteral("n’existe plus")), "an unknown preset is said")) return 1;
    return 0;
}

} // namespace

int main(int argc, char **argv)
{
    QGuiApplication app(argc, argv);
    if (const int failed = coreTests()) return failed;
    if (const int failed = libraryTests()) return failed;
    if (const int failed = batchTests()) return failed;
    if (const int failed = editorTests()) return failed;
    std::cout << "presets: ok\n";
    return 0;
}
