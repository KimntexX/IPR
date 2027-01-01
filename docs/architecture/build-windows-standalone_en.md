<!-- translation-source: docs/architecture/build-windows-standalone.md; sha256: 66f96ed91721537508b83f41b798436079e16b4b3facb2e0c930f2f48e90007d -->
*[Français](build-windows-standalone.md) | [English](build-windows-standalone_en.md)*

# IPR — Windows x64 distributions

Reference reviewed on 1 November 2026: `dev` `2facc24`, release
`v0.1.92-alpha`. Building, startup and the Windows installation cycle are
verified by the [production CI](https://github.com/KimntexX/IPR/actions/runs/41347235082).
This does not replace manual testing on a user's machine without an SDK.

## Portable ZIP and installer

Both distributions use the same verified standalone payload:

- ZIP: extract the whole archive and run `bin/appIPR.exe`. Preferences remain
  in `bin/config/ipr-ui.ini`; the folder must be writable.
- Qt Installer Framework (IFW, December 31, 2026, [#89](https://github.com/KimntexX/IPR/issues/89)):
  `IPR-<version>-windows-x64-setup.exe`, a per-user offline installer under
  `%LOCALAPPDATA%/Programs/IPR`, without elevation. Start menu shortcuts (IPR and
  "IPR components and updates"), optional desktop shortcut, Windows
  uninstallation. The maintenance tool `maintenancetool.exe`, installed with
  IPR, adds or removes components and applies updates from the component
  repository.

Components form a tree; ticking a group ticks all its items:

| Group | Items | Default |
| --- | --- | --- |
| IPR | program, notices (required) | yes |
| Desktop shortcut | — | no |
| AI features | denoising, object detection | yes |
| Profiles and corrections | per brand: IPR camera profiles (DCP), Lensfun lens corrections per family (compact, mirrorless, SLR, rangefinder); "Other" for Lensfun files without a brand; "Adobe profiles" | IPR profiles yes, Lensfun and Adobe no |

The Lensfun files installed are those of the pinned database
(`config/lensfun-database.json`), downloaded and checked (size and SHA-256)
at build time; a different file is refused. They go to `bin/lensfun/<commit>/`,
with the CC BY-SA 3.0 notice. Adobe profiles cannot be redistributed: the
component holds no file and asks IPR to offer, on first launch, to install
Adobe DNG Converter.

A versioned component (AI model, IPR profile) has its own version in
`packaging/windows/components.json`, with the digest of its content. If the
content changes without a new version, the build fails: otherwise the
maintenance tool would not offer the update.

An earlier Inno Setup installation (up to 1.4.x) must be uninstalled first: the
installer detects it and stops. Preferences, personal profiles and photos are
not touched by that uninstallation.

Target: Windows 10/11 x64. Windows ARM and 32-bit Windows are not certified.
Qt/QML and third-party DLLs come from the existing packaging process.
The `system` mode is separate and is not wrapped in this installer.

## Update check

IPR reads `https://ipr.drive-photo.fr/updates/latest.json` (stable channel) at
most once every 24 hours, and only if the user agreed: the question is asked once
on first launch, then the checkbox is in Preferences > Interface
([#36](https://github.com/KimntexX/IPR/issues/36)). The request sends no
identifier or cookie, only the "IPR" agent. Help > Check for updates runs the
check on demand. If a newer version exists, IPR offers the maintenance tool when
IFW installed it, otherwise the download page.

## Preferences and profiles

The installer omits `bin/config/ipr-ui.ini`. Existing `UiPreferences`
behaviour then uses `QStandardPaths::AppConfigLocation/ipr-ui.ini`,
initialised with embedded defaults. The installed manifest has its own
inventory and the fingerprint of its source portable manifest.

Public calibration stays in `bin/config/raw-normalization.json`: a
distributed resource, separate from user preferences.
Personal profiles are discovered in `QStandardPaths::AppDataLocation/profiles`:
`index.json`, `dcp/`, `lcp/`. The uninstaller does not manage them.
Installed components are read from `components.xml`, written by IFW at the root
of the installation: a missing AI model or lens correction points to Help >
Components and updates.
Restart after adding profiles. Bundled profiles are under `bin/profiles/`,
with an empty public index.

Calibration is requested by default on first opening; choices saved in the
`.ipr` are restored afterwards. Actual application depends on the characterised
camera, profile and sensor mode: a checked box does not prove calibration of
an unknown camera. The current written format is 9; versions 1 through 9
remain readable and are converted, following the user's decision of
1 November 2026.

DCP/LCP loading is cross-platform: portable root, macOS bundle resources and
`share/IPR/profiles/` on Unix. Adobe discovery is not fully uniform:
automatic on Windows, a WSL case on Linux, no implicit Adobe root on macOS.
`IPR_ADOBE_CAMERARAW_DIR` works on all three operating systems.

No private DCP/LCP is included. The SHA-256 inventory is checked before
compilation; modified or extra files are refused. This does not replace a
legal audit. There is no current private Adobe-profile packaging option.

## Local build

Prepare a Release standalone build with the same version label as the package.
From the repository root, adapt the paths and version in this example:

```powershell
$env:IPR_IFW = 'C:/Qt/Tools/QtInstallerFramework/4.7/bin'
./scripts/package-windows.ps1 -BuildDirectory build-ci -OutputDirectory dist `
  -Mode standalone -Version 0.1.20-alpha -QtRoot 'C:/Qt/6.8.3/msvc2022_64' `
  -RuntimeDirectory 'build-ci/vcpkg_installed/x64-windows/bin' -Installer
```

The version is illustrative, not a delivered milestone. Qt Installer Framework
4.7 provides `binarycreator` and `repogen`; CI installs it with the Qt tools.
Qt's `lrelease` compiles the wizard's French translation. Without `-Installer`,
only the ZIP is requested. The pinned Lensfun database is downloaded on each
build.
The script does not rebuild C++, refuses existing outputs and does not install
IPR on the developer's computer. Outputs remain under `dist/`, outside Git.

To compile only the setup from an already measured staging folder:

```powershell
python scripts/windows_installer.py --stage 'dist/.staging/IPR-<label>-windows-x64-standalone' `
  --version '<label>' --output-dir dist --qt-root 'C:/Qt/6.8.3/msvc2022_64' `
  --lensfun 'LENSFUN_FOLDER' --repository 'REPOSITORY_FOLDER'
```

The label must match the manifest. This script does not turn a build directory
or a system package into a standalone package. `--lensfun` reuses files already
downloaded (they are checked the same way); `--repository` also copies the
component repository (`repogen`) to a folder, and `--repository-url` makes a
trial installer read that repository instead of the one in `components.json`.

Every delivered build writes `IPR-<version>-windows-x64-repository.zip` beside
the setup, with its SHA-256; the release publishes it with the other packages.
The ipr.drive-photo.fr site downloads it when the stable version changes, checks
it against GitHub's digest and serves it under `/repository/windows-x64/`, the
address in `components.json` that the maintenance tool reads. A missed download
leaves the previous repository in service.

## CI and validation limits

Patch branches verify packages without publishing downloadable binaries.
On `dev`, the delivery workflow provides artifacts of the exact validated commit.
On `main`, production CI verifies staging and setup without publishing an
archive; the explicit release workflow builds from the tested `dev` SHA
referenced by the promotion, checks both CI gates and publishes only the
verified bytes after authorisation. The GitHub `release` environment must
be configured with the intended approval protections.

This release's policy permits Windows system/standalone and Ubuntu standalone.
No macOS package is published; both macOS system architectures remain compiled
in CI ([#20](https://github.com/KimntexX/IPR/issues/20)).

The disposable hosted Windows GitHub runner tests silent installation of the
default components (and the absence of the others), QML startup outside the
development environment, removing one component and adding another through the
maintenance tool from the repository produced, then full uninstallation. An
unowned file must survive. An existing IPR installation blocks this test; it is
never run on the developer's computer.

Manual checks still needed on a user machine without an SDK: standard account,
paths with spaces/accents, personal preferences/profiles, upgrades between
different versions and real RAW opening. Photos and sidecars must remain
unchanged. Distribution signing is not configured; a Windows warning may
remain, without justifying disabling security.

## References

- [Qt Installer Framework: manual](https://doc.qt.io/qtinstallerframework/).
- [Qt Installer Framework: command line](https://doc.qt.io/qtinstallerframework/ifw-cli.html).
- [Qt Installer Framework: licence](https://doc.qt.io/qtinstallerframework/ifw-license.html).
- [Qt: application locations](https://doc.qt.io/qt-6/qstandardpaths.html).
