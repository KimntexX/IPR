#ifndef IPR_CAROUSEL_CAROUSELLAYOUT_H
#define IPR_CAROUSEL_CAROUSELLAYOUT_H

#include "CarouselProject.h"

#include <QRect>
#include <QRectF>
#include <QSize>

#include <vector>

// Geometry of a carousel: where pages and frames fall on the strip, in export pixels, which
// part of a photo a frame shows, the first draft from chosen photos, snapping, page
// management and the platforms' guides. Pure functions, without rendering.
namespace CarouselLayout {

using CarouselProject::Format;
using CarouselProject::Frame;
using CarouselProject::Project;

QSize pageSize(Format format);
// All pages side by side; page i covers x from i * width to (i + 1) * width exactly.
QSize stripSize(Format format, int pages);
QRect pageRect(Format format, int page);

// A rectangle in page units to strip pixels and back.
QRectF toPixels(const QRectF &pageUnits, Format format);
QRectF toPageUnits(const QRectF &pixels, Format format);

// The part of the photo, in its pixels after the quarter turns, shown by a frame of this
// size in pixels: the photo covers the frame, then zoom (at least 1) enlarges it around
// focus, clamped so the frame never shows beyond the photo. Empty for an empty size.
QRectF sourceRect(const QSizeF &frameSize, const QSizeF &photoSize, const QPointF &focus, double zoom);
// The photo's size after its quarter turns.
QSizeF turnedSize(const QSizeF &photoSize, int quarterTurns);
// The focus that shows this source rectangle: its centre, as a share of the photo. Inverse
// of sourceRect, for the drag of a photo inside its frame.
QPointF focusFor(const QRectF &source, const QSizeF &photoSize);

// The page a frame belongs to when pages are moved or removed: the one holding its left
// edge (a panorama goes with its first page).
int anchorPage(const Frame &frame);

// The first draft from photos, in the ribbon order: one photo per page, fitted whole inside
// the page with this margin (a share of the page height). A photo much wider than a page
// spans as many pages as its width asks, so a panorama slides from one page to the next.
// Gives the number of pages used.
struct DraftPhoto {
    QString path;
    QSizeF size; // after orientation; an empty size counts as the page's ratio
};
int appendDraft(Project &project, const std::vector<DraftPhoto> &photos, double margin);
// The pages a photo of this ratio (width / height) spans in a draft: 1, or more for a photo
// much wider than a page.
int draftSpan(Format format, double ratio);
// The pages one copy of the background photo covers: its width at the page height, rounded,
// at least one page. A landscape photo spans several pages and repeats along the strip.
int backgroundSpan(Format format, const QSizeF &photoSize);
// The largest rectangle of this ratio, centred in span pages from firstPage, inside the
// margin (a share of the page height), in page units.
QRectF fittedInPages(Format format, int firstPage, int span, double margin, double ratio);

// Moves a rectangle in page units so that its edges or centre meet the nearest guide (page
// edges and centres, the margin, the other frames' edges) within tolerance, given in page
// heights. Each axis snaps on its own.
QRectF snapped(const QRectF &rect, const Project &project, int skipFrame, double margin, double tolerance);

// Pages. Frames move with their anchor page; removing a page removes its frames.
void insertPage(Project &project, int at);
void removePage(Project &project, int page);
void movePage(Project &project, int from, int to);
// For each page, whether a frame shows something on it (overlapping it, not only touching).
std::vector<bool> occupiedPages(const Project &project);
// Removes the pages that were occupied before an edit and that the edit left empty, so that
// moving the last photo off a page closes the gap; pages left empty on purpose stay. Gives the
// number of pages removed; the last page always stays.
int removeEmptiedPages(Project &project, const std::vector<bool> &before);

// Instagram's profile grid shows the first post cropped to 3:4 around its centre: the kept
// part of the page, in page pixels.
QRect gridCrop(Format format);
// The zone left free by the platform's buttons and captions, in page pixels: indicative,
// for the full screen format only (TikTok); the whole page otherwise.
QRect safeArea(Format format);

} // namespace CarouselLayout

#endif // IPR_CAROUSEL_CAROUSELLAYOUT_H
