#include "PhotoSignature.h"

#include <QFont>
#include <QPainter>

#include <algorithm>
#include <cmath>

namespace PhotoSignature {
namespace {

constexpr Anchor Anchors[] = {Anchor::TopLeft, Anchor::Top, Anchor::TopRight, Anchor::Left, Anchor::Center,
                              Anchor::Right, Anchor::BottomLeft, Anchor::Bottom, Anchor::BottomRight};

Anchor anchorFrom(int index)
{
    return Anchors[std::clamp(index, 0, 8)];
}

double finiteOr(double value, double fallback)
{
    return std::isfinite(value) ? value : fallback;
}

double shorterSide(const QSize &image)
{
    return std::max(0, std::min(image.width(), image.height()));
}

QFont fontOf(const Style &style, const QSize &image)
{
    QFont font;
    if (!style.fontFamily.isEmpty())
        font.setFamilies({style.fontFamily});
    font.setPixelSize(std::max(1, int(std::lround(pixelSize(style, image)))));
    font.setBold(style.bold);
    font.setItalic(style.italic);
    return font;
}

const QString StateKey = QStringLiteral("state");
const QString Applied = QStringLiteral("applied");
const QString Removed = QStringLiteral("removed");

} // namespace

void bound(Style &style)
{
    // One line, but spaces kept as typed: a text field edits these values key after key.
    for (QString *text : {&style.text, &style.name}) {
        text->replace(QLatin1Char('\r'), QLatin1Char(' ')).replace(QLatin1Char('\n'), QLatin1Char(' '));
        text->truncate(MaximumTextLength);
    }
    style.fontFamily = style.fontFamily.trimmed();
    style.size = std::clamp(finiteOr(style.size, 3.0), MinimumSize, MaximumSize);
    style.margin = std::clamp(finiteOr(style.margin, 2.0), 0.0, MaximumMargin);
    style.opacity = std::clamp(style.opacity, MinimumOpacity, 100);
    if (!style.color.isValid())
        style.color = QColor(255, 255, 255);
    style.color.setAlpha(255);
}

bool drawable(const Style &style)
{
    return !style.text.trimmed().isEmpty();
}

bool operator==(const Style &left, const Style &right)
{
    return left.name == right.name && left.text == right.text && left.fontFamily == right.fontFamily
        && left.size == right.size && left.color.rgb() == right.color.rgb() && left.opacity == right.opacity
        && left.bold == right.bold && left.italic == right.italic && left.shadow == right.shadow
        && left.anchor == right.anchor && left.margin == right.margin;
}

bool operator==(const Mark &left, const Mark &right)
{
    return left.state == right.state && (left.state != State::Applied || left.style == right.style);
}

std::optional<Style> effective(const Mark &mark, const std::optional<Style> &automatic)
{
    std::optional<Style> style;
    if (mark.state == State::Applied) style = mark.style;
    else if (mark.state == State::Automatic) style = automatic;
    if (style && !drawable(*style)) style.reset();
    return style;
}

double pixelSize(const Style &style, const QSize &image)
{
    return shorterSide(image) * style.size / 100.0;
}

double pixelMargin(const Style &style, const QSize &image)
{
    return shorterSide(image) * style.margin / 100.0;
}

QRectF frame(const Style &style, const QSize &image)
{
    const double margin = pixelMargin(style, image);
    return QRectF(0, 0, image.width(), image.height()).adjusted(margin, margin, -margin, -margin);
}

int alignment(Anchor anchor)
{
    const int index = int(anchor);
    const int column = index % 3;
    const int row = index / 3;
    const int horizontal = column == 0 ? Qt::AlignLeft : column == 1 ? Qt::AlignHCenter : Qt::AlignRight;
    const int vertical = row == 0 ? Qt::AlignTop : row == 1 ? Qt::AlignVCenter : Qt::AlignBottom;
    return horizontal | vertical;
}

void draw(QImage &image, const Style &style)
{
    if (image.isNull() || !drawable(style))
        return;
    QPainter painter(&image);
    if (!painter.isActive())
        return;
    painter.setRenderHints(QPainter::Antialiasing | QPainter::TextAntialiasing);
    painter.setFont(fontOf(style, image.size()));
    const QRectF area = frame(style, image.size());
    const int flags = alignment(style.anchor) | Qt::TextSingleLine;
    const double opacity = style.opacity / 100.0;
    if (style.shadow) {
        const double offset = std::max(1.0, pixelSize(style, image.size()) * 0.06);
        painter.setOpacity(opacity * 0.6);
        painter.setPen(QColor(0, 0, 0));
        painter.drawText(area.translated(offset, offset), flags, style.text);
    }
    painter.setOpacity(opacity);
    painter.setPen(style.color);
    painter.drawText(area, flags, style.text);
}

QVariantMap toVariant(const Style &style)
{
    return {
        {QStringLiteral("name"), style.name},
        {QStringLiteral("text"), style.text},
        {QStringLiteral("font"), style.fontFamily},
        {QStringLiteral("size"), style.size},
        {QStringLiteral("color"), style.color.name(QColor::HexRgb)},
        {QStringLiteral("opacity"), style.opacity},
        {QStringLiteral("bold"), style.bold},
        {QStringLiteral("italic"), style.italic},
        {QStringLiteral("shadow"), style.shadow},
        {QStringLiteral("anchor"), int(style.anchor)},
        {QStringLiteral("margin"), style.margin},
    };
}

Style fromVariant(const QVariantMap &values)
{
    Style style;
    const auto read = [&values](const char *key) { return values.value(QLatin1StringView(key)); };
    style.name = read("name").toString();
    style.text = read("text").toString();
    style.fontFamily = read("font").toString();
    if (read("size").isValid()) style.size = read("size").toDouble();
    if (read("color").isValid()) style.color = QColor::fromString(read("color").toString());
    if (read("opacity").isValid()) style.opacity = read("opacity").toInt();
    if (read("bold").isValid()) style.bold = read("bold").toBool();
    if (read("italic").isValid()) style.italic = read("italic").toBool();
    if (read("shadow").isValid()) style.shadow = read("shadow").toBool();
    if (read("anchor").isValid()) style.anchor = anchorFrom(read("anchor").toInt());
    if (read("margin").isValid()) style.margin = read("margin").toDouble();
    bound(style);
    return style;
}

std::optional<QCborMap> encode(const Mark &mark)
{
    if (mark.state == State::Automatic)
        return std::nullopt;
    if (mark.state == State::Removed)
        return QCborMap{{StateKey, Removed}};
    QCborMap map = QCborMap::fromVariantMap(toVariant(mark.style));
    map.insert(StateKey, Applied);
    return map;
}

Mark decode(const QCborMap &map)
{
    Mark mark;
    const QString state = map.value(StateKey).toString();
    if (state == Removed) {
        mark.state = State::Removed;
    } else if (state == Applied) {
        mark.state = State::Applied;
        mark.style = fromVariant(map.toVariantMap());
    }
    return mark;
}

} // namespace PhotoSignature
