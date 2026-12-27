<!-- translation-source: docs/release/validation-summary.md; sha256: c286bd1dee96c99fa6bef1fd18c689f7fb15d3b4606e8fc8bb23dffb830df4bf -->
*[Français](validation-summary.md) | [English](validation-summary_en.md)*

# Release validation summary

State on 20 December 2026 (latest tag: `v0.9.211-beta`), prepared for the
promotion of v1 to `main`; the last published release is `v0.9.154-beta`. This summary
follows the [validation matrix](https://github.com/KimntexX/IPR/blob/a81603c884d90e019b009aaf07005818489122f6/docs/validation/matrice-validation.md); full
measurements, analyses and evidence stay on `dev`, at the source commit of
this version (see `release-manifest.json` at the root); the links below lead
there.

## Checks and distributions for this release

- Source: the `dev` commit recorded in `release-manifest.json`, with its full
  CI green. Each validated version is also tagged on `dev`
  ([v0.9.211-beta](https://github.com/KimntexX/IPR/releases/tag/v0.9.211-beta)).
- Filtered promotion: manifest and checksums verified; tests, analysers and
  measurements stay on `dev`.
- Authorised distributions: Windows x64 standalone (ZIP and installer), with
  ONNX Runtime 1.23.0 (DirectML) and the denoising and detection models;
  Windows x64 system, Linux as a Flatpak (KDE runtime from Flathub), an
  AppImage (glibc 2.39 or later) and an Ubuntu standalone archive, **without
  the AI features**; their start is checked in CI, not yet on a real desktop
  ([#88](https://github.com/KimntexX/IPR/issues/88)). The standalone macOS arm64
  archive (Apple Silicon) has been built and started in CI since 10 December
  2026, but **neither tried on a Mac nor signed by Apple**: it is offered as
  experimental, without the AI features
  ([#20](https://github.com/KimntexX/IPR/issues/20)). macOS Intel has not been
  built since 14 December 2026.
- The models are fetched at packaging time from the pre-release, and their
  SHA-256 checksums are checked against `packaging/neural-model.json` and
  `packaging/segmentation-model.json`.
- Licences: each package carries the notices of what it ships, including
  Qt's, taken from its SPDX documents; inventory audited on 7 December 2026
  in [licenses/README.md](../../licenses/README.md).

These checks are neither a qualification of every Linux distribution nor a
complete manual test on user machines without development tools.

## How IPR is validated

- **Parity with Lightroom**: for each adjustment, IPR and Lightroom render the
  same reference photos at the same values; the difference is measured, then
  the user compares visually. Lightroom is a reference point, not a target:
  some differences are deliberate technical choices.
- **Visual validation by the user** for each adjustment and each panel,
  before it is delivered.
- **Automatic tests** on Windows, Ubuntu and macOS arm64 at each
  integration; the AI features are also checked against PyTorch on reference
  cases.
- A feature validated only in part has an issue that says what remains.

## Covered cameras

Canon EOS R6 Mark III (CR3) and Canon EOS 60D (CR2), developed by IPR
itself (LibRaw remains as a fallback). The EOS R7 is also developed by IPR,
but is no longer followed: its corpus is frozen at high sensitivities and it
leaves the scope of the stable release. Other cameras open through LibRaw,
without dedicated validation. The noise law of the AI denoising is measured
for the R6 Mark III; for other cameras it is estimated on the photo.

## Validated adjustments

| Group | Adjustments | Reservations |
|---|---|---|
| Light | Exposure, contrast, shadows, highlights, blacks, whites | Exposure not measured beyond ±2 EV ([#11](https://github.com/KimntexX/IPR/issues/11)); Lightroom adapts the contrast pivot to each image ([#12](https://github.com/KimntexX/IPR/issues/12)) |
| White balance | Temperature, tint | Extreme blues around 2000 K ([#10](https://github.com/KimntexX/IPR/issues/10)) |
| Colour | Vibrance, saturation, HSL mixer, colour grading, point colour, curves | Large saturated blue skies at +100 (vibrance) |
| Effects | Texture, clarity, dehaze, grain, blur | Clarity halos against the light; dehaze on night scenes |
| Detail | Noise reduction, sharpening calibrated on Lightroom | IPR removes less luminance noise than Lightroom and keeps more detail (technical choice); very noisy images to improve ([#14](https://github.com/KimntexX/IPR/issues/14)); sharpening Detail control ([#13](https://github.com/KimntexX/IPR/issues/13)) |
| Optics | Lens correction, lateral chromatic aberration; Adobe lens profiles when installed, Lensfun otherwise | Strength not adjustable; lens profiles to validate more widely ([#26](https://github.com/KimntexX/IPR/issues/26)); profile the camera records in the CR3 ([#45](https://github.com/KimntexX/IPR/issues/45)) |
| Base | IPR's Neutral, Standard and Vivid styles for the 60D and R6 Mark III; Adobe's Camera Neutral on opening when installed; automatic black of DCP profiles | Fidelity to Lightroom not measured; night blacks ([#38](https://github.com/KimntexX/IPR/issues/38)); profiles measured on a chart after the v1 ([#39](https://github.com/KimntexX/IPR/issues/39)) |

## Beta panels

Each panel is delivered and validated by the user in use; its validation
remains partial, tracked by its issue.

| Panel | What is validated | Tracking |
|---|---|---|
| Geometry | Rotation, perspective, crop, straightening from lines | [#22](https://github.com/KimntexX/IPR/issues/22), [#30](https://github.com/KimntexX/IPR/issues/30) |
| Masks | Gradients, brush, range, contours, guided cutout "Refine", object by clicks; click corrections in "Refine" checked by the tests, not yet by the user | [#24](https://github.com/KimntexX/IPR/issues/24), [#41](https://github.com/KimntexX/IPR/issues/41), [#43](https://github.com/KimntexX/IPR/issues/43) |
| Retouch | Remove, heal, clone, by brush or from an object; follows the geometry | [#28](https://github.com/KimntexX/IPR/issues/28), [#43](https://github.com/KimntexX/IPR/issues/43) |
| AI denoising | Network on the RAW mosaic, optional, off by default | [#32](https://github.com/KimntexX/IPR/issues/32) |
| Assemble | Noise-reduction stacking, horizontal or vertical panorama, HDR merge | [#23](https://github.com/KimntexX/IPR/issues/23), [#25](https://github.com/KimntexX/IPR/issues/25), [#27](https://github.com/KimntexX/IPR/issues/27), [#42](https://github.com/KimntexX/IPR/issues/42) |

A camera's noise is qualified in the application (Preferences menu): it
measures the noise law on a series of shots and saves it as a local
profile ([#34](https://github.com/KimntexX/IPR/issues/34)).

The AI features (denoising and object detection) are enabled in the
preferences and run on the machine: no photo is sent anywhere.

## Validated workflows

Batch application and export, selection in the right-click menu, refresh of
the open folder, filmstrip filter by stars, colour labels and flag,
adjustments saved in `.ipr` files at format 17 (older
versions are still read), objects of masks and retouches stored in the
photo's `.ipr-data` folder, editing history, full-resolution zoom and
before/after comparison, JPEG, PNG, TIFF and DNG export. The DNG (floating
point included) is read by Lightroom; Photoshop and DxO are not checked
([#9](https://github.com/KimntexX/IPR/issues/9)).
Holding the click on an adjustment's name shows the photo without it. A text
or image signature can be added to a photo, a selection or every export. The
**Edit → Drives** menu sends the photo or the selection as JPEG to a
drive-photo server ([#81](https://github.com/KimntexX/IPR/issues/81)).

## Known limits

- The interface is in French and English, following the system language or
  the choice in the preferences; the full check of the English remains to do
  ([#37](https://github.com/KimntexX/IPR/issues/37)).
- The Windows packages are not signed yet: Windows may warn on the first
  start ([#33](https://github.com/KimntexX/IPR/issues/33)).
- Object detection uses SAM 2.1. On 14 references, clicks in "Refine"
  correct 42% of the error left by the gesture, against 23% without clicks. On a
  wider set of 37 references, where many gestures are already close, the error
  grows by 6%. Check the proposal before applying it ([#41](https://github.com/KimntexX/IPR/issues/41)).
- The object choice works on a view of at most 2,048 pixels: check the mask
  at 100 % before validating a retouch.
- The first rendering of an HDR DNG can clip highlights: lower the exposure
  ([#40](https://github.com/KimntexX/IPR/issues/40)).
- drive-photo is the only supported drive, for sending only; **Open from a
  Drive…** is not available. A photo of a synced folder that is kept online
  shows a placeholder thumbnail; opening it downloads it
  ([#80](https://github.com/KimntexX/IPR/issues/80)).
- The validation covers the cameras above, not every camera on the market.
