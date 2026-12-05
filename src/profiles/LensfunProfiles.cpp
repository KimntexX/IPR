#include "LensfunProfiles.h"

#include "LensfunCalibration.h"
#include "LensfunDatabase.h"
#include "Parallel.h"
#include "Pixels.h"
#include "UserMessage.h"
#include "Warp.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QHash>
#include <QMutex>
#include <QRegularExpression>
#include <QSaveFile>
#include <QXmlStreamReader>
#include <QXmlStreamWriter>

#include <algorithm>
#include <cmath>
#include <optional>
#include <vector>

namespace LensfunProfiles {
namespace {

using namespace LensfunCalibration;

const QString Suffix = QStringLiteral(".lensfun");
constexpr qint64 LargestProfile = 4 * 1024 * 1024;
constexpr double FullFrameDiagonal = 43.26661530556787;   // mm

QByteArray readFile(const QString &path, qint64 largest)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) && file.size() <= largest ? file.readAll() : QByteArray();
}

// Copies the index-th lens of a file, as it is.
bool copyLens(const QByteArray &bytes, int index, QXmlStreamWriter &writer)
{
    QXmlStreamReader xml(bytes);
    if (!xml.readNextStartElement())
        return false;
    int seen = 0;
    while (xml.readNextStartElement()) {
        if (xml.name() != u"lens" || seen++ != index) {
            xml.skipCurrentElement();
            continue;
        }
        writer.writeCurrentToken(xml);
        for (int depth = 1; depth > 0 && !xml.hasError();) {
            const auto token = xml.readNext();
            depth += token == QXmlStreamReader::StartElement ? 1 : token == QXmlStreamReader::EndElement ? -1 : 0;
            if (token != QXmlStreamReader::Invalid)
                writer.writeCurrentToken(xml);
        }
        return !xml.hasError();
    }
    return false;
}

// One camera and the entries of one lens, in Lensfun's own format.
QByteArray extract(const Database &database, const Match &found, const QDir &folder, const QStringList &files)
{
    QByteArray bytes;
    QXmlStreamWriter writer(&bytes);
    writer.writeStartDocument();
    const LensfunDatabase::Release &release = LensfunDatabase::release();
    writer.writeComment(QStringLiteral(" %1. %2, %3 ").arg(release.credit, release.licence, release.licenceUrl));
    writer.writeStartElement(QStringLiteral("lensdatabase"));
    writer.writeAttribute(QStringLiteral("version"), QStringLiteral("2"));
    if (!found.lenses.front()->mounts.contains(found.camera->mount)) {
        // On an adapter: what lets this lens stand on this camera.
        writer.writeStartElement(QStringLiteral("mount"));
        writer.writeTextElement(QStringLiteral("name"), found.camera->mount);
        QStringList compatible(database.compatibleMounts.value(found.camera->mount).values());
        compatible.sort();
        for (const QString &mount : std::as_const(compatible))
            writer.writeTextElement(QStringLiteral("compat"), mount);
        writer.writeEndElement();
    }
    writer.writeStartElement(QStringLiteral("camera"));
    writer.writeTextElement(QStringLiteral("maker"), found.camera->maker);
    for (const QString &name : found.camera->names)
        writer.writeTextElement(QStringLiteral("model"), name);
    writer.writeTextElement(QStringLiteral("mount"), found.camera->mount);
    writer.writeTextElement(QStringLiteral("cropfactor"), QString::number(found.camera->crop, 'g', 17));
    writer.writeEndElement();
    for (const Lens *lens : found.lenses)
        if (!copyLens(readFile(folder.filePath(files[lens->file]), LensfunDatabase::LargestFile), lens->index, writer))
            return {};
    writer.writeEndElement();
    writer.writeEndDocument();
    return bytes;
}

// "Lensfun - EOS R6 Mark III - Sigma 70-200mm (1f2e3d4c).lensfun": shown as the photo's lens
// profile; the digest keeps two versions of it apart.
QString fileNameOf(const Match &found, const QByteArray &contents)
{
    static const QRegularExpression refused(QStringLiteral("[^\\p{L}\\p{N} .,()+-]+"));
    QString name = QStringLiteral("Lensfun - %1 - %2").arg(found.camera->names.first(), found.lenses.front()->names.first());
    name.replace(refused, QStringLiteral(" "));
    const QString digest = QString::fromLatin1(QCryptographicHash::hash(contents, QCryptographicHash::Sha256).toHex().first(8));
    return QStringLiteral("%1 (%2)").arg(name.simplified().left(120).trimmed(), digest) + Suffix;
}

// Empty for a lens the database does not know; nothing when it could not be read or written, which another
// try may do.
std::optional<QString> writeProfile(const QDir &databaseFolder, const QString &cameraMake, const QString &cameraModel,
                     const QString &lensMake, const QString &lensModel)
{
    Database database;
    const QStringList files = databaseFolder.entryList({QStringLiteral("*.xml")}, QDir::Files, QDir::Name);
    for (int i = 0; i < files.size(); ++i)
        read(readFile(databaseFolder.filePath(files[i]), LensfunDatabase::LargestFile), i, database);
    const Match found = match(database, cameraMake, cameraModel, lensMake, lensModel);
    if (const Lens lens = combined(found.lenses); !found || !lens.rectilinear || lens.groups.empty())
        return QString();
    const QByteArray contents = extract(database, found, databaseFolder, files);
    const QDir folder(LensfunDatabase::profileFolder());
    if (contents.isEmpty() || !QDir().mkpath(folder.path()))
        return {};
    const QString path = folder.filePath(fileNameOf(found, contents));
    if (readFile(path, LargestProfile) == contents)
        return path;
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly) || file.write(contents) != contents.size() || !file.commit())
        return {};
    return path;
}

bool load(const QString &path, Database &database)
{
    return read(readFile(path, LargestProfile), 0, database) && database.cameras.size() == 1 && !database.lenses.empty();
}

// The enlargement that shows as much of the photo as there is without an empty pixel: the corrected
// image's border is read within the photo. Below 1 when the correction leaves room around it.
double fillingZoom(const Optics &optics, int width, int height)
{
    const double cx = optics.centreX(), cy = optics.centreY();
    constexpr double Rounding = 1e-6;   // a border read on the last pixel is inside
    const auto inside = [&](double zoom) {
        const auto reads = [&](double x, double y) {
            const double dx = (x - cx) / zoom, dy = (y - cy) / zoom, radius = std::hypot(dx, dy);
            const double ratio = radius > 0.0 ? optics.source(radius) / radius : 1.0;
            const double px = cx + dx * ratio, py = cy + dy * ratio;
            return px >= -Rounding && py >= -Rounding && px <= width - 1.0 + Rounding && py <= height - 1.0 + Rounding;
        };
        for (int x = 0; x < width; ++x)
            if (!reads(x, 0) || !reads(x, height - 1)) return false;
        for (int y = 0; y < height; ++y)
            if (!reads(0, y) || !reads(width - 1, y)) return false;
        return true;
    };
    double low = 0.5, high = 2.0;
    if (!inside(high)) return high;   // beyond any lens: the edges stay replicated
    for (int step = 0; step < 40; ++step) {
        const double middle = 0.5 * (low + high);
        (inside(middle) ? high : low) = middle;
    }
    return high;
}

} // namespace

QString profileFor(const QString &cameraMake, const QString &cameraModel,
                   const QString &lensMake, const QString &lensModel)
{
    const QString folder = LensfunDatabase::installed();
    if (folder.isEmpty() || lensModel.trimmed().isEmpty())
        return {};
    // The database, 5 MB of XML, is read once per lens.
    static QMutex mutex;
    static QHash<QString, QString> known;
    const QString key = QStringList{folder, cameraMake, cameraModel, lensMake, lensModel}.join(QLatin1Char('\n'));
    QMutexLocker locker(&mutex);
    if (const auto found = known.constFind(key); found != known.constEnd() && (found->isEmpty() || QFile::exists(*found)))
        return *found;
    const std::optional<QString> path = writeProfile(QDir(folder), cameraMake, cameraModel, lensMake, lensModel);
    if (path)
        known.insert(key, *path);
    return path.value_or(QString());
}

bool isProfile(const QString &path) { return path.endsWith(Suffix, Qt::CaseInsensitive); }

bool matchesLens(const QString &path, const QString &cameraMake, const QString &cameraModel,
                 const QString &lensMake, const QString &lensModel)
{
    Database database;
    return load(path, database) && match(database, cameraMake, cameraModel, lensMake, lensModel);
}

bool apply(const QString &path, ipr::Image &linearRgb, const CameraProfileEngine::CaptureSettings &capture,
           QString *error, const CameraProfileEngine::LcpRenderOptions &options,
           CameraProfileEngine::LcpApplied *applied)
{
    if (applied) *applied = {};
    Database database;
    if (linearRgb.empty() || linearRgb.depth() != ipr::Depth::F32 || linearRgb.channels() != 3 || !load(path, database)) {
        if (error)
            *error = UserMessage::logged(QCoreApplication::translate("CameraProfileEngine", "IPR ne peut pas utiliser ce profil d’objectif. Vérifiez qu’il correspond à l’objectif de la photo."), "Lensfun profile unreadable, or image not RGB float.");
        return false;
    }
    const int width = linearRgb.width(), height = linearRgb.height();
    std::vector<const Lens *> entries;
    for (const Lens &lens : database.lenses)
        entries.push_back(&lens);
    // The part of the sensor the photo was taken with: a full-frame camera in its crop mode has another
    // factor than its own. Near it, its own is kept, as Lensfun measured it.
    Camera camera = database.cameras.front();
    if (capture.sensorWidthMm > 0.0) {
        const double used = FullFrameDiagonal / (capture.sensorWidthMm * std::hypot(1.0, double(std::min(width, height)) / std::max(width, height)));
        if (std::abs(used / camera.crop - 1.0) > 0.05)
            camera.crop = used;
    }
    const Optics optics(combined(entries), camera,
                        {capture.focalLengthMm, capture.aperture, capture.focusDistanceM}, {width, height});
    const bool geometry = options.lensCorrection && optics.distortion();
    const bool vignetting = options.lensCorrection && optics.vignetting();
    const bool fringes = options.chromaticAberration && optics.fringes();
    const double zoom = geometry ? fillingZoom(optics, width, height) : 1.0;
    const double cx = optics.centreX(), cy = optics.centreY();
    const auto sourceRadius = [&](double radius) { return geometry ? optics.source(radius / zoom) : radius; };

    // Each colour is read once, straight from the photo; red (0) and blue (1) at their own radius.
    const auto read = [&](const ipr::Image &image, int fringe) {
        ipr::Image mapX = ipr::Image::create({width, height}, ipr::Depth::F32, 1);
        ipr::Image mapY = ipr::Image::create({width, height}, ipr::Depth::F32, 1);
        ipr::parallelRows(height, [&](int first, int last) {
            for (int y = first; y < last; ++y) {
                float *mx = mapX.mutableRow<float>(y);
                float *my = mapY.mutableRow<float>(y);
                for (int x = 0; x < width; ++x) {
                    const double dx = x - cx, dy = y - cy, radius = std::sqrt(dx * dx + dy * dy);
                    const double green = sourceRadius(radius);
                    const double ratio = radius > 0.0 ? (fringe < 0 ? green : optics.fringe(green, fringe)) / radius : 1.0;
                    mx[x] = float(cx + dx * ratio);
                    my[x] = float(cy + dy * ratio);
                }
            }
        });
        return ipr::remapped(image, mapX, mapY, ipr::Resampling::Linear, ipr::Outside::LastPixel);
    };
    if (fringes) {
        std::vector<ipr::Image> channels = ipr::splitChannels(linearRgb);
        channels[0] = read(channels[0], 0);
        if (geometry) channels[1] = read(channels[1], -1);
        channels[2] = read(channels[2], 1);
        linearRgb = ipr::merged(channels);
    } else if (geometry) {
        linearRgb = read(linearRgb, -1);
    }
    if (vignetting) {
        if (linearRgb.frozen())   // shared pixels are copied, never written
            linearRgb = linearRgb.clone();
        ipr::parallelRows(height, [&](int first, int last) {
            for (int y = first; y < last; ++y) {
                ipr::Vec3f *row = linearRgb.mutableRow<ipr::Vec3f>(y);
                for (int x = 0; x < width; ++x) {
                    const double dx = x - cx, dy = y - cy;
                    const double light = optics.transmission(sourceRadius(std::sqrt(dx * dx + dy * dy)));
                    row[x] *= float(light > 1e-6 ? std::clamp(1.0 / light, 0.25, 4.0) : 4.0);
                }
            }
        });
    }
    if (applied) {
        applied->geometry = geometry;
        applied->zoom = zoom;
        applied->vignetting = vignetting;
        applied->chromaticAberration = fringes;
    }
    return true;
}

} // namespace LensfunProfiles
