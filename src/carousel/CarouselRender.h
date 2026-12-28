#ifndef IPR_CAROUSEL_CAROUSELRENDER_H
#define IPR_CAROUSEL_CAROUSELRENDER_H

#include "CarouselProject.h"
#include "ExportService.h"

#include <QImage>
#include <QStringList>

#include <functional>
#include <vector>

// Rendering of a carousel: each photo with its IPR recipe, the strip composed at the export
// size, cut exactly at the page boundaries and written as numbered sRGB JPEG files.
namespace CarouselRender {

// A photo rendered with its saved recipe, as an sRGB QImage (RGB32), cropped as its recipe
// says. maxExtent limits the longer side for a preview (the edit proxy, faster); 0 renders
// at full resolution, as an export does. Memory is reserved through the cache controller
// while the photo is decoded. Null with error set on failure or cancellation.
QImage renderPhoto(const QString &file, const ExportService::Decoder &decode, ImageCacheController *memory,
                   const ImageCacheController::CancelToken &cancel, int maxExtent, QString *error);

// The image of a photo for the strip, already rendered; null for a missing or failed photo.
using PhotoSource = std::function<QImage(const QString &file)>;

// The whole strip at the export size: background colour, background image (covering the
// strip, blurred and dimmed), then the frames in order, each photo turned and covering its
// frame around its focus. Gives null when cancelled. missing lists the photos the source
// could not give.
QImage composeStrip(const CarouselProject::Project &project, const PhotoSource &photo,
                    const std::function<bool()> &cancelled = {}, QStringList *missing = nullptr);

// The pages of a strip, cut exactly at their boundaries.
std::vector<QImage> cutPages(const QImage &strip, CarouselProject::Format format, int pages);

// A base name for which none of the pages' files exists yet in the folder: name, then
// name-2, name-3...
QString freeBaseName(const QString &folder, const QString &name, int pages);
// The file name of a page: <base>_01.jpg, <base>_02.jpg...
QString pageFileName(const QString &base, int page);

// Writes the pages as sRGB JPEG files with an embedded profile, never replacing a file.
// Gives the written paths; on failure, the files already written stay and error is set.
QStringList writePages(const std::vector<QImage> &pages, const QString &folder, const QString &base, int quality,
                       QString *error);

} // namespace CarouselRender

#endif // IPR_CAROUSEL_CAROUSELRENDER_H
