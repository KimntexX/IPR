#include "CarouselRender.h"

#include "CarouselLayout.h"
#include "ImageExporter.h"
#include "RawSelection.h"
#include "RenderChain.h"
#include "Sidecar.h"
#include "SystemMemory.h"

#include <QColorSpace>
#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QImageWriter>
#include <QPainter>
#include <QRegularExpression>
#include <QScopeGuard>
#include <QTransform>

#include <algorithm>
#include <cmath>

namespace CarouselRender {

namespace {

QString tr(const char *text)
{
    return QCoreApplication::translate("CarouselRender", text);
}

bool stopped(const std::function<bool()> &cancelled)
{
    return cancelled && cancelled();
}

// The background photo repeated along the strip, each copy covering its span of pages (a
// landscape photo several pages, a portrait one page), blurred by drawing it small then
// enlarged, and dimmed toward black.
void drawBackground(QPainter &painter, const QImage &photo, CarouselProject::Format format, const QSize &strip,
                    double blur, double dim)
{
    const QSize page = CarouselLayout::pageSize(format);
    const QSize tile(CarouselLayout::backgroundSpan(format, QSizeF(photo.size())) * page.width(), page.height());
    const QRectF source = CarouselLayout::sourceRect(QSizeF(tile), QSizeF(photo.size()), QPointF(0.5, 0.5), 1.0);
    if (source.isEmpty())
        return;
    const double radius = std::clamp(blur, 0.0, 1.0) * 0.08 * page.height();
    const double factor = radius < 1.0 ? 1.0 : std::max(1.0, radius / 2.0);
    const QSize drawn(std::max(1, int(std::lround(tile.width() / factor))),
                      std::max(1, int(std::lround(tile.height() / factor))));
    const QImage copy = photo.copy(source.toAlignedRect()).scaled(drawn, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    for (int x = 0; x < strip.width(); x += tile.width())
        painter.drawImage(QRectF(QPointF(x, 0), QSizeF(tile)), copy);
    if (dim > 0)
        painter.fillRect(QRect(QPoint(0, 0), strip), QColor(0, 0, 0, int(std::lround(std::clamp(dim, 0.0, 1.0) * 255))));
}

} // namespace

QImage renderPhoto(const QString &file, const ExportService::Decoder &decode, ImageCacheController *memory,
                   const ImageCacheController::CancelToken &cancel, int maxExtent, QString *error)
{
    auto fail = [error](const QString &message) {
        if (error)
            *error = message;
        return QImage();
    };
    if (!decode || !memory || !cancel)
        return fail(tr("Le rendu des photos n'est pas disponible."));
    if (!QFileInfo::exists(file))
        return fail(tr("Photo introuvable : %1").arg(QDir::toNativeSeparators(file)));
    const auto admission = memory->acquire({}, SystemMemory::estimateDecodePeak(file), false, cancel).takeResult();
    if (!admission.reservation)
        return fail(cancel->load() ? QString() : admission.error);
    const auto release = qScopeGuard([&] { memory->release(admission.reservation); });
    ExportService::Decoded loaded = decode(file, cancel);
    if (cancel->load())
        return fail({});
    if (loaded.image.isNull())
        return fail(loaded.error.isEmpty() ? tr("Le développement de %1 a échoué.").arg(QFileInfo(file).fileName())
                                           : loaded.error);
    ExportService::Settings settings;
    if (std::optional<Sidecar::Document> saved = Sidecar::read(file)) {
        settings = std::move(saved->settings);
        settings.neuralDenoiseApplied = loaded.neuralApplied;
    } else {
        settings.temperature = int(std::lround(loaded.image.referenceWhiteBalanceKelvin.value_or(5200.0)));
    }
    settings.denoiseBeforeProfile = RawSelection::signedDevelopment(file); // as it was decoded

    ColorPipeline::WorkingImage source = std::move(loaded.image);
    double pixelScale = 1.0;
    if (maxExtent > 0 && std::max(source.linearRgba.width(), source.linearRgba.height()) > maxExtent) {
        const int fullWidth = source.linearRgba.width();
        source = RenderChain::editProxy(source, maxExtent);
        pixelScale = fullWidth > 0 ? double(source.linearRgba.width()) / fullWidth : 1.0;
    }
    if (cancel->load())
        return fail({});
    const ColorPipeline::WorkingImage rendered =
        RenderChain::cropped(RenderChain::workingImage(source, settings, pixelScale), settings.geometry);
    if (rendered.isNull())
        return fail(tr("Le rendu de %1 a échoué.").arg(QFileInfo(file).fileName()));
    QString conversion;
    const QImage srgb = ColorPipeline::toSrgb(
        rendered, maxExtent > 0 ? ColorPipeline::OutputFormat::Preview8Bit : ColorPipeline::OutputFormat::HighBitDepth,
        &conversion);
    if (srgb.isNull())
        return fail(conversion);
    QImage result = srgb.convertToFormat(QImage::Format_RGB32);
    result.setColorSpace(QColorSpace(QColorSpace::SRgb));
    return result;
}

QImage composeStrip(const CarouselProject::Project &project, const PhotoSource &photo,
                    const std::function<bool()> &cancelled, QStringList *missing)
{
    const QSize size = CarouselLayout::stripSize(project.format, project.pages);
    QImage strip(size, QImage::Format_RGB32);
    if (strip.isNull())
        return {};
    strip.setColorSpace(QColorSpace(QColorSpace::SRgb));
    strip.fill(project.background.colour.isValid() ? project.background.colour : QColor(Qt::white));
    QPainter painter(&strip);
    painter.setRenderHint(QPainter::SmoothPixmapTransform);
    auto note = [missing](const QString &file) {
        if (missing && !missing->contains(file))
            missing->append(file);
    };
    if (!project.background.image.isEmpty()) {
        const QImage background = photo ? photo(project.background.image) : QImage();
        if (background.isNull())
            note(project.background.image);
        else
            drawBackground(painter, background, project.format, size, project.background.blur, project.background.dim);
    }
    for (const CarouselProject::Frame &frame : project.frames) {
        if (stopped(cancelled))
            return {};
        QImage image = photo ? photo(frame.photo) : QImage();
        if (image.isNull()) {
            note(frame.photo);
            continue;
        }
        if (frame.quarterTurns % 4)
            image = image.transformed(QTransform().rotate(90.0 * (frame.quarterTurns % 4)));
        const QRect target = CarouselLayout::toPixels(frame.rect, project.format).toRect();
        const QRectF source = CarouselLayout::sourceRect(QSizeF(target.size()), QSizeF(image.size()), frame.focus, frame.zoom);
        if (source.isEmpty() || target.isEmpty())
            continue;
        // Scaled by Qt's area filter first: QPainter alone only interpolates, which aliases a
        // full-resolution photo reduced to a page.
        const QImage part = image.copy(source.toAlignedRect().intersected(image.rect()))
                                .scaled(target.size(), Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
        image = QImage();
        painter.drawImage(target.topLeft(), part);
    }
    painter.end();
    return stopped(cancelled) ? QImage() : strip;
}

std::vector<QImage> cutPages(const QImage &strip, CarouselProject::Format format, int pages)
{
    std::vector<QImage> result;
    if (strip.size() != CarouselLayout::stripSize(format, pages))
        return result;
    for (int page = 0; page < pages; ++page)
        result.push_back(strip.copy(CarouselLayout::pageRect(format, page)));
    return result;
}

QString pageFileName(const QString &base, int page)
{
    return QStringLiteral("%1_%2.jpg").arg(base).arg(page + 1, 2, 10, QLatin1Char('0'));
}

QString freeBaseName(const QString &folder, const QString &name, int pages)
{
    static const QRegularExpression forbidden(QStringLiteral(R"([\\/:*?"<>|\x00-\x1f])"));
    QString base = name.trimmed();
    base.replace(forbidden, QStringLiteral("-"));
    if (base.isEmpty())
        base = QStringLiteral("carrousel");
    const QDir directory(folder);
    for (int attempt = 1;; ++attempt) {
        const QString candidate = attempt == 1 ? base : QStringLiteral("%1-%2").arg(base).arg(attempt);
        bool free = true;
        for (int page = 0; page < pages && free; ++page)
            free = !QFileInfo::exists(directory.filePath(pageFileName(candidate, page)));
        if (free)
            return candidate;
    }
}

QStringList writePages(const std::vector<QImage> &pages, const QString &folder, const QString &base, int quality,
                       QString *error)
{
    QStringList written;
    const QDir directory(folder);
    for (int page = 0; page < int(pages.size()); ++page) {
        QImage image = pages[size_t(page)].convertToFormat(QImage::Format_RGB888);
        image.setColorSpace(QColorSpace(QColorSpace::SRgb));
        const QString target = directory.filePath(pageFileName(base, page));
        const ImageExporter::Result result = ImageExporter::publishEncoded(
            target, QStringLiteral("JPEG"), [&image, quality](const QString &staged, QString *encodeError) {
                QImageWriter writer(staged, "jpeg");
                writer.setQuality(std::clamp(quality, 1, 100));
                if (writer.write(image))
                    return true;
                if (encodeError)
                    *encodeError = writer.errorString();
                return false;
            });
        if (!result.success) {
            if (error)
                *error = result.message;
            return written;
        }
        written.append(result.path);
    }
    return written;
}

} // namespace CarouselRender
