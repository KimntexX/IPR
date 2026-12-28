// Carousel geometry and project file (issue #95): pages cut exactly at their boundaries,
// frames showing only their photo, the first draft, page management, the file round trip,
// the composed strip and the written pages.
#include "CarouselLayout.h"
#include "CarouselProject.h"
#include "CarouselRender.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImageReader>
#include <QPainter>
#include <QTemporaryDir>

#include <cmath>
#include <iostream>

using namespace CarouselLayout;
using CarouselProject::Format;

namespace {

int failures = 0;

bool check(bool condition, const char *what)
{
    if (!condition) {
        std::cerr << "FAILED: " << what << '\n';
        ++failures;
    }
    return condition;
}

bool near(double a, double b, double tolerance = 1e-6)
{
    return std::abs(a - b) <= tolerance;
}

void pagesTileTheStripExactly()
{
    for (const CarouselProject::FormatSpec &format : CarouselProject::formats()) {
        const QSize strip = stripSize(format.format, 7);
        check(strip == QSize(format.width * 7, format.height), "the strip is seven pages wide");
        int covered = 0;
        for (int page = 0; page < 7; ++page) {
            const QRect rect = pageRect(format.format, page);
            check(rect.left() == covered, "each page starts where the previous one ends");
            covered += rect.width();
        }
        check(covered == strip.width(), "the pages cover the strip without gap or overlap");
    }
    check(pageSize(Format::FullScreen) == QSize(1080, 1920), "full screen is 1080 x 1920");
    check(pageSize(Format::Landscape) == QSize(1080, 566), "landscape is 1080 x 566");
    const QRectF units(1.5, 0.25, 1.0, 0.5);
    const QRectF back = toPageUnits(toPixels(units, Format::Portrait), Format::Portrait);
    check(near(back.x(), units.x()) && near(back.width(), units.width()) && near(back.y(), units.y()),
          "page units survive a trip through pixels");
}

void framesShowOnlyTheirPhoto()
{
    const QSizeF photo(6000, 4000);
    // A square frame on a 3:2 photo shows the full height, centred.
    QRectF source = sourceRect(QSizeF(1000, 1000), photo, QPointF(0.5, 0.5), 1.0);
    check(near(source.height(), 4000) && near(source.width(), 4000) && near(source.left(), 1000),
          "a square frame shows the centred full height");
    // A focus at the edge is held back so the frame never leaves the photo.
    source = sourceRect(QSizeF(1000, 1000), photo, QPointF(0.0, 0.0), 2.0);
    check(near(source.left(), 0) && near(source.top(), 0) && near(source.width(), 2000), "zoom 2 halves the shown part");
    source = sourceRect(QSizeF(1000, 1000), photo, QPointF(1.0, 1.0), 3.0);
    check(source.right() <= photo.width() + 1e-6 && source.bottom() <= photo.height() + 1e-6,
          "the shown part stays inside the photo");
    const QPointF focus = focusFor(sourceRect(QSizeF(500, 800), photo, QPointF(0.3, 0.6), 1.5), photo);
    const QRectF again = sourceRect(QSizeF(500, 800), photo, focus, 1.5);
    check(near(again.left(), sourceRect(QSizeF(500, 800), photo, QPointF(0.3, 0.6), 1.5).left()),
          "focusFor gives back the same shown part");
    check(sourceRect(QSizeF(), photo, QPointF(), 1).isEmpty(), "an empty frame shows nothing");
    check(turnedSize(photo, 1) == QSizeF(4000, 6000) && turnedSize(photo, 2) == photo, "quarter turns swap the sides");
}

void theDraftPlacesOnePhotoPerPageAndSpansPanoramas()
{
    CarouselProject::Project project;
    project.format = Format::Square;
    const int used = appendDraft(project,
                                 {{QStringLiteral("a.cr3"), QSizeF(6000, 4000)},
                                  {QStringLiteral("pano.cr3"), QSizeF(12000, 3000)},
                                  {QStringLiteral("b.cr3"), QSizeF(4000, 6000)}},
                                 0.05);
    check(used == 6 && project.pages == 6, "three photos, the panorama on four pages");
    check(project.frames.size() == 3, "one frame per photo");
    if (project.frames.size() == 3) {
        const QRectF pano = toPixels(project.frames[1].rect, Format::Square);
        check(anchorPage(project.frames[1]) == 1, "the panorama starts on the second page");
        check(near(pano.width() / pano.height(), 4.0, 1e-3), "the panorama keeps its ratio");
        check(pano.left() >= 1080 && pano.right() <= 5 * 1080, "the panorama stays on its four pages");
        const QRectF last = toPixels(project.frames[2].rect, Format::Square);
        check(anchorPage(project.frames[2]) == 5 && near(last.height(), 1080 * 0.9, 1e-6), "the portrait fills the page height minus the margins");
    }
    // A second draft goes after the existing pages.
    check(appendDraft(project, {{QStringLiteral("c.cr3"), QSizeF()}}, 0.0) == 1 && project.pages == 7,
          "a later draft appends pages");
    CarouselProject::Project full;
    full.pages = CarouselProject::maxPages;
    full.frames.push_back({});
    check(appendDraft(full, {{QStringLiteral("d.cr3"), QSizeF(10, 10)}}, 0.0) == 0, "no page beyond the maximum");
}

void snappingMeetsPageGuides()
{
    CarouselProject::Project project;
    project.format = Format::Square;
    project.pages = 2;
    // A frame 4 px right of the page boundary snaps onto it.
    const QRectF rect = toPageUnits(QRectF(1084, 300, 400, 400), Format::Square);
    const QRectF moved = toPixels(snapped(rect, project, -1, 0.0, 0.01), Format::Square);
    check(near(moved.left(), 1080, 1e-6), "the left edge meets the page boundary");
    const QRectF far = toPixels(snapped(toPageUnits(QRectF(1150, 300, 400, 400), Format::Square), project, -1, 0.0, 0.01),
                                Format::Square);
    check(near(far.left(), 1150, 1e-6), "beyond the tolerance, nothing moves");
}

CarouselProject::Frame frameOnPage(int page, const QString &name)
{
    CarouselProject::Frame frame;
    frame.photo = name;
    frame.rect = QRectF(page + 0.1, 0.1, 0.8, 0.8);
    return frame;
}

void pagesMoveWithTheirFrames()
{
    CarouselProject::Project project;
    project.pages = 4;
    for (int page = 0; page < 4; ++page)
        project.frames.push_back(frameOnPage(page, QString::number(page)));
    movePage(project, 0, 2);
    check(anchorPage(project.frames[0]) == 2 && anchorPage(project.frames[1]) == 0 && anchorPage(project.frames[2]) == 1
              && anchorPage(project.frames[3]) == 3,
          "moving the first page to the third shifts the two between");
    removePage(project, 0);
    check(project.pages == 3 && project.frames.size() == 3, "removing a page removes its frame");
    insertPage(project, 1);
    check(project.pages == 4 && anchorPage(project.frames[0]) == 2, "an inserted page pushes the following frames");
    CarouselProject::Project single;
    single.frames.push_back(frameOnPage(0, QStringLiteral("x")));
    removePage(single, 0);
    check(single.pages == 1 && single.frames.empty(), "the last page stays, emptied");
}

void emptiedPagesClose()
{
    CarouselProject::Project project;
    project.pages = 4;
    project.frames.push_back({QStringLiteral("a"), QRectF(0.1, 0.1, 0.8, 0.8)});
    project.frames.push_back({QStringLiteral("panorama"), QRectF(1.0, 0.0, 2.0, 1.0)});
    // Page 4 stays empty on purpose; a frame touching a page edge does not occupy that page.
    project.frames.push_back({QStringLiteral("edge"), QRectF(0.5, 0.2, 0.5, 0.5)});
    const std::vector<bool> before = occupiedPages(project);
    check(before == std::vector<bool>({true, true, true, false}), "pages 1 to 3 are occupied, page 4 is empty");

    // The last photo of page 1 moves to page 3: page 1 closes, page 4 (empty before) stays.
    project.frames[0].rect = QRectF(2.2, 0.1, 0.5, 0.5);
    project.frames[2].rect = QRectF(2.1, 0.6, 0.3, 0.3);
    check(removeEmptiedPages(project, before) == 1 && project.pages == 3, "the emptied page is removed");
    check(near(project.frames[1].rect.x(), 0.0) && near(project.frames[0].rect.x(), 1.2),
          "the pages after it move back with their photos");
    const std::vector<bool> after = occupiedPages(project);
    check(after == std::vector<bool>({true, true, false}), "the page left empty on purpose stays");

    CarouselProject::Project single;
    single.frames.push_back({QStringLiteral("a"), QRectF(0.1, 0.1, 0.5, 0.5)});
    const std::vector<bool> one = occupiedPages(single);
    single.frames[0].rect = QRectF(0.1, 1.5, 0.5, 0.5);
    check(removeEmptiedPages(single, one) == 0 && single.pages == 1, "the last page always stays");
}

void guidesFitTheirPage()
{
    check(gridCrop(Format::Portrait) == QRect(33, 0, 1013, 1350), "the 4:5 grid crop is 1013 x 1350 centred");
    check(gridCrop(Format::FullScreen) == QRect(0, 240, 1080, 1440), "the 9:16 grid crop is 1080 x 1440 centred");
    check(QRect(QPoint(0, 0), pageSize(Format::FullScreen)).contains(safeArea(Format::FullScreen)), "the safe area is inside the page");
    check(safeArea(Format::Square) == QRect(0, 0, 1080, 1080), "no overlay outside full screen");
}

void theFileRoundTrips()
{
    QTemporaryDir folder;
    if (!check(folder.isValid(), "temporary folder"))
        return;
    QDir(folder.path()).mkpath(QStringLiteral("photos"));
    const QString photo = folder.filePath(QStringLiteral("photos/été 1.cr3"));
    QFile touch(photo);
    check(touch.open(QIODevice::WriteOnly), "photo stand-in");
    touch.close();

    CarouselProject::Project project;
    project.format = Format::FullScreen;
    project.pages = 3;
    project.background.colour = QColor(QStringLiteral("#203040"));
    project.background.blur = 0.4;
    CarouselProject::Frame frame = frameOnPage(1, photo);
    frame.focus = QPointF(0.2, 0.7);
    frame.zoom = 1.8;
    frame.quarterTurns = 3;
    project.frames.push_back(frame);
    const QString path = folder.filePath(QStringLiteral("post.iprcarousel"));
    QString error;
    check(CarouselProject::save(project, path, &error), "the carousel is saved");

    CarouselProject::Project read;
    check(CarouselProject::load(path, &read, &error), "the carousel is read back");
    check(read.format == Format::FullScreen && read.pages == 3 && read.background.colour == project.background.colour
              && near(read.background.blur, 0.4),
          "format, pages and background survive");
    if (check(read.frames.size() == 1, "the frame survives")) {
        const CarouselProject::Frame &back = read.frames.front();
        check(QFileInfo(back.photo) == QFileInfo(photo) && back.quarterTurns == 3 && near(back.zoom, 1.8)
                  && near(back.focus.x(), 0.2) && near(back.rect.x(), 1.1),
              "the frame's photo, turn, zoom, focus and place survive");
    }

    // The folder moved with its photos: the relative path finds them.
    check(QDir(folder.path()).mkpath(QStringLiteral("moved")), "destination folder");
    check(QDir().rename(folder.filePath(QStringLiteral("photos")), folder.filePath(QStringLiteral("moved/photos"))),
          "the photos are moved");
    QFile::copy(path, folder.filePath(QStringLiteral("moved/post.iprcarousel")));
    check(CarouselProject::load(folder.filePath(QStringLiteral("moved/post.iprcarousel")), &read, &error)
              && read.frames.size() == 1 && QFileInfo::exists(read.frames.front().photo),
          "a moved folder still finds its photos");
}

void badFilesAreRefused()
{
    QTemporaryDir folder;
    const QString path = folder.filePath(QStringLiteral("bad.iprcarousel"));
    QString error;
    CarouselProject::Project project;
    check(!CarouselProject::load(path, &project, &error) && !error.isEmpty(), "a missing file is refused with a message");
    QFile file(path);
    check(file.open(QIODevice::WriteOnly), "the bad file can be written");
    file.write(R"({"type":"ipr-carousel","version":99,"format":"square"})");
    file.close();
    check(!CarouselProject::load(path, &project, &error), "a newer version is refused");
    check(file.open(QIODevice::WriteOnly | QIODevice::Truncate), "the bad file can be rewritten");
    file.write(R"({"type":"ipr-carousel","version":1,"format":"round","pages":2})");
    file.close();
    check(!CarouselProject::load(path, &project, &error), "an unknown format is refused");
    check(file.open(QIODevice::WriteOnly | QIODevice::Truncate), "the bad file can be rewritten");
    file.write(R"({"type":"ipr-carousel","version":1,"format":"square","pages":500,"background":{"blur":9},
                   "frames":[{"photo":{"path":"x"},"rect":[0,0,-1,1]},{"photo":{"path":"y"},"rect":[0,0,1,1],"zoom":0.1,"quarterTurns":-1}]})");
    file.close();
    check(CarouselProject::load(path, &project, &error), "out-of-range values are read");
    check(project.pages == CarouselProject::maxPages && near(project.background.blur, 1.0), "pages and blur are brought into range");
    check(project.frames.size() == 1 && near(project.frames.front().zoom, 1.0) && project.frames.front().quarterTurns == 3,
          "an empty frame is dropped, zoom and turns are brought into range");
}

// Two colours side by side: left half, right half.
QImage halves(QSize size, QColor left, QColor right)
{
    QImage image(size, QImage::Format_RGB32);
    image.fill(right);
    QPainter painter(&image);
    painter.fillRect(QRect(0, 0, size.width() / 2, size.height()), left);
    return image;
}

bool closeTo(QRgb pixel, QColor colour)
{
    const QColor got(pixel);
    return std::abs(got.red() - colour.red()) <= 8 && std::abs(got.green() - colour.green()) <= 8
           && std::abs(got.blue() - colour.blue()) <= 8;
}

void theStripShowsEachPhotoInItsFrame()
{
    CarouselProject::Project project;
    project.format = Format::Square;
    project.pages = 3;
    project.background.colour = Qt::white;
    // A panorama over the first two pages, a turned photo inside page 3, a missing photo.
    project.frames.push_back({QStringLiteral("panorama"), QRectF(0, 0, 2, 1)});
    project.frames.push_back({QStringLiteral("turned"), QRectF(2.25, 0.25, 0.5, 0.5)});
    project.frames.back().quarterTurns = 1;
    project.frames.push_back({QStringLiteral("absent"), QRectF(2.0, 0.8, 0.1, 0.1)});
    const auto source = [](const QString &file) {
        if (file == QLatin1String("panorama"))
            return halves(QSize(400, 200), Qt::red, Qt::blue);
        if (file == QLatin1String("turned"))
            return halves(QSize(200, 200), Qt::blue, Qt::green);
        return QImage();
    };
    QStringList missing;
    const QImage strip = CarouselRender::composeStrip(project, source, {}, &missing);
    if (!check(strip.size() == QSize(3240, 1080), "the strip is three square pages wide"))
        return;
    check(missing == QStringList{QStringLiteral("absent")}, "the missing photo is reported");
    check(closeTo(strip.pixel(2200, 100), Qt::white), "the background shows around the frames");
    check(closeTo(strip.pixel(2700, 400), Qt::blue) && closeTo(strip.pixel(2700, 700), Qt::green),
          "a quarter turn is clockwise: the left half comes on top");
    const std::vector<QImage> pages = CarouselRender::cutPages(strip, Format::Square, 3);
    if (!check(pages.size() == 3 && pages[0].size() == QSize(1080, 1080), "three pages of 1080 x 1080"))
        return;
    check(closeTo(pages[0].pixel(1070, 540), Qt::red) && closeTo(pages[1].pixel(10, 540), Qt::blue),
          "the panorama is cut exactly at the page boundary");
    check(CarouselRender::cutPages(strip, Format::Square, 2).empty(), "a strip of another size is not cut");
    check(CarouselRender::composeStrip(project, source, [] { return true; }).isNull(), "a cancelled strip is null");
}

void theBackgroundRepeatsByItsSpan()
{
    check(backgroundSpan(Format::Portrait, QSizeF(1600, 2000)) == 1, "a portrait background covers one page");
    check(backgroundSpan(Format::Portrait, QSizeF(3000, 2000)) == 2, "a 3:2 background spans two 4:5 pages");
    check(backgroundSpan(Format::Square, QSizeF(600, 200)) == 3, "a 3:1 background spans three square pages");
    check(backgroundSpan(Format::Square, QSizeF()) == 1, "an unknown background covers one page");

    // Seven square pages under a 3:1 background: two copies and a third of one.
    CarouselProject::Project project;
    project.format = Format::Square;
    project.pages = 7;
    project.background.image = QStringLiteral("background");
    const auto source = [](const QString &file) {
        return file == QLatin1String("background") ? halves(QSize(600, 200), Qt::red, Qt::blue) : QImage();
    };
    const QImage strip = CarouselRender::composeStrip(project, source);
    if (!check(strip.size() == QSize(7560, 1080), "the strip is seven square pages wide"))
        return;
    check(closeTo(strip.pixel(100, 540), Qt::red) && closeTo(strip.pixel(2000, 540), Qt::blue),
          "the first copy spans three pages, not the whole strip");
    check(closeTo(strip.pixel(3240 + 100, 540), Qt::red) && closeTo(strip.pixel(6480 + 100, 540), Qt::red),
          "the background starts again every three pages");
}

void pagesAreWrittenAsSrgbJpegs()
{
    QTemporaryDir folder;
    QString error;
    const std::vector<QImage> pages{halves(QSize(1080, 1350), Qt::red, Qt::blue), halves(QSize(1080, 1350), Qt::blue, Qt::red)};
    const QString base = CarouselRender::freeBaseName(folder.path(), QStringLiteral("été: plage?"), 2);
    check(!base.contains(QLatin1Char(':')) && !base.contains(QLatin1Char('?')), "forbidden characters leave the name");
    const QStringList written = CarouselRender::writePages(pages, folder.path(), base, 92, &error);
    if (!check(written.size() == 2 && error.isEmpty(), "both pages are written"))
        return;
    check(QFileInfo(written[0]).fileName() == base + QStringLiteral("_01.jpg"), "pages are numbered from 01");
    QImageReader reader(written[1]);
    const QImage page = reader.read();
    check(page.size() == QSize(1080, 1350), "the page keeps its export size");
    check(page.colorSpace().isValid() && page.colorSpace().primaries() == QColorSpace::Primaries::SRgb,
          "the JPEG carries an sRGB profile");
    check(CarouselRender::freeBaseName(folder.path(), QStringLiteral("été: plage?"), 2) == base + QStringLiteral("-2"),
          "a second export does not replace the first");
    check(CarouselRender::freeBaseName(folder.path(), QString(), 1) == QStringLiteral("carrousel"), "an empty name gets a default");
}

} // namespace

int main(int argc, char **argv)
{
    QCoreApplication application(argc, argv);
    pagesTileTheStripExactly();
    framesShowOnlyTheirPhoto();
    theDraftPlacesOnePhotoPerPageAndSpansPanoramas();
    snappingMeetsPageGuides();
    pagesMoveWithTheirFrames();
    guidesFitTheirPage();
    emptiedPagesClose();
    theFileRoundTrips();
    badFilesAreRefused();
    theStripShowsEachPhotoInItsFrame();
    pagesAreWrittenAsSrgbJpegs();
    theBackgroundRepeatsByItsSpan();
    if (failures)
        std::cerr << failures << " check(s) failed\n";
    else
        std::cout << "carousel tests passed\n";
    return failures ? 1 : 0;
}
