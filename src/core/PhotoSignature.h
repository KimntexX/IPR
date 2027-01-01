#ifndef IPR_CORE_PHOTOSIGNATURE_H
#define IPR_CORE_PHOTOSIGNATURE_H

#include <QCborMap>
#include <QColor>
#include <QImage>
#include <QRectF>
#include <QString>
#include <QVariantMap>

#include <optional>

// The signature written on an exported photo: a line of text, its style and its place. Sizes
// are fractions of the image's shorter side, so that a signature keeps its proportions from the
// preview to a full-resolution export, whatever the photo's size or orientation.
// It is drawn on the sRGB pixels of a JPEG, PNG or TIFF export, never on a DNG.
namespace PhotoSignature {

// Where the text stands in the image, read as a 3 x 3 grid.
enum class Anchor { TopLeft, Top, TopRight, Left, Center, Right, BottomLeft, Bottom, BottomRight };

struct Style
{
    QString name;          // the user's name for this signature (« Perso », « Club »…)
    QString text;          // what is written; nothing is drawn when it is blank
    QString fontFamily;    // empty: the interface's font
    double size = 3.0;     // font height, percent of the shorter side
    QColor color = QColor(255, 255, 255);
    int opacity = 80;      // percent
    bool bold = false;
    bool italic = false;
    bool shadow = true;    // a soft dark copy under the text, for light backgrounds
    Anchor anchor = Anchor::BottomRight;
    double margin = 2.0;   // distance to the edges, percent of the shorter side
};

inline constexpr double MinimumSize = 0.5;
inline constexpr double MaximumSize = 20.0;
inline constexpr double MaximumMargin = 20.0;
inline constexpr int MinimumOpacity = 5;
inline constexpr qsizetype MaximumTextLength = 200;

// What a photo's recipe says about its signature. Automatic: the one chosen for every export,
// if the user asked for one. Applied: this style. Removed: none, even when exports are signed.
enum class State { Automatic, Applied, Removed };

struct Mark
{
    State state = State::Automatic;
    Style style;   // meaningful when Applied
};

// Brings every value within its range; the text and the name lose their line breaks.
void bound(Style &style);
bool drawable(const Style &style);
bool operator==(const Style &left, const Style &right);
inline bool operator!=(const Style &left, const Style &right) { return !(left == right); }
bool operator==(const Mark &left, const Mark &right);

// The style written on an export of a photo with this mark, nothing when none is.
std::optional<Style> effective(const Mark &mark, const std::optional<Style> &automatic);

// The font size and margin in pixels for an image of this size.
double pixelSize(const Style &style, const QSize &image);
double pixelMargin(const Style &style, const QSize &image);
// The rectangle the text is aligned in, and the Qt alignment flags of the anchor.
QRectF frame(const Style &style, const QSize &image);
int alignment(Anchor anchor);

// Draws the signature on an image that QPainter can paint (RGB888, RGBA64...).
void draw(QImage &image, const Style &style);

// The style as QML and the signature library store it: name, text, font, size, color (#rrggbb),
// opacity, bold, italic, shadow, anchor (0 to 8, top left to bottom right), margin.
QVariantMap toVariant(const Style &style);
Style fromVariant(const QVariantMap &values);

// The mark in a recipe: absent while Automatic, so that a recipe without signature reads as it
// always did.
std::optional<QCborMap> encode(const Mark &mark);
Mark decode(const QCborMap &map);

} // namespace PhotoSignature

#endif // IPR_CORE_PHOTOSIGNATURE_H
