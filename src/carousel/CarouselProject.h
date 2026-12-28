#ifndef IPR_CAROUSEL_CAROUSELPROJECT_H
#define IPR_CAROUSEL_CAROUSELPROJECT_H

#include <QColor>
#include <QPointF>
#include <QRectF>
#include <QString>

#include <vector>

// A carousel for Instagram or TikTok (issue #95): pages of one format laid side by side on
// a strip, photos placed as frames that may span page boundaries, and a background. The
// carousel only refers to the photos; they are rendered with their IPR recipe at export.
namespace CarouselProject {

enum class Format {
    FullScreen, // 9:16, TikTok photo mode
    Portrait,   // 4:5, Instagram
    Tall,       // 3:4, Instagram app (not its publishing API)
    Square,     // 1:1
    Landscape,  // 1.91:1, Instagram
};

struct FormatSpec {
    Format format;
    const char *key; // stable name in the project file
    int width;       // export size of one page, in pixels
    int height;
};

// The five formats, in menu order.
const std::vector<FormatSpec> &formats();
const FormatSpec &spec(Format format);
// The format of this key, or false when the key is unknown.
bool formatFromKey(const QString &key, Format *format);

inline constexpr int instagramMaxPages = 20;
inline constexpr int maxPages = 35; // TikTok photo mode

// A photo on the strip. The rectangle is in page units: x and width count pages (1.5 is
// the middle of the second page), y and height count page heights, so a format change
// keeps every frame on its page. The photo covers its frame; zoom enlarges it from that
// cover size, and focus is the point of the photo, from 0 to 1, kept at the frame's centre.
struct Frame {
    QString photo;
    QRectF rect;
    QPointF focus{0.5, 0.5};
    double zoom = 1.0;
    int quarterTurns = 0; // clockwise, 0 to 3
};

struct Background {
    QColor colour{Qt::white};
    QString image;    // a photo covering the strip, rendered with its recipe; empty for the colour
    double blur = 0;  // 0 to 1, in a share of the page height
    double dim = 0;   // 0 to 1
};

struct Project {
    Format format = Format::Portrait;
    int pages = 1;
    Background background;
    std::vector<Frame> frames; // drawn in this order, the last on top
};

inline constexpr int fileVersion = 1;
inline constexpr const char *fileSuffix = "iprcarousel";

// Writes the project as JSON, atomically. Photo paths are stored absolute and relative to
// the carousel file, so a folder moved with its photos still opens.
bool save(const Project &project, const QString &path, QString *error = nullptr);
// Reads a project. Invalid values are brought back into range; an unreadable file, an
// unknown format or a newer version gives false with error set.
bool load(const QString &path, Project *project, QString *error = nullptr);

} // namespace CarouselProject

#endif // IPR_CAROUSEL_CAROUSELPROJECT_H
