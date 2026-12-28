#include "CarouselLayout.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace CarouselLayout {

namespace {

// A panorama spans several pages only when clearly wider than one page.
constexpr double spanThreshold = 1.5;

double pageAspect(Format format)
{
    const QSize size = pageSize(format);
    return double(size.width()) / size.height();
}

// The smallest move bringing one of the values onto one of the guides, or zero when none is
// within tolerance.
double snapDelta(const double (&values)[3], const std::vector<double> &guides, double tolerance)
{
    double best = std::numeric_limits<double>::infinity();
    for (const double value : values) {
        for (const double guide : guides) {
            const double delta = guide - value;
            if (std::abs(delta) <= tolerance && std::abs(delta) < std::abs(best))
                best = delta;
        }
    }
    return std::isfinite(best) ? best : 0.0;
}

} // namespace

QSize pageSize(Format format)
{
    const CarouselProject::FormatSpec &format_ = CarouselProject::spec(format);
    return QSize(format_.width, format_.height);
}

QSize stripSize(Format format, int pages)
{
    const QSize page = pageSize(format);
    return QSize(page.width() * std::max(pages, 1), page.height());
}

QRect pageRect(Format format, int page)
{
    const QSize size = pageSize(format);
    return QRect(page * size.width(), 0, size.width(), size.height());
}

QRectF toPixels(const QRectF &pageUnits, Format format)
{
    const QSize page = pageSize(format);
    return QRectF(pageUnits.x() * page.width(), pageUnits.y() * page.height(), pageUnits.width() * page.width(),
                  pageUnits.height() * page.height());
}

QRectF toPageUnits(const QRectF &pixels, Format format)
{
    const QSize page = pageSize(format);
    return QRectF(pixels.x() / page.width(), pixels.y() / page.height(), pixels.width() / page.width(),
                  pixels.height() / page.height());
}

QSizeF turnedSize(const QSizeF &photoSize, int quarterTurns)
{
    return (quarterTurns % 2) ? photoSize.transposed() : photoSize;
}

QRectF sourceRect(const QSizeF &frameSize, const QSizeF &photoSize, const QPointF &focus, double zoom)
{
    if (frameSize.isEmpty() || photoSize.isEmpty())
        return {};
    const double scale = std::max(frameSize.width() / photoSize.width(), frameSize.height() / photoSize.height())
                         * std::max(zoom, 1.0);
    const double width = std::min(frameSize.width() / scale, photoSize.width());
    const double height = std::min(frameSize.height() / scale, photoSize.height());
    const double centreX = std::clamp(focus.x() * photoSize.width(), width / 2, photoSize.width() - width / 2);
    const double centreY = std::clamp(focus.y() * photoSize.height(), height / 2, photoSize.height() - height / 2);
    return QRectF(centreX - width / 2, centreY - height / 2, width, height);
}

QPointF focusFor(const QRectF &source, const QSizeF &photoSize)
{
    if (photoSize.isEmpty())
        return QPointF(0.5, 0.5);
    return QPointF(std::clamp(source.center().x() / photoSize.width(), 0.0, 1.0),
                   std::clamp(source.center().y() / photoSize.height(), 0.0, 1.0));
}

int anchorPage(const Frame &frame)
{
    return std::max(0, int(std::floor(frame.rect.x() + 1e-6)));
}

int draftSpan(Format format, double ratio)
{
    const double aspect = pageAspect(format);
    if (!(ratio > aspect * spanThreshold))
        return 1;
    return std::max(2, int(std::lround(ratio / aspect)));
}

int backgroundSpan(Format format, const QSizeF &photoSize)
{
    if (photoSize.isEmpty())
        return 1;
    const double pages = photoSize.width() / photoSize.height() / pageAspect(format);
    return std::clamp(int(std::lround(pages)), 1, CarouselProject::maxPages);
}

QRectF fittedInPages(Format format, int firstPage, int span, double margin, double ratio)
{
    const QSize page = pageSize(format);
    span = std::max(span, 1);
    if (!(ratio > 0) || !std::isfinite(ratio))
        ratio = pageAspect(format) * span;
    const double inset = std::clamp(margin, 0.0, 0.4) * page.height(); // in pixels
    const double boxWidth = span * page.width() - 2 * inset;
    const double boxHeight = page.height() - 2 * inset;
    double width = boxWidth;
    double height = boxWidth / ratio;
    if (height > boxHeight) {
        height = boxHeight;
        width = boxHeight * ratio;
    }
    const QRectF pixels(firstPage * page.width() + (span * page.width() - width) / 2, (page.height() - height) / 2,
                        width, height);
    return toPageUnits(pixels, format);
}

int appendDraft(Project &project, const std::vector<DraftPhoto> &photos, double margin)
{
    const bool blank = project.frames.empty() && project.pages == 1;
    const int start = blank ? 0 : project.pages;
    const double aspect = pageAspect(project.format);
    int next = start;
    for (const DraftPhoto &photo : photos) {
        if (next >= CarouselProject::maxPages)
            break;
        const double ratio = photo.size.isEmpty() ? aspect : photo.size.width() / photo.size.height();
        const int span = std::min(draftSpan(project.format, ratio), CarouselProject::maxPages - next);
        Frame frame;
        frame.photo = photo.path;
        frame.rect = fittedInPages(project.format, next, span, margin, ratio);
        project.frames.push_back(frame);
        next += span;
    }
    project.pages = std::max(project.pages, next);
    return next - start;
}

QRectF snapped(const QRectF &rect, const Project &project, int skipFrame, double margin, double tolerance)
{
    const QSize page = pageSize(project.format);
    const QRectF pixels = toPixels(rect, project.format);
    const double inset = std::clamp(margin, 0.0, 0.4) * page.height();
    std::vector<double> xs;
    std::vector<double> ys = {0.0, double(page.height()), page.height() / 2.0, inset, page.height() - inset};
    for (int i = 0; i <= project.pages; ++i) {
        const double left = double(i) * page.width();
        xs.push_back(left);
        if (i < project.pages) {
            xs.push_back(left + page.width() / 2.0);
            xs.push_back(left + inset);
            xs.push_back(left + page.width() - inset);
        }
    }
    for (int i = 0; i < int(project.frames.size()); ++i) {
        if (i == skipFrame)
            continue;
        const QRectF other = toPixels(project.frames[size_t(i)].rect, project.format);
        xs.insert(xs.end(), {other.left(), other.right(), other.center().x()});
        ys.insert(ys.end(), {other.top(), other.bottom(), other.center().y()});
    }
    const double reach = std::max(tolerance, 0.0) * page.height();
    const double horizontal[3] = {pixels.left(), pixels.right(), pixels.center().x()};
    const double vertical[3] = {pixels.top(), pixels.bottom(), pixels.center().y()};
    const QRectF moved = pixels.translated(snapDelta(horizontal, xs, reach), snapDelta(vertical, ys, reach));
    return toPageUnits(moved, project.format);
}

void insertPage(Project &project, int at)
{
    if (project.pages >= CarouselProject::maxPages)
        return;
    at = std::clamp(at, 0, project.pages);
    for (Frame &frame : project.frames) {
        if (anchorPage(frame) >= at)
            frame.rect.translate(1, 0);
    }
    ++project.pages;
}

void removePage(Project &project, int page)
{
    if (page < 0 || page >= project.pages)
        return;
    project.frames.erase(std::remove_if(project.frames.begin(), project.frames.end(),
                                        [page](const Frame &frame) { return anchorPage(frame) == page; }),
                         project.frames.end());
    if (project.pages == 1)
        return;
    for (Frame &frame : project.frames) {
        if (anchorPage(frame) > page)
            frame.rect.translate(-1, 0);
    }
    --project.pages;
}

void movePage(Project &project, int from, int to)
{
    if (from == to || from < 0 || to < 0 || from >= project.pages || to >= project.pages)
        return;
    for (Frame &frame : project.frames) {
        const int anchor = anchorPage(frame);
        int target = anchor;
        if (anchor == from)
            target = to;
        else if (from < to && anchor > from && anchor <= to)
            target = anchor - 1;
        else if (from > to && anchor >= to && anchor < from)
            target = anchor + 1;
        frame.rect.translate(target - anchor, 0);
    }
}

std::vector<bool> occupiedPages(const Project &project)
{
    constexpr double overlap = 1e-3; // a frame touching a page edge does not occupy it
    std::vector<bool> occupied(size_t(std::max(project.pages, 0)), false);
    for (const Frame &frame : project.frames) {
        const QRectF &rect = frame.rect;
        if (rect.bottom() <= overlap || rect.top() >= 1.0 - overlap)
            continue;
        for (int page = 0; page < project.pages; ++page) {
            if (std::min(rect.right(), page + 1.0) - std::max(rect.left(), double(page)) > overlap)
                occupied[size_t(page)] = true;
        }
    }
    return occupied;
}

int removeEmptiedPages(Project &project, const std::vector<bool> &before)
{
    const std::vector<bool> now = occupiedPages(project);
    int removed = 0;
    for (int page = project.pages - 1; page >= 0 && project.pages > 1; --page) {
        if (size_t(page) < before.size() && before[size_t(page)] && !now[size_t(page)]) {
            removePage(project, page);
            ++removed;
        }
    }
    return removed;
}

QRect gridCrop(Format format)
{
    const QSize page = pageSize(format);
    constexpr double gridAspect = 3.0 / 4.0;
    if (double(page.width()) / page.height() > gridAspect) {
        const int width = int(std::lround(page.height() * gridAspect));
        return QRect((page.width() - width) / 2, 0, width, page.height());
    }
    const int height = int(std::lround(page.width() / gridAspect));
    return QRect(0, (page.height() - height) / 2, page.width(), height);
}

QRect safeArea(Format format)
{
    const QSize page = pageSize(format);
    if (format != Format::FullScreen)
        return QRect(QPoint(0, 0), page);
    // Header tabs at the top, caption and sound at the bottom, buttons on the right.
    constexpr int top = 160, bottom = 440, left = 60, right = 160;
    return QRect(left, top, page.width() - left - right, page.height() - top - bottom);
}

} // namespace CarouselLayout
