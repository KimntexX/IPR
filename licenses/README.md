# Third-party licences

IPR's own code is licensed under the **GNU Affero General Public License,
version 3 or later** (AGPL-3.0-or-later), chosen by the copyright holder on
1 November 2026. The text is the top-level [`LICENSE`](../LICENSE), installed
as `IPR-AGPL-3.0.txt` beside these notices. Each dependency keeps its own
licence.

This folder holds the licence texts, and this inventory of what an IPR package
ships. The packages add the notices of the exact binaries they carry:
`vcpkg-<name>.txt` for the libraries built by vcpkg, `Qt/` for Qt, and
`onnxruntime/` and `directml/` for the AI runtime.

## What a package ships

Audited on 7 December 2026, against the Windows standalone package of
`v0.9.154-beta` and a package built from `dev`.

Until this audit the Windows packages also carried Qt PDF and Qt Quick 3D,
brought by plugins IPR never loads (`qpdf`, the QML debugger); the deployment
now leaves them out (`cmake/Deployment.cmake`).

| Component | IPR use | Licence | Notice in the package |
|---|---|---|---|
| Qt 6: Core, Gui, Network, Concurrent, Qml, Quick, Quick Controls, Quick Dialogs, Quick Effects, Quick Layouts, Quick Shapes, Svg, OpenGL, Labs Folder List Model, with their plugins | Application framework | LGPL-3.0 option of Qt, used as shared libraries the user can replace | `LGPL-3.0.txt`, `GPL-3.0.txt`; `Qt/THIRD-PARTY-NOTICES.txt` lists the components bundled in Qt (PCRE2, zlib, libpng, libjpeg, FreeType, HarfBuzz, Unicode data and others) with their licences and copyrights; the SPDX documents (`Qt/*.spdx.json`) come from the Qt build |
| `opengl32sw.dll` (Windows) | Software OpenGL when no graphics driver works, deployed by Qt | Mesa llvmpipe, MIT, built and distributed by The Qt Company | — (not in Qt's SBOM: see below) |
| `D3Dcompiler_47.dll` (Windows) | Shader compiler for Qt's Direct3D renderer, deployed by Qt | Microsoft redistributable of the Windows SDK | — |
| Visual C++ runtime 14.4x (Windows): `msvcp140*.dll`, `vcruntime140*.dll`, `concrt140.dll`, `vccorlib140.dll` | C and C++ runtime that IPR, Qt and ONNX Runtime import; Windows does not ship it, so the DLLs sit beside `appIPR.exe` | Microsoft "Distributable Code" of Visual Studio, copied from the compiler's redistributable folder (app-local deployment) | — |
| LibRaw | RAW decoding as a fallback, beside IPR's own decoders | LGPL-2.1 option of LibRaw (its CDDL-1.0 option is not compatible with the AGPL and is not used) | `LibRaw-LGPL-2.1.txt`, `vcpkg-libraw.txt` |
| LibTIFF, libjpeg-turbo, zlib, XZ Utils (liblzma), Little CMS, JasPer, libspng | TIFF export and the libraries LibRaw and LibTIFF load | LibTIFF licence (BSD-like); IJG, BSD-3-Clause and zlib; zlib; 0BSD; MIT; JasPer licence 2.0; BSD-2-Clause | `vcpkg-<name>.txt` on Windows; the Debian `copyright` files on Linux |
| ONNX Runtime 1.23.0 (Windows) | Neural denoising and click selection | MIT, with its third-party notices | `onnxruntime/LICENSE`, `onnxruntime/ThirdPartyNotices.txt` |
| DirectML 1.15.4 (Windows) | GPU for the neural models | Microsoft DirectML licence, redistributable with an application | `directml/LICENSE.txt`, `directml/LICENSE-CODE.txt` |
| Model `ipr-neural-denoise-final-beta1-step150000` | Neural denoising | IPR's own model, trained on Canon RAW photographs of the project's author; distributed under IPR's licence | `IPR-AGPL-3.0.txt` |
| Model `sam21-tiny-ipr-2718-step8192` | Click selection (B6) | SAM 2.1 tiny weights by Meta under Apache-2.0, fine-tuned by IPR on the author's photographs | `Apache-2.0.txt` |
| IPR camera styles (`profiles/dcp/* IPR *.dcp`: Neutral, Standard, Vivid of the EOS 60D and R6 Mark III) | Camera rendering without third-party profiles | IPR's own data, built by `scripts/build_ipr_profiles.py` without Adobe data; IPR's licence | `IPR-AGPL-3.0.txt` |
| Lensfun lens database, pinned in `config/lensfun-database.json` (Windows installer, the brands the user chooses) | Lens corrections | CC BY-SA 3.0 | shown on the installer's licence page; credited in the preferences |
| Qt Installer Framework 4.7 (Windows installer only): `maintenancetool.exe` | Adds, removes and updates the components (#89) | GPL-3.0 with The Qt Company GPL Exception 1.0 | `Qt-Installer-Framework.txt` with `GPL-3.0.txt` |

Not shipped, and so without a notice in the package:

- **System credential stores** for export destination tokens: Windows Credential
  Manager and macOS Keychain are provided by the operating system. On Linux,
  IPR can use the optional system-provided `secret-tool` command for Secret Service.

- **Adobe profiles** (DCP, LCP): read where Adobe software installed them on
  the user's machine, never copied into a package (`assert_public` in
  `scripts/ci.py` refuses them). The Windows installer's "Adobe" choice only
  makes IPR offer Adobe DNG Converter, installed by Adobe's own installer.
- **Lensfun lens database** in the ZIP and the Linux packages: downloaded at the
  user's request, CC BY-SA 3.0, credited in the preferences.
- **OpenCV**: an engine dependency until `v0.7.122-beta`; only some separate
  Python research tools still use it.
- **Adobe DNG SDK**: never integrated. Its agreement is kept here
  (`ADOBE-DNG-SDK.txt`) for the record of that study; it is a custom licence,
  not an open-source one, and would need its own review before any integration.
  The packages leave it out, as they leave out `CDDL-1.0.txt`.

## Remaining points

- The packages are not signed yet (Authenticode, issue #33).
- `opengl32sw.dll`, `D3Dcompiler_47.dll` and the Visual C++ runtime have no notice
  in the package yet: add Mesa's MIT notice and Microsoft's redistribution terms,
  or stop deploying them. App-local runtime DLLs are not updated by Windows Update:
  a new IPR package brings the newer runtime.
- The macOS packages (issue #20) take their Qt from Homebrew and do not copy
  its notices yet.
- These notes are technical project guidance, not legal advice.

## Primary sources

- Qt licensing: <https://doc.qt.io/qt-6/licensing.html>
- Qt LGPL obligations: <https://www.qt.io/licensing/open-source-lgpl-obligations>
- LibRaw licence choices: <https://github.com/LibRaw/LibRaw/blob/master/COPYRIGHT>
- ONNX Runtime licence: <https://github.com/microsoft/onnxruntime/blob/main/LICENSE>
- DirectML licence: <https://www.nuget.org/packages/Microsoft.AI.DirectML/>
- Visual C++ redistribution: <https://learn.microsoft.com/cpp/windows/redistributing-visual-cpp-files>
- SAM 2 licence: <https://github.com/facebookresearch/sam2#license>
- Adobe DNG SDK: <https://www.adobe.com/go/dng_sdk>
- GNU licences: <https://www.gnu.org/licenses/>
- SPDX licence list: <https://spdx.org/licenses/>
