#include "CarouselProject.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>

#include <algorithm>
#include <cmath>

namespace CarouselProject {

namespace {

QString tr(const char *text)
{
    return QCoreApplication::translate("CarouselProject", text);
}

void fail(QString *error, const QString &message)
{
    if (error)
        *error = message;
}

double finiteOr(double value, double fallback)
{
    return std::isfinite(value) ? value : fallback;
}

double clamped(double value, double low, double high, double fallback)
{
    return std::clamp(finiteOr(value, fallback), low, high);
}

QJsonObject photoReference(const QString &photo, const QDir &base)
{
    QJsonObject reference;
    reference[QStringLiteral("path")] = QDir::cleanPath(QFileInfo(photo).absoluteFilePath());
    reference[QStringLiteral("relative")] = base.relativeFilePath(photo);
    return reference;
}

// The absolute path when that file still exists, otherwise the one relative to the
// carousel, otherwise the absolute path again (reported missing at render).
QString resolvedPhoto(const QJsonValue &value, const QDir &base)
{
    const QJsonObject reference = value.toObject();
    const QString absolute = reference.value(QStringLiteral("path")).toString();
    const QString relative = reference.value(QStringLiteral("relative")).toString();
    if (!absolute.isEmpty() && QFileInfo::exists(absolute))
        return absolute;
    if (!relative.isEmpty()) {
        const QString candidate = QDir::cleanPath(base.absoluteFilePath(relative));
        if (QFileInfo::exists(candidate))
            return candidate;
    }
    return absolute.isEmpty() && !relative.isEmpty() ? QDir::cleanPath(base.absoluteFilePath(relative)) : absolute;
}

QJsonObject frameToJson(const Frame &frame, const QDir &base)
{
    QJsonObject object;
    object[QStringLiteral("photo")] = photoReference(frame.photo, base);
    object[QStringLiteral("rect")] = QJsonArray{frame.rect.x(), frame.rect.y(), frame.rect.width(), frame.rect.height()};
    object[QStringLiteral("focus")] = QJsonArray{frame.focus.x(), frame.focus.y()};
    object[QStringLiteral("zoom")] = frame.zoom;
    object[QStringLiteral("quarterTurns")] = frame.quarterTurns;
    return object;
}

bool frameFromJson(const QJsonObject &object, const QDir &base, Frame *frame)
{
    const QJsonArray rect = object.value(QStringLiteral("rect")).toArray();
    if (rect.size() != 4)
        return false;
    Frame result;
    result.photo = resolvedPhoto(object.value(QStringLiteral("photo")), base);
    if (result.photo.isEmpty())
        return false;
    const double width = finiteOr(rect.at(2).toDouble(), 0);
    const double height = finiteOr(rect.at(3).toDouble(), 0);
    if (width <= 0 || height <= 0)
        return false;
    result.rect = QRectF(finiteOr(rect.at(0).toDouble(), 0), finiteOr(rect.at(1).toDouble(), 0), width, height);
    const QJsonArray focus = object.value(QStringLiteral("focus")).toArray();
    if (focus.size() == 2)
        result.focus = QPointF(clamped(focus.at(0).toDouble(), 0, 1, 0.5), clamped(focus.at(1).toDouble(), 0, 1, 0.5));
    result.zoom = clamped(object.value(QStringLiteral("zoom")).toDouble(1), 1, 20, 1);
    result.quarterTurns = ((object.value(QStringLiteral("quarterTurns")).toInt() % 4) + 4) % 4;
    *frame = result;
    return true;
}

} // namespace

const std::vector<FormatSpec> &formats()
{
    static const std::vector<FormatSpec> all = {
        {Format::FullScreen, "fullscreen", 1080, 1920},
        {Format::Portrait, "portrait", 1080, 1350},
        {Format::Tall, "tall", 1080, 1440},
        {Format::Square, "square", 1080, 1080},
        {Format::Landscape, "landscape", 1080, 566},
    };
    return all;
}

const FormatSpec &spec(Format format)
{
    for (const FormatSpec &candidate : formats()) {
        if (candidate.format == format)
            return candidate;
    }
    return formats().at(1);
}

bool formatFromKey(const QString &key, Format *format)
{
    for (const FormatSpec &candidate : formats()) {
        if (key == QLatin1String(candidate.key)) {
            if (format)
                *format = candidate.format;
            return true;
        }
    }
    return false;
}

bool save(const Project &project, const QString &path, QString *error)
{
    if (path.isEmpty()) {
        fail(error, tr("Aucun fichier de carrousel n'est indiqué."));
        return false;
    }
    const QDir base = QFileInfo(path).absoluteDir();
    QJsonObject root;
    root[QStringLiteral("type")] = QStringLiteral("ipr-carousel");
    root[QStringLiteral("version")] = fileVersion;
    root[QStringLiteral("format")] = QLatin1String(spec(project.format).key);
    root[QStringLiteral("pages")] = project.pages;
    QJsonObject background;
    background[QStringLiteral("colour")] = project.background.colour.name(QColor::HexRgb);
    if (!project.background.image.isEmpty())
        background[QStringLiteral("image")] = photoReference(project.background.image, base);
    background[QStringLiteral("blur")] = project.background.blur;
    background[QStringLiteral("dim")] = project.background.dim;
    root[QStringLiteral("background")] = background;
    QJsonArray frames;
    for (const Frame &frame : project.frames)
        frames.append(frameToJson(frame, base));
    root[QStringLiteral("frames")] = frames;

    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly)) {
        fail(error, tr("Le carrousel n'a pas pu être enregistré dans %1.").arg(QDir::toNativeSeparators(path)));
        return false;
    }
    const QByteArray bytes = QJsonDocument(root).toJson(QJsonDocument::Indented);
    if (file.write(bytes) != bytes.size() || !file.commit()) {
        fail(error, tr("Le carrousel n'a pas pu être enregistré dans %1.").arg(QDir::toNativeSeparators(path)));
        return false;
    }
    return true;
}

bool load(const QString &path, Project *project, QString *error)
{
    QFile file(path);
    if (!project || !file.open(QIODevice::ReadOnly)) {
        fail(error, tr("Le carrousel %1 n'a pas pu être ouvert.").arg(QDir::toNativeSeparators(path)));
        return false;
    }
    QJsonParseError parse;
    const QJsonDocument document = QJsonDocument::fromJson(file.readAll(), &parse);
    const QJsonObject root = document.object();
    if (parse.error != QJsonParseError::NoError || root.value(QStringLiteral("type")).toString() != QLatin1String("ipr-carousel")) {
        fail(error, tr("Le fichier %1 n'est pas un carrousel d'IPR.").arg(QDir::toNativeSeparators(path)));
        return false;
    }
    if (root.value(QStringLiteral("version")).toInt() > fileVersion) {
        fail(error, tr("Ce carrousel vient d'une version plus récente d'IPR."));
        return false;
    }
    Project result;
    if (!formatFromKey(root.value(QStringLiteral("format")).toString(), &result.format)) {
        fail(error, tr("Le format de ce carrousel est inconnu."));
        return false;
    }
    result.pages = std::clamp(root.value(QStringLiteral("pages")).toInt(1), 1, maxPages);
    const QDir base = QFileInfo(path).absoluteDir();
    const QJsonObject background = root.value(QStringLiteral("background")).toObject();
    const QColor colour(background.value(QStringLiteral("colour")).toString());
    if (colour.isValid())
        result.background.colour = colour;
    if (background.contains(QStringLiteral("image")))
        result.background.image = resolvedPhoto(background.value(QStringLiteral("image")), base);
    result.background.blur = clamped(background.value(QStringLiteral("blur")).toDouble(), 0, 1, 0);
    result.background.dim = clamped(background.value(QStringLiteral("dim")).toDouble(), 0, 1, 0);
    for (const QJsonValue &value : root.value(QStringLiteral("frames")).toArray()) {
        Frame frame;
        if (frameFromJson(value.toObject(), base, &frame))
            result.frames.push_back(frame);
    }
    *project = result;
    return true;
}

} // namespace CarouselProject
