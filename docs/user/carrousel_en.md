# Composing an Instagram or TikTok carousel

*[Français](carrousel.md) | [English](carrousel_en.md)*

A carousel is a series of pages published together. IPR composes them on one
continuous strip: a photo can fit on one page or span several, a panorama for
instance, and the export cuts the strip exactly at the page boundaries. Photos
are rendered with their IPR edits; the carousel keeps links to them without
copying them.

## Creating and opening

- Select photos in the filmstrip (`Ctrl+click`), right-click one of them, then choose
  **Create a Carousel with the Selection…**. **File → New Carousel…** opens an
  empty carousel, as does the **New** button of its window. The carousel opens
  in a separate window: the main window stays usable.
- IPR places one photo per page. A panorama much wider than the page spans
  several pages, roughly according to its shape. A window shows the loading:
  how many photos are already rendered with their edits. **Continue Without
  Waiting** closes it; rendering goes on.
- The **ribbon** at the bottom of the window shows the photos of the folder
  open in the main window; a check mark flags those already in the carousel.
  A double-click adds a photo at the end; dragged onto a page, it is placed
  there. Dropped after the last page, it creates a new one. The ✕ shown on
  hover removes a photo from the ribbon without touching the file; **Show
  Again** puts them all back.
- **File → Open Carousel…** reopens a saved `.iprcarousel` file. If the photos
  were moved together with the carousel file, IPR finds them next to it.

## Page format

| Format | Page size |
| --- | --- |
| Full Screen 9:16 (TikTok) | 1080 × 1920 px |
| Portrait 4:5 (Instagram) | 1080 × 1350 px |
| Portrait 3:4 (Instagram app) | 1080 × 1440 px |
| Square 1:1 | 1080 × 1080 px |
| Landscape 1.91:1 (Instagram) | 1080 × 566 px |

Instagram crops every page to the format of the first one and publishes at
most 20 pages: beyond that, a banner warns you. IPR accepts up to 35 pages.
**Guides** shows the Instagram profile grid crop (3:4) on the first page and,
in full screen, the area covered by the TikTok buttons.

## Laying out

- **Dragging** a frame moves it; it snaps to page edges and centres, to the
  margin and to the other frames. Hold `Alt` to place it freely. A page this
  move leaves empty is deleted and the following pages close up; a page added
  empty on purpose stays.
- Pages are shown with a thin gap between them, as the platforms show them.
  The gap exists only on screen: the export cuts the strip exactly at the page
  boundaries.
- The corner **handles** resize the frame; `Shift` keeps its proportions.
- The **wheel** over a frame zooms into the photo; `Ctrl`+drag moves the photo
  inside its frame. A **double-click** makes the frame fill the page, or fits
  it to the photo again.
- **Right-clicking** a frame offers: rotate a quarter turn, fill or fit to the
  page, bring to front or send to back, use the photo as background, remove
  from the carousel (also `Delete`).
- Above each page, ◀ ▶ move it with its photos, + inserts an empty page after
  it and ✕ deletes it with the photos that start on it.
- **Background…** sets the background colour, or a background image, with its
  blur and darkening. The image covers as many pages as its shape calls for
  (one for a portrait, two or three for a landscape), then repeats: over 7
  pages, a 3-page image appears two and a third times.
- `Ctrl+wheel` zooms the view; `Ctrl+Z` and `Ctrl+Shift+Z` undo and redo.

A photo edited in the main window is rendered again in the carousel when you
come back to it.

## Saving, exporting, sending

- **Save** (`Ctrl+S`) writes the `.iprcarousel` file: format, pages, frames,
  background and links to the photos. Closing the window ends the carousel:
  with unsaved changes, IPR asks what to do, and the next carousel starts
  blank.
- **Export…** writes one sRGB JPEG per page, at the format's size, numbered
  `name_01.jpg`, `name_02.jpg`… in the chosen folder. An existing file is never
  replaced: IPR adds `-2`, `-3`… to the name. If a photo cannot be found, the
  export stops without writing anything and names it.
- **Send to drive-photo…** exports the pages, then opens the sending window
  described in [Sending photos to drive-photo](envoi-drive-photo_en.md).

IPR does not publish to Instagram or TikTok directly: publish the exported
files from the platform's app, in the order of their numbers.
