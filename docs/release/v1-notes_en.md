*[Français](v1-notes.md) | [English](v1-notes_en.md)*

# IPR v1 — release notes

*Draft of 20 December 2026, to be reviewed before publication.*

The first stable version of IPR, the free raw developer and photo editor. Your
originals are never modified, and no photo is sent unless you ask for it.

**Validated cameras:** Canon EOS R6 Mark III (CR3) and Canon EOS 60D (CR2). Other
cameras open through LibRaw, without dedicated validation.

## New since beta v0.9.154

- **Interface in English and French**, following the computer's language or your
  choice.
- **Click-guided cutout.** Trace an area, choose **Refine**, then add a missed
  part with a click or remove an overflow with a right click. The clicks are
  numbered and listed in the panel, each one removable, as for **Objet (IA)**
  (AI object).
- **Pixel-precise brush**: its size is set in pixels of the photo, down to 1 px.
- **Mask menus in sequence** below the list, each foldable; a new mask folds the previous one.
- **Hold the middle button** to pan a magnified image, even while drawing a mask.
- **IPR colour styles** Neutral, Standard and Vivid for the 60D and the R6
  Mark III: no Adobe software needed for a good rendering.
- **Signatures** as text or an image, on a photo, a selection or every export.
- **Lens corrections** from Adobe when installed, otherwise from Lensfun.
- **Noise qualification** of your own camera inside the application.
- **Edit → Drives** sends finished photos to a drive-photo server.
- **Filmstrip filter** by stars, colours and flag.
- **Help** on every control, editable keyboard shortcuts and clearer messages.
- **Press and hold** an adjustment's name to see the photo without it.
- **Linux:** Flatpak and AppImage.

## Fixed

- Adjustments were no longer found after a daylight-saving change.
- Switching photos quickly could show the image of another photo.
- Two masks could share a name after a removal or a copy.
- The photo's name was partly hidden in the Information panel.
- Some cutout messages stayed in French in the English interface.

## Download

| System | Package | AI |
| --- | --- | --- |
| Windows 10 and 11 | Installer, or portable archive | Yes |
| Linux | Flatpak, AppImage, Ubuntu 24.04 archive | No |
| macOS 15, Apple Silicon | Experimental archive | No |

Compare the file's SHA-256 checksum with the one on the download page.

## Known limits

- The Windows packages are not signed: Windows may show a warning at first
  launch.
- The macOS archive has never been tried on a Mac.
- The outline proposed by the AI can overflow: check it at 100% before applying
  it.
- DNG files are checked in Lightroom, not in Photoshop or DxO.

Adjustments made with the beta are carried over automatically.

[Validation summary](validation-summary_en.md) ·
[Report a problem](https://ipr.drive-photo.fr/en/report/)
