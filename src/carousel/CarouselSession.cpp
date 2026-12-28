#include "CarouselSession.h"

#include "CarouselLayout.h"
#include "CarouselRender.h"
#include "ImageCacheController.h"
#include "Sidecar.h"
#include "RawDecoder.h"
#include "StorageLocation.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFileInfo>
#include <QImage>
#include <QImageReader>
#include <QTransform>
#include <QVariantMap>

#include <algorithm>
#include <cmath>

namespace {

using CarouselProject::Frame;
using CarouselProject::Project;

QString localPath(const QUrl &url)
{
    if (url.isLocalFile())
        return QDir::cleanPath(url.toLocalFile());
    const QString text = url.toString();
    return url.scheme().isEmpty() && !text.isEmpty() ? QDir::cleanPath(text) : QString();
}

QStringList localPaths(const QStringList &urls)
{
    QStringList paths;
    for (const QString &url : urls) {
        const QString path = localPath(QUrl(url));
        if (!path.isEmpty())
            paths.append(path);
    }
    return paths;
}

QDateTime recipeTime(const QString &photo)
{
    return QFileInfo(Sidecar::path(photo)).lastModified();
}

QString thumbnailUrl(const QString &photo)
{
    return QStringLiteral("image://thumbnail/") + QString::fromLatin1(QUrl::toPercentEncoding(photo));
}

bool sameRect(const QRectF &a, const QRectF &b)
{
    constexpr double tolerance = 1e-9;
    return std::abs(a.x() - b.x()) < tolerance && std::abs(a.y() - b.y()) < tolerance
           && std::abs(a.width() - b.width()) < tolerance && std::abs(a.height() - b.height()) < tolerance;
}

// A quick ratio for the first draft, before the preview is rendered: the embedded thumbnail,
// turned and cropped as the recipe says.
double estimatedRatio(const QString &photo)
{
    if (StorageLocation::keptOnline(photo))
        return 0;
    QSize size;
    if (RawDecoder::supportedExtensions().contains(QFileInfo(photo).suffix().toLower())) {
        size = RawDecoder::decodeEmbeddedThumbnail(photo, QSize(160, 160)).size();
    } else {
        QImageReader reader(photo);
        size = reader.size();
        if (reader.transformation() & QImageIOHandler::TransformationRotate90)
            size.transpose();
    }
    if (size.isEmpty())
        return 0;
    double ratio = double(size.width()) / size.height();
    if (const std::optional<Sidecar::Document> saved = Sidecar::read(photo)) {
        const Geometry::Settings &geometry = saved->settings.geometry;
        if (geometry.quarterTurns % 2)
            ratio = 1.0 / ratio;
        if (geometry.cropWidth > 0 && geometry.cropHeight > 0)
            ratio *= geometry.cropWidth / geometry.cropHeight;
    }
    return ratio;
}

} // namespace

CarouselSession::CarouselSession(DecoderSource decoders, std::shared_ptr<ImageCacheController> memory, QObject *parent)
    : QObject(parent)
    , m_decoders(std::move(decoders))
    , m_memory(std::move(memory))
{
    connect(&m_previewWatcher, &QFutureWatcher<PreviewResult>::finished, this, &CarouselSession::previewFinished);
    connect(&m_exportWatcher, &QFutureWatcher<ExportResult>::finished, this, &CarouselSession::exportFinished);
    connect(&m_exportWatcher, &QFutureWatcher<ExportResult>::progressValueChanged, this, [this](int done) {
        const int total = m_exportWatcher.progressMaximum();
        m_exportProgress = total > 0 ? double(done) / total : 0.0;
        emit exportChanged();
    });
}

CarouselSession::~CarouselSession()
{
    if (m_previewCancel)
        m_previewCancel->store(true);
    if (m_exportCancel)
        m_exportCancel->store(true);
    m_tasks.shutdown();
}

QVariantList CarouselSession::formats() const
{
    QVariantList list;
    for (const CarouselProject::FormatSpec &format : CarouselProject::formats()) {
        QString label;
        switch (format.format) {
        case CarouselProject::Format::FullScreen: label = tr("Plein écran 9:16 (TikTok)"); break;
        case CarouselProject::Format::Portrait: label = tr("Portrait 4:5 (Instagram)"); break;
        case CarouselProject::Format::Tall: label = tr("Portrait 3:4 (application Instagram)"); break;
        case CarouselProject::Format::Square: label = tr("Carré 1:1"); break;
        case CarouselProject::Format::Landscape: label = tr("Paysage 1,91:1 (Instagram)"); break;
        }
        list.append(QVariantMap{{QStringLiteral("key"), QLatin1String(format.key)},
                                {QStringLiteral("label"), label},
                                {QStringLiteral("width"), format.width},
                                {QStringLiteral("height"), format.height}});
    }
    return list;
}

QString CarouselSession::format() const
{
    return QLatin1String(CarouselProject::spec(m_project.format).key);
}

int CarouselSession::pageWidth() const
{
    return CarouselLayout::pageSize(m_project.format).width();
}

int CarouselSession::pageHeight() const
{
    return CarouselLayout::pageSize(m_project.format).height();
}

QSizeF CarouselSession::photoSize(const QString &photo, int quarterTurns) const
{
    const auto found = m_previews.constFind(photo);
    if (found == m_previews.cend() || found->size.isEmpty())
        return {};
    return CarouselLayout::turnedSize(QSizeF(found->size), quarterTurns);
}

QString CarouselSession::previewFor(const QString &photo, int quarterTurns) const
{
    const auto found = m_previews.find(photo);
    if (found == m_previews.end() || found->file.isEmpty())
        return {};
    const int turns = ((quarterTurns % 4) + 4) % 4;
    if (turns == 0)
        return found->file;
    if (const auto turned = found->turned.constFind(turns); turned != found->turned.cend())
        return *turned;
    const QImage image(found->file);
    if (image.isNull())
        return {};
    const QString file = QFileInfo(found->file).path() + QLatin1Char('/') + QFileInfo(found->file).completeBaseName()
                         + QStringLiteral("-t%1.jpg").arg(turns);
    if (!image.transformed(QTransform().rotate(90.0 * turns)).save(file, "JPEG", 90))
        return {};
    found->turned.insert(turns, file);
    return file;
}

QVariantList CarouselSession::frames() const
{
    QVariantList list;
    for (int index = 0; index < int(m_project.frames.size()); ++index) {
        const Frame &frame = m_project.frames[size_t(index)];
        const QString preview = previewFor(frame.photo, frame.quarterTurns);
        const QSizeF size = photoSize(frame.photo, frame.quarterTurns);
        QRectF source(0, 0, 1, 1);
        if (!size.isEmpty()) {
            const QSizeF pixels = CarouselLayout::toPixels(frame.rect, m_project.format).size();
            const QRectF shown = CarouselLayout::sourceRect(pixels, size, frame.focus, frame.zoom);
            if (!shown.isEmpty())
                source = QRectF(shown.x() / size.width(), shown.y() / size.height(), shown.width() / size.width(),
                                shown.height() / size.height());
        }
        list.append(QVariantMap{
            {QStringLiteral("index"), index},
            {QStringLiteral("photo"), QUrl::fromLocalFile(frame.photo).toString()},
            {QStringLiteral("name"), QFileInfo(frame.photo).fileName()},
            {QStringLiteral("x"), frame.rect.x()},
            {QStringLiteral("y"), frame.rect.y()},
            {QStringLiteral("width"), frame.rect.width()},
            {QStringLiteral("height"), frame.rect.height()},
            {QStringLiteral("preview"), preview.isEmpty() ? thumbnailUrl(frame.photo) : QUrl::fromLocalFile(preview).toString()},
            {QStringLiteral("ready"), !preview.isEmpty()},
            {QStringLiteral("sourceX"), source.x()},
            {QStringLiteral("sourceY"), source.y()},
            {QStringLiteral("sourceWidth"), source.width()},
            {QStringLiteral("sourceHeight"), source.height()},
            {QStringLiteral("zoom"), frame.zoom},
            {QStringLiteral("quarterTurns"), frame.quarterTurns},
            {QStringLiteral("missing"), !QFileInfo::exists(frame.photo)},
        });
    }
    return list;
}

QString CarouselSession::backgroundName() const
{
    return m_project.background.image.isEmpty() ? QString() : QFileInfo(m_project.background.image).fileName();
}

QUrl CarouselSession::backgroundPreview() const
{
    if (m_project.background.image.isEmpty())
        return {};
    const QString preview = previewFor(m_project.background.image, 0);
    return preview.isEmpty() ? QUrl(thumbnailUrl(m_project.background.image)) : QUrl::fromLocalFile(preview);
}

int CarouselSession::backgroundSpan() const
{
    const QString &image = m_project.background.image;
    if (image.isEmpty())
        return 1;
    QSizeF size = photoSize(image, 0);
    if (size.isEmpty() && m_backgroundRatio > 0)
        size = QSizeF(m_backgroundRatio, 1.0);
    return CarouselLayout::backgroundSpan(m_project.format, size);
}

void CarouselSession::hidePhoto(const QString &url)
{
    if (url.isEmpty() || m_hiddenPhotos.contains(url))
        return;
    m_hiddenPhotos.append(url);
    emit hiddenPhotosChanged();
}

void CarouselSession::showAllPhotos()
{
    if (m_hiddenPhotos.isEmpty())
        return;
    m_hiddenPhotos.clear();
    emit hiddenPhotosChanged();
}

QRectF CarouselSession::gridCrop() const
{
    return QRectF(CarouselLayout::gridCrop(m_project.format));
}

QRectF CarouselSession::safeArea() const
{
    return QRectF(CarouselLayout::safeArea(m_project.format));
}

QString CarouselSession::title() const
{
    const QString name = m_file.isEmpty() ? tr("Nouveau carrousel") : QFileInfo(m_file).completeBaseName();
    return m_modified ? name + QStringLiteral(" *") : name;
}

QString CarouselSession::suggestedName() const
{
    return m_file.isEmpty() ? QStringLiteral("carrousel") : QFileInfo(m_file).completeBaseName();
}

void CarouselSession::setMessage(const QString &message, bool error)
{
    m_message = message;
    m_messageIsError = error;
    emit messageChanged();
}

void CarouselSession::clearMessage()
{
    setMessage({}, false);
}

bool CarouselSession::validFrame(int frame) const
{
    return frame >= 0 && frame < int(m_project.frames.size());
}

void CarouselSession::change(const std::function<void(Project &)> &edit)
{
    m_undo.push_back(m_project);
    if (int(m_undo.size()) > undoDepth)
        m_undo.erase(m_undo.begin());
    m_redo.clear();
    edit(m_project);
    m_modified = true;
    emit projectChanged(); // also undo and redo availability
    emit framesChanged();
    emit fileChanged();
}

void CarouselSession::replaceProject(Project project, const QString &file)
{
    m_project = std::move(project);
    m_undo.clear();
    m_redo.clear();
    m_drafts.clear();
    m_file = file;
    m_modified = false;
    // The photos of the previous carousel are not rendered any more, and its ribbon choices go.
    m_previewQueue.clear();
    m_loadTotal = m_loadDone = 0;
    emit loadingChanged();
    if (!m_hiddenPhotos.isEmpty()) {
        m_hiddenPhotos.clear();
        emit hiddenPhotosChanged();
    }
    m_backgroundRatio = m_project.background.image.isEmpty() ? 0.0 : estimatedRatio(m_project.background.image);
    for (const Frame &frame : m_project.frames)
        requestPreview(frame.photo);
    if (!m_project.background.image.isEmpty())
        requestPreview(m_project.background.image);
    emit projectChanged();
    emit framesChanged();
    emit fileChanged();
}

void CarouselSession::appendPhotos(Project &project, const QStringList &paths)
{
    std::vector<CarouselLayout::DraftPhoto> photos;
    for (const QString &path : paths) {
        const QSizeF known = photoSize(path, 0);
        double ratio = known.isEmpty() ? estimatedRatio(path) : known.width() / known.height();
        photos.push_back({path, ratio > 0 ? QSizeF(ratio * 1000.0, 1000.0) : QSizeF()});
    }
    const size_t before = project.frames.size();
    CarouselLayout::appendDraft(project, photos, draftMargin);
    for (size_t index = before; index < project.frames.size(); ++index) {
        const Frame &frame = project.frames[index];
        const int first = CarouselLayout::anchorPage(frame);
        const int span = std::max(1, int(std::ceil(frame.rect.right() - 1e-6)) - first);
        m_drafts.insert(frame.photo, {frame.rect, first, span});
        requestPreview(frame.photo);
    }
    if (project.frames.size() - before < size_t(paths.size()))
        setMessage(tr("Un carrousel compte au plus %n page(s) : des photos n'ont pas été ajoutées.", nullptr,
                      CarouselProject::maxPages),
                   true);
}

void CarouselSession::refitDrafts(const QString &photo)
{
    const auto record = m_drafts.find(photo);
    if (record == m_drafts.end())
        return;
    const QSizeF size = photoSize(photo, 0);
    if (size.isEmpty())
        return;
    for (Frame &frame : m_project.frames) {
        if (frame.photo != photo || frame.quarterTurns != 0 || !sameRect(frame.rect, record->rect))
            continue;
        frame.rect = CarouselLayout::fittedInPages(m_project.format, record->firstPage, record->span, draftMargin,
                                                   size.width() / size.height());
        record->rect = frame.rect;
        return;
    }
}

void CarouselSession::newCarousel(const QStringList &urls)
{
    Project project;
    project.format = m_project.format;
    replaceProject(project, {});
    const QStringList paths = localPaths(urls);
    if (paths.isEmpty())
        return;
    appendPhotos(m_project, paths);
    m_modified = true;
    emit projectChanged();
    emit framesChanged();
    emit fileChanged();
}

bool CarouselSession::open(const QUrl &file)
{
    const QString path = localPath(file);
    Project project;
    QString error;
    if (!CarouselProject::load(path, &project, &error)) {
        setMessage(error, true);
        return false;
    }
    replaceProject(project, path);
    clearMessage();
    return true;
}

bool CarouselSession::save()
{
    return !m_file.isEmpty() && saveAs(QUrl::fromLocalFile(m_file));
}

bool CarouselSession::saveAs(const QUrl &file)
{
    QString path = localPath(file);
    if (path.isEmpty())
        return false;
    if (QFileInfo(path).suffix().compare(QLatin1String(CarouselProject::fileSuffix), Qt::CaseInsensitive) != 0)
        path += QLatin1Char('.') + QLatin1String(CarouselProject::fileSuffix);
    QString error;
    if (!CarouselProject::save(m_project, path, &error)) {
        setMessage(error, true);
        return false;
    }
    m_file = path;
    m_modified = false;
    emit fileChanged();
    setMessage(tr("Carrousel enregistré."), false);
    return true;
}

void CarouselSession::setFormat(const QString &key)
{
    CarouselProject::Format format;
    if (!CarouselProject::formatFromKey(key, &format) || format == m_project.format)
        return;
    change([format](Project &project) { project.format = format; });
}

void CarouselSession::addPhotos(const QStringList &urls)
{
    const QStringList paths = localPaths(urls);
    if (paths.isEmpty())
        return;
    change([this, &paths](Project &project) { appendPhotos(project, paths); });
}

void CarouselSession::addPhotoAt(const QString &url, int page)
{
    const QString path = localPath(QUrl(url));
    if (path.isEmpty())
        return;
    if (page < 0 || page >= m_project.pages) {
        addPhotos({url});
        return;
    }
    const QSizeF known = photoSize(path, 0);
    const double ratio = known.isEmpty() ? estimatedRatio(path) : known.width() / known.height();
    Frame frame;
    frame.photo = path;
    frame.rect = CarouselLayout::fittedInPages(m_project.format, page, 1, draftMargin, ratio);
    change([&frame](Project &project) { project.frames.push_back(frame); });
    m_drafts.insert(path, {frame.rect, page, 1});
    requestPreview(path);
}

void CarouselSession::insertPage(int at)
{
    if (m_project.pages >= CarouselProject::maxPages) {
        setMessage(tr("Un carrousel compte au plus %n page(s).", nullptr, CarouselProject::maxPages), true);
        return;
    }
    change([at](Project &project) { CarouselLayout::insertPage(project, at); });
}

void CarouselSession::removePage(int page)
{
    if (page < 0 || page >= m_project.pages)
        return;
    change([page](Project &project) { CarouselLayout::removePage(project, page); });
}

void CarouselSession::movePage(int from, int to)
{
    if (from == to || from < 0 || to < 0 || from >= m_project.pages || to >= m_project.pages)
        return;
    change([from, to](Project &project) { CarouselLayout::movePage(project, from, to); });
}

QRectF CarouselSession::snapped(int frame, const QRectF &rect) const
{
    return CarouselLayout::snapped(rect, m_project, frame, draftMargin, snapTolerance);
}

void CarouselSession::setFrameRect(int frame, const QRectF &rect)
{
    constexpr double smallest = 0.02;
    if (!validFrame(frame) || !(rect.width() >= smallest) || !(rect.height() >= smallest)
        || sameRect(rect, m_project.frames[size_t(frame)].rect))
        return;
    change([frame, rect](Project &project) {
        const std::vector<bool> before = CarouselLayout::occupiedPages(project);
        project.frames[size_t(frame)].rect = rect;
        CarouselLayout::removeEmptiedPages(project, before);
    });
}

void CarouselSession::panFrame(int frame, double dx, double dy)
{
    if (!validFrame(frame) || (dx == 0 && dy == 0) || !std::isfinite(dx) || !std::isfinite(dy))
        return;
    const Frame &current = m_project.frames[size_t(frame)];
    const QSizeF size = photoSize(current.photo, current.quarterTurns);
    if (size.isEmpty())
        return;
    const QSizeF pixels = CarouselLayout::toPixels(current.rect, m_project.format).size();
    const QRectF shown = CarouselLayout::sourceRect(pixels, size, current.focus, current.zoom);
    // Dragging the photo to the right shows more of its left side.
    const QRectF moved = shown.translated(-dx * shown.width(), -dy * shown.height());
    const QRectF held = CarouselLayout::sourceRect(pixels, size, CarouselLayout::focusFor(moved, size), current.zoom);
    const QPointF focus = CarouselLayout::focusFor(held, size);
    change([frame, focus](Project &project) { project.frames[size_t(frame)].focus = focus; });
}

void CarouselSession::setFrameZoom(int frame, double zoom)
{
    if (!validFrame(frame) || !std::isfinite(zoom))
        return;
    zoom = std::clamp(zoom, 1.0, 8.0);
    if (std::abs(zoom - m_project.frames[size_t(frame)].zoom) < 1e-6)
        return;
    change([frame, zoom](Project &project) { project.frames[size_t(frame)].zoom = zoom; });
}

void CarouselSession::turnFrame(int frame)
{
    if (!validFrame(frame))
        return;
    change([frame](Project &project) {
        Frame &target = project.frames[size_t(frame)];
        target.quarterTurns = (target.quarterTurns + 1) % 4;
    });
}

void CarouselSession::fitFrame(int frame, bool fill)
{
    if (!validFrame(frame))
        return;
    const Frame &current = m_project.frames[size_t(frame)];
    const int page = std::min(CarouselLayout::anchorPage(current), m_project.pages - 1);
    const QSizeF size = photoSize(current.photo, current.quarterTurns);
    const double ratio = size.isEmpty() ? 0.0 : size.width() / size.height();
    const QRectF rect = fill ? QRectF(page, 0, 1, 1)
                             : CarouselLayout::fittedInPages(m_project.format, page, 1, draftMargin, ratio);
    change([frame, rect](Project &project) {
        Frame &target = project.frames[size_t(frame)];
        target.rect = rect;
        target.zoom = 1.0;
        target.focus = QPointF(0.5, 0.5);
    });
}

void CarouselSession::arrangeFrame(int frame, bool toFront)
{
    if (!validFrame(frame) || m_project.frames.size() < 2)
        return;
    change([frame, toFront](Project &project) {
        const Frame moved = project.frames[size_t(frame)];
        project.frames.erase(project.frames.begin() + frame);
        if (toFront)
            project.frames.push_back(moved);
        else
            project.frames.insert(project.frames.begin(), moved);
    });
}

void CarouselSession::removeFrame(int frame)
{
    if (!validFrame(frame))
        return;
    change([frame](Project &project) { project.frames.erase(project.frames.begin() + frame); });
}

void CarouselSession::setBackgroundColour(const QColor &colour)
{
    if (!colour.isValid() || colour == m_project.background.colour)
        return;
    change([colour](Project &project) { project.background.colour = colour; });
}

void CarouselSession::setBackgroundImage(const QUrl &photo)
{
    const QString path = localPath(photo);
    if (path == m_project.background.image)
        return;
    m_backgroundRatio = path.isEmpty() ? 0.0 : estimatedRatio(path);
    change([path](Project &project) { project.background.image = path; });
    if (!path.isEmpty())
        requestPreview(path);
}

void CarouselSession::setBackgroundBlur(double blur)
{
    blur = std::clamp(std::isfinite(blur) ? blur : 0.0, 0.0, 1.0);
    if (std::abs(blur - m_project.background.blur) < 1e-6)
        return;
    change([blur](Project &project) { project.background.blur = blur; });
}

void CarouselSession::setBackgroundDim(double dim)
{
    dim = std::clamp(std::isfinite(dim) ? dim : 0.0, 0.0, 1.0);
    if (std::abs(dim - m_project.background.dim) < 1e-6)
        return;
    change([dim](Project &project) { project.background.dim = dim; });
}

void CarouselSession::undo()
{
    if (m_undo.empty())
        return;
    m_redo.push_back(m_project);
    m_project = m_undo.back();
    m_undo.pop_back();
    m_modified = true;
    emit projectChanged();
    emit framesChanged();
    emit fileChanged();
}

void CarouselSession::redo()
{
    if (m_redo.empty())
        return;
    m_undo.push_back(m_project);
    m_project = m_redo.back();
    m_redo.pop_back();
    m_modified = true;
    emit projectChanged();
    emit framesChanged();
    emit fileChanged();
}

void CarouselSession::requestPreview(const QString &photo)
{
    if (photo.isEmpty() || photo == m_previewing || m_previewQueue.contains(photo))
        return;
    const auto found = m_previews.constFind(photo);
    if (found != m_previews.cend() && (!found->file.isEmpty() || found->failed) && found->recipe == recipeTime(photo))
        return;
    m_previewQueue.append(photo);
    ++m_loadTotal;
    emit loadingChanged();
    startNextPreview();
}

void CarouselSession::refreshPhotos()
{
    QStringList photos;
    for (const Frame &frame : m_project.frames)
        photos.append(frame.photo);
    if (!m_project.background.image.isEmpty())
        photos.append(m_project.background.image);
    photos.removeDuplicates();
    for (const QString &photo : std::as_const(photos))
        requestPreview(photo);
}

void CarouselSession::startNextPreview()
{
    if (!m_previewing.isEmpty() || m_previewQueue.isEmpty() || !m_scratch.isValid())
        return;
    m_previewing = m_previewQueue.takeFirst();
    m_previewCancel = std::make_shared<std::atomic_bool>(false);
    const auto ticket = m_tasks.submit<PreviewResult>(
        QStringLiteral("carouselPreview"), Tasks::Priority::Background,
        [photo = m_previewing, decoder = m_decoders ? m_decoders() : ExportService::Decoder{}, memory = m_memory, cancel = m_previewCancel](Tasks::Context &) {
            PreviewResult result;
            result.photo = photo;
            result.image = CarouselRender::renderPhoto(photo, decoder, memory.get(), cancel, previewExtent, &result.error);
            return result;
        });
    m_previewWatcher.setFuture(ticket.future);
}

void CarouselSession::previewFinished()
{
    const QString photo = m_previewing;
    m_previewing.clear();
    PreviewResult result;
    if (m_previewWatcher.future().resultCount() > 0)
        result = m_previewWatcher.result();
    if (!photo.isEmpty() && result.photo == photo) {
        Preview preview;
        preview.recipe = recipeTime(photo);
        if (!result.image.isNull()) {
            // A new name at each render, so the window reloads it.
            static int serial = 0;
            const QString hash = QString::fromLatin1(
                QCryptographicHash::hash(photo.toUtf8(), QCryptographicHash::Sha1).toHex().left(16));
            const QString file = QDir(m_scratch.path()).filePath(QStringLiteral("%1-%2.jpg").arg(hash).arg(++serial));
            if (result.image.save(file, "JPEG", 90)) {
                preview.file = file;
                preview.size = result.image.size();
            }
        }
        preview.failed = preview.file.isEmpty();
        m_previews.insert(photo, preview);
        if (!preview.failed)
            refitDrafts(photo);
        else if (!result.error.isEmpty())
            setMessage(result.error, true);
        emit framesChanged();
    }
    if (m_loadTotal > 0) {
        ++m_loadDone;
        if (m_previewQueue.isEmpty())
            m_loadTotal = m_loadDone = 0;
        emit loadingChanged();
    }
    startNextPreview();
}

void CarouselSession::exportPages(const QUrl &folder, const QString &name, int quality)
{
    const QString path = localPath(folder);
    if (path.isEmpty() || !QFileInfo(path).isDir()) {
        setMessage(tr("Choisissez un dossier d'export."), true);
        return;
    }
    startExport(path, CarouselRender::freeBaseName(path, name, m_project.pages), quality, false);
}

void CarouselSession::preparePagesForSending(int quality)
{
    m_sending = std::make_shared<QTemporaryDir>();
    if (!m_sending->isValid()) {
        setMessage(tr("Impossible de créer le dossier d’export temporaire."), true);
        return;
    }
    startExport(m_sending->path(), CarouselRender::freeBaseName(m_sending->path(), suggestedName(), m_project.pages),
                quality, true);
}

void CarouselSession::startExport(const QString &folder, const QString &base, int quality, bool forSending)
{
    if (m_exporting)
        return;
    if (m_project.frames.empty() && m_project.background.image.isEmpty()) {
        setMessage(tr("Ajoutez des photos au carrousel avant de l'exporter."), true);
        return;
    }
    m_exportCancel = std::make_shared<std::atomic_bool>(false);
    m_exporting = true;
    m_exportProgress = 0;
    emit exportChanged();
    setMessage(tr("Export des pages…"), false);
    const auto ticket = m_tasks.submit<ExportResult>(
        QStringLiteral("carouselExport"), Tasks::Priority::Foreground,
        [project = m_project, decoder = m_decoders ? m_decoders() : ExportService::Decoder{}, memory = m_memory, cancel = m_exportCancel, folder, base, quality,
         forSending](Tasks::Context &context) {
            ExportResult result;
            result.forSending = forSending;
            result.folder = folder;
            const int total = int(project.frames.size()) + (project.background.image.isEmpty() ? 0 : 1) + 1;
            int done = 0;
            context.progress(0, total);
            QStringList failures;
            const CarouselRender::PhotoSource source = [&](const QString &photo) {
                QString error;
                QImage image = CarouselRender::renderPhoto(photo, decoder, memory.get(), cancel, 0, &error);
                if (image.isNull() && !error.isEmpty())
                    failures.append(error);
                context.progress(++done, total);
                return image;
            };
            const auto cancelled = [&] { return cancel->load() || context.cancelled(); };
            const QImage strip = CarouselRender::composeStrip(project, source, cancelled, &result.missing);
            if (cancelled()) {
                result.cancelled = true;
                return result;
            }
            if (strip.isNull()) {
                result.error = QCoreApplication::translate("CarouselSession", "Mémoire insuffisante pour composer le carrousel.");
                return result;
            }
            if (!result.missing.isEmpty()) {
                result.error = failures.value(0);
                return result;
            }
            result.written = CarouselRender::writePages(CarouselRender::cutPages(strip, project.format, project.pages),
                                                        folder, base, quality, &result.error);
            context.progress(total, total);
            return result;
        });
    m_exportWatcher.setFuture(ticket.future);
}

void CarouselSession::cancelExport()
{
    if (m_exportCancel)
        m_exportCancel->store(true);
}

void CarouselSession::exportFinished()
{
    ExportResult result;
    if (m_exportWatcher.future().resultCount() > 0)
        result = m_exportWatcher.result();
    m_exporting = false;
    m_exportProgress = 0;
    emit exportChanged();
    if (result.cancelled) {
        setMessage(tr("Export annulé."), false);
        return;
    }
    if (!result.missing.isEmpty()) {
        QStringList names;
        for (const QString &photo : std::as_const(result.missing))
            names.append(QFileInfo(photo).fileName());
        setMessage(tr("Export impossible : %n photo(s) introuvable(s) ou non rendue(s) (%1).", nullptr,
                      int(result.missing.size()))
                       .arg(names.join(QStringLiteral(", "))),
                   true);
        return;
    }
    if (!result.error.isEmpty()) {
        setMessage(result.error, true);
        return;
    }
    if (result.forSending) {
        clearMessage();
        emit readyToSend(result.written);
        return;
    }
    setMessage(tr("%n page(s) exportée(s) dans %1.", nullptr, int(result.written.size()))
                   .arg(QDir::toNativeSeparators(result.folder)),
               false);
}
