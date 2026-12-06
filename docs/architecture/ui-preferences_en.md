<!-- translation-source: docs/architecture/ui-preferences.md; sha256: e24ab9b7c9921756206478e28f7db727573bc47b94ceddf00e77d75e5b8296ba -->
*[Français](ui-preferences.md) | [English](ui-preferences_en.md)*

# Global UI Preferences

Implementation in `src/app/UiPreferences.{h,cpp}`, `Main.qml`, `Setting.qml`, and `SettingsSection.qml`. Current schema **3**, checked against `v0.9.186-beta`.

## Two Distinct Persistences

The **`ipr-ui.ini`** file belongs to the application user: it preserves the UI presentation, independent of the opened photo. Sidecars **`.ipr`** remain responsible for photographic development, curves, and per-image annotations. An open section or selected HSL band is not a photographic setting and does not trigger a render.

INI is chosen for its readability, named groups, and Qt integration. JSON would be relevant for nested structures or complex lists; an SQLite database would suit a future catalog, not this UI state. The choice is recorded in [ADR-0004](../decisions/ADR-0004-preferences-ihm-ini.md).

## Location and Usage

If `config/ipr-ui.ini` exists next to the executable, the application uses
that file. Portable mode requires a writable folder. Otherwise, Qt uses
`QStandardPaths::AppConfigLocation` with `IPR` as both the organization
and application name. IPR creates the file at first launch if it can write
to the directory. [QStandardPaths documentation](https://doc.qt.io/qt-6/qstandardpaths.html)

The versioned template [config/ipr-ui.ini](../../config/ipr-ui.ini) is embedded in CMake resources (`:/config/ipr-ui.ini`). It provides values for missing keys; it does not replace already recorded choices. Modifying this template requires recompilation. To customize an existing installation:

1. Locate the file for your installation as described above, then close IPR.
2. Make a backup copy of the user file.
3. Edit the values in a UTF-8 editor. Preserve the schema version and key names.
4. Restart IPR. Values are read at startup; there is no monitoring of external modifications during execution.

To return to initial values, with the application closed, rename the user file to backup, then restart IPR. No photographic sidecar is affected. The user file may be reordered/rewritten by QSettings: the versioned template constitutes the commented reference.

## Schema 3 Contract

| Group | Keys and Values | Current Effect |
| --- | --- | --- |
| `meta` | `schemaVersion=3` | Contract version, read-only through the QML API. |
| `window` | `normalWidth=1440`, `normalHeight=900`, `normalX=0`, `normalY=0`, `positionSaved=false`, `state=normal` | Normal window size/position; normal, maximized, or full-screen state. |
| `theme` | `background`, `panel`, `canvas`, `text`, `secondaryText` | Opaque colors `#RRGGBB`: background, surfaces, preview, and main control texts. |
| `layout` | `settingsWidth=320`, `imageInfoWidth=250`, `filmstripHeight=120`, `imageInfoFontSize=12` | Panel dimensions and info text size in Qt logical units. |
| `layout` | `showImageInfo`, `showHistogram`, `showFilmstrip` | Visibility, also modifiable in View. |
| `layout` | `showHelpTips=true`, `showGettingStarted=true` | Help tips after 2 seconds and the guide on the first photo. Closing the guide stops it from appearing automatically. Reopen it from Help → Getting Started. |
| `sections` | `rawDevelopment`, `light`, `curves`, `color`, `mixer`, `grading`, `effects`, `denoise`, `sharpening`, `optics`, `export` | Eleven independent groups. Only Light is expanded by default. Saved section states are preserved. |
| `selection` | `toneCurveChannel=0`, `mixerBand=0`, `gradingZone=0` | Last curve channel, mixer band, and grading zone accessed. |
| `interface` | `language=system`, `fr` or `en` | System language by default, with a choice of French or English. |
| `shortcuts` | One key combination per command ID | Editable in Shortcuts. Defaults are listed in the INI template. |
| `neural`, `segmentation` | `enabled=false`, `modelPath` or `modelDir` | Permissions and paths for local denoise and object detection models. |
| `profiles` | `hidden=` | Camera profiles taken off the list, by name, separated by `\|`, for every camera. |
| `lens` | `source=auto`, `adobe` or `lensfun` | Source of the lens profiles for photos opened for the first time. |
| `export` | `format=JPEG`, `quality=92` | Last chosen format and JPEG quality; not the destination directory. |

Resize the panels with their mouse and keyboard handles or in Preferences.
The dialog has Interface, Appearance, Shortcuts, Lenses and Advanced RAW tabs.
Five palettes (Burgundy, Off-white, Matte Black, Navy Blue, Current Gray) apply
to the panels and preferences dialog. The photo background has its own setting
and blue and burgundy choices use a gradient. Graphs retain their semantic
colors. Native open and save dialogs use system colors.
See the [user guide](../user/README_en.md) for gestures and shortcuts.

### Bounds and Error Handling

- Normal size: width 1000-8192, height 650-8192; coordinates ±200000.
- Settings width: 260-360; info: 210-300; ribbon: 100-260.
- Info text size from 10 to 20, default 12.
- Curve channel from 0 to 3, HSL band from 0 to 7 (violet 6, magenta 7), grading zone from 0 to 3.
- JPEG quality: 1-100; format: JPEG, PNG, TIFF, or DNG.
- Booleans: `true`, `false`, `1`, or `0`; valid and opaque theme colors.

On loading, a known invalid value reverts to template value and is repaired if the file is writable. The API rejects new invalid values and unknown keys. External keys already present are preserved in INI but are not exposed as application features.

A schema higher than 3 is opened read-only. Parsing or writing errors are
reported in the console and preferences dialog. The interface remains usable
for that session, with limited persistence.

In schema 1 and files without a version, the old magenta
`selection/mixerBand=6` becomes 7. In schema 2, the choice of 6 still means
violet. Migration from schema 1 or 2 to schema 3 fills empty panel shortcuts
(F6, F7, F8) if the keys are available. Photo adjustments are preserved.
See [ADR-0005](../decisions/ADR-0005-melangeur-huit-bandes-luminance-bornee.md).

### Reserved Parameters, No Current Effect

The `[future]` group contains:

```ini
cropGrid=thirds
maskOverlayColor=#80e55353
maskOverlayOpacity=0.45
aiEnabled=false
gpuBackend=auto
catalogEnabled=false
exportQueueConcurrency=1
```

These values are opaque strings preserved, **not active options**. They do not enable cropping, masks, AI, GPU, catalog, or export queue. Their support will require a specification, type validation, and if their contract changes, a schema migration. They are never executed or used as library names to load.

## Lifecycle and Reliability

`main.cpp` creates `UiPreferences` before the QML engine and exposes it as `uiPreferences`. Reference values are read from the resource, then overridden by the user file. QML initialization guards prevent component default values from overwriting restored state.

Each accepted change immediately updates memory and arms a **400 ms** timeout. Close events are grouped; only known modified keys are written. `sync()` is also called at window closure, `aboutToQuit`, and service destruction. Writing uses `QSettings::IniFormat` and preserves Qt's atomic synchronization requirement. This avoids direct unprotected rewriting; however, a forced closure before timeout ends may lose the latest modifications. [QSettings Documentation](https://doc.qt.io/qt-6/qsettings.html).

The application never restores a minimized state. Maximizing or going full-screen does not overwrite normal dimensions. At restart, the service chooses the screen with the largest overlap with the memorized geometry, or the main screen if the old screen has disappeared. Geometry is repositioned within the available area respecting the application's minimum dimensions. A screen with logical space less than 1000×650 may still require UI adaptation; this limitation is not resolved by persistence. The window manager remains sovereign, particularly for positioning under Wayland. Simultaneous multi-instance usage is not a validated contract: do not edit the file while an instance is running.

## Checks

`uiPreferencesTests` covers initial values, bounds, colors, INI roundtrip, unknown keys, unchanged future version file, off-screen geometry, and preservation of normal dimensions. `uiPreferencesQmlTests` verifies sections, selections, format/quality, absence of photo settings modification, and connection of the main window to a temporary INI.

The [matrix](../validation/matrice-validation.md) distinguishes these automated tests from actual Windows/DPI/multi-screen recipe. Tests never read or write user personal preferences.

## Sources

- Qt: [QSettings](https://doc.qt.io/qt-6/qsettings.html), INI and synchronization.
- Qt: [QStandardPaths](https://doc.qt.io/qt-6/qstandardpaths.html), multiplatform user location.
- Repository sources: [UiPreferences.cpp](../../src/app/UiPreferences.cpp), [Main.qml](../../src/qml/Main.qml), [Setting.qml](../../src/qml/Setting.qml), [INI template](../../config/ipr-ui.ini).
