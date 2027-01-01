#include "DetailView.h"

#include "DisplayColor.h"
#include "RecipeCodec.h"
#include "imageprovider.h"

#include <QCborValue>
#include <QCryptographicHash>

#include <algorithm>
#include <cmath>
#include <optional>
#include <utility>

DetailView::DetailView(Host &host, ImageProvider &provider, Tasks::TaskRunner &tasks,
                       std::shared_ptr<ImageCacheController> cache, QObject *parent)
    : QObject(parent), m_host(host), m_provider(provider), m_tasks(tasks), m_cache(std::move(cache))
{
    m_delay.setSingleShot(true);
    m_delay.setInterval(350);
    connect(&m_delay, &QTimer::timeout, this, &DetailView::startRender);
    connect(&m_watcher, &QFutureWatcher<RenderChain::Preview>::finished, this, &DetailView::rendered);
    connect(&m_tileWatcher, &QFutureWatcher<RenderJobs::Tile>::finished, this, &DetailView::tileRendered);
}

QByteArray DetailView::displayIdentity() const
{
    const auto display = m_host.display();
    return display ? display->identity() : QByteArray();
}

QByteArray DetailView::key() const
{
    return m_host.sourceIdentity() + '|' + displayIdentity() + '|' +
        QCborValue(RecipeCodec::encodeRecipe(m_host.shownRecipe(), {})).toCbor();
}

bool DetailView::showable() const
{
    return m_wanted && m_host.detailVisible();
}

bool DetailView::tiled() const
{
    return !m_host.fullResolution().isNull() && !m_host.fullResolutionIsProxy() &&
        RenderChain::rendersByRegion(m_host.shownRecipe());
}

bool DetailView::originalTiled() const
{
    return m_originalWanted && m_host.originalComparable() && !m_host.fullResolution().isNull() &&
        !m_host.fullResolutionIsProxy();
}

// The original's tiles change with the photo and its framing only, never with a slider.
QByteArray DetailView::originalKey() const
{
    EditRecipe::Settings framing;
    framing.geometry = m_host.shownRecipe().geometry;
    return QCryptographicHash::hash(m_host.sourceIdentity() + '|' + displayIdentity() + '|' +
                                        QCborValue(RecipeCodec::encodeRecipe(framing, {})).toCbor(),
                                    QCryptographicHash::Sha256);
}

QByteArray DetailView::measuresKey() const
{
    return RenderChain::wholeMeasuresKey(m_host.shownRecipe()) + '|' + m_host.sourceIdentity();
}

QSize DetailView::size() const
{
    const ColorPipeline::WorkingImage &source = m_host.fullResolution();
    if (m_host.fullResolutionIsProxy() || source.isNull())
        return {};
    const ipr::Recti crop = RenderJobs::detailCrop(m_host.shownRecipe().geometry, source.linearRgba.size());
    return {crop.width, crop.height};
}

ipr::Size DetailView::viewSize() const
{
    const QSize detail = size();
    return {detail.width(), detail.height()};
}

ipr::Recti DetailView::viewRect() const
{
    const ipr::Size whole = viewSize();
    return m_view & ipr::Recti(0, 0, whole.width, whole.height);
}

QVariantList DetailView::tiles() const
{
    return RenderJobs::tileList(m_tiles, viewSize(), QStringLiteral("tile"), QStringLiteral("revision=%1").arg(m_tileRevision));
}

QVariantList DetailView::originalTiles() const
{
    return RenderJobs::tileList(m_originalTiles, viewSize(), QStringLiteral("otile"),
                                QStringLiteral("key=%1").arg(QString::fromLatin1(m_originalTileKey.toHex().left(16))));
}

void DetailView::setWanted(bool wanted)
{
    if (wanted == m_wanted)
        return;
    m_wanted = wanted;
    if (wanted)
        refresh();
    else
        drop();
    emit changed();
}

void DetailView::setOriginalWanted(bool wanted)
{
    if (wanted == m_originalWanted)
        return;
    m_originalWanted = wanted;
    if (wanted)
        scheduleTile();
    else
        dropOriginalTiles();
    emit changed();
}

void DetailView::setView(double x, double y, double width, double height, double focusX, double focusY)
{
    if (!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(width) || !std::isfinite(height) ||
        !std::isfinite(focusX) || !std::isfinite(focusY))
        return;
    const double limit = 1e7;
    const auto whole = [&](double v) { return int(std::floor(std::clamp(v, -limit, limit))); };
    const ipr::Recti view(whole(x), whole(y), std::max(0, whole(x + width) - whole(x) + 1),
                          std::max(0, whole(y + height) - whole(y) + 1));
    if (!m_view.empty() && !view.empty())
        m_motion = {(view.x + view.width / 2.0) - (m_view.x + m_view.width / 2.0),
                    (view.y + view.height / 2.0) - (m_view.y + m_view.height / 2.0)};
    m_view = view;
    m_focus = {focusX, focusY};
    releaseFarTiles();
    if (showable() && tiled() && m_tileKey == key() && !m_delay.isActive())
        scheduleTile();
}

void DetailView::refresh()
{
    const bool visible = showable();
    const bool byTiles = visible && tiled();
    const QByteArray current = visible ? key() : QByteArray();
    if (visible && !m_imageKey.isEmpty() && (m_imageKey != current || byTiles)) {
        // Other settings, or tiles now: the former pixels are never shown again, free them now.
        // Hidden only (the crop tool, an overlay), the whole image waits to come back as it was;
        // tiles, quick to render again, are freed.
        m_provider.setDetailImage({});
        m_imageKey.clear();
    }
    if (!m_tileKey.isEmpty() && (m_tileKey != current || !byTiles))
        dropTiles();
    const QString source = visible && !byTiles && !m_imageKey.isEmpty()
        ? QStringLiteral("image://editor/detail?revision=%1").arg(m_revision) : QString();
    if (source != m_source) {
        m_source = source;
        emit changed();
    }
    if (byTiles) {
        // Each tile renders in a few tens of milliseconds: a short rest after a change, none after.
        if (m_tileKey != current) {
            m_tileKey = current;
            m_delay.setInterval(150);
            m_delay.start();
        } else if (!m_delay.isActive()) {
            scheduleTile();
        }
        return;
    }
    m_delay.setInterval(350);
    if (visible && source.isEmpty() && current != m_renderKey && current != m_failedKey)
        m_delay.start();
    else
        m_delay.stop();
    if (!m_delay.isActive())
        scheduleTile();   // the original's tiles, when the comparison shows
}

void DetailView::startRender()
{
    if (tiled()) {
        scheduleTile();
        return;
    }
    // A running render ends in refresh, which asks again when needed.
    if (!showable() || m_watcher.isRunning() || m_host.previewRendering())
        return;
    const QByteArray current = key();
    if (current == m_imageKey || current == m_failedKey)
        return;
    const auto source = std::make_shared<const ColorPipeline::WorkingImage>(ColorPipeline::sharedCopy(m_host.fullResolution()));
    m_renderKey = current;
    m_watcher.setFuture(m_tasks.submit<RenderChain::Preview>(
        QStringLiteral("detail"), Tasks::Priority::Foreground,
        [source, settings = m_host.shownRecipe(), cache = m_cache, display = m_host.display()](Tasks::Context &) {
            return RenderJobs::detail(*source, settings, *cache, display.get());
        }).future);
    emit changed();
}

void DetailView::rendered()
{
    RenderChain::Preview result;
    try { result = Tasks::takeResult(m_watcher.future()); }
    catch (...) { result.error = tr("ressources insuffisantes ou traitement interrompu"); }
    const QByteArray renderKey = std::exchange(m_renderKey, QByteArray());
    const bool current = showable() && renderKey == key();
    if (current && !result.preview.isNull()) {
        m_provider.setDetailImage(result.preview);
        m_imageKey = renderKey;
        ++m_revision;
    } else if (current) {
        m_failedKey = renderKey;
        m_host.reportStatus(tr("Vue pleine résolution indisponible : %1").arg(result.error));
    }
    emit changed();
    refresh();
}

// Publishes a tile and keeps what the next ones reuse, then asks for the next.
void DetailView::tileRendered()
{
    RenderJobs::Tile result;
    try { result = Tasks::takeResult(m_tileWatcher.future()); }
    catch (...) { result.error = tr("ressources insuffisantes ou traitement interrompu"); }
    const QByteArray renderKey = std::exchange(m_tileRenderingKey, QByteArray());
    if (std::exchange(m_tileRenderingOriginal, false)) {
        const bool wanted = showable() && originalTiled() && renderKey == originalKey();
        if (wanted && result.originalFloor) {
            m_originalFloor = std::move(*result.originalFloor);
            m_originalFloorKey = renderKey;
        }
        if (wanted && !result.image.isNull() && m_originalTileKey == renderKey &&
            DetailTiles::kept(m_tileRendering, viewSize(), m_view)) {
            m_provider.setDetailTile(QStringLiteral("otile-%1-%2").arg(m_tileRendering.column).arg(m_tileRendering.row),
                                     result.image);
            m_originalTiles.push_back(m_tileRendering);
            emit tilesChanged();
        }
        emit changed();
        scheduleTile();
        return;
    }
    const bool current = showable() && tiled() && renderKey == key();
    if (current && result.measures) {
        m_wholeMeasures = std::move(*result.measures);
        m_wholeMeasuresKey = renderKey.isEmpty() ? QByteArray() : measuresKey();
    }
    // A tile no longer near the view, of former settings or of a former photo, is dropped.
    if (current && !result.image.isNull() && m_tileKey == renderKey &&
        DetailTiles::kept(m_tileRendering, viewSize(), m_view)) {
        m_provider.setDetailTile(QStringLiteral("tile-%1-%2").arg(m_tileRendering.column).arg(m_tileRendering.row),
                                 result.image);
        m_tiles.push_back(m_tileRendering);
        emit tilesChanged();
    } else if (current && result.image.isNull()) {
        m_tileFailedKey = renderKey;
        m_host.reportStatus(tr("Vue pleine résolution indisponible : %1").arg(result.error));
    }
    emit changed();
    scheduleTile();
}

// The next tile of the view, in the order of DetailTiles: one at a time, each short, so a
// move or a change waits at most one tile; the first after a change also measures the whole.
void DetailView::scheduleTile()
{
    if (!showable() || m_tileWatcher.isRunning() || m_host.previewRendering() || m_watcher.isRunning() ||
        m_delay.isActive())
        return;
    const ipr::Recti visible = viewRect();
    if (visible.empty())
        return;
    const ipr::Size view = viewSize();
    const auto missing = [&](const std::vector<DetailTiles::Tile> &ready) -> std::optional<DetailTiles::Tile> {
        for (const DetailTiles::Tile &tile : DetailTiles::order(view, visible, m_focus, m_motion))
            if (std::find(ready.cbegin(), ready.cend(), tile) == ready.cend())
                return tile;
        return std::nullopt;
    };
    const QByteArray current = key();
    std::optional<DetailTiles::Tile> next;
    if (tiled() && current == m_tileKey && current != m_tileFailedKey)
        next = missing(m_tiles);
    if (!next) {
        if (!originalTiled())
            return;
        const QByteArray framing = originalKey();
        if (m_originalTileKey != framing) {
            dropOriginalTiles();
            m_originalTileKey = framing;
        }
        if (const auto original = missing(m_originalTiles))
            startOriginalTile(*original, framing);
        return;
    }
    // The tile in the canvas: the view is the crop.
    const ColorPipeline::WorkingImage &whole = m_host.fullResolution();
    const ipr::Recti crop = RenderJobs::detailCrop(m_host.shownRecipe().geometry, whole.linearRgba.size());
    const ipr::Recti region = DetailTiles::rectOf(*next, view) + crop.tl();
    std::optional<RenderChain::WholeMeasures> measures;
    if (m_wholeMeasuresKey == measuresKey() && m_wholeMeasures.valid)
        measures = m_wholeMeasures;
    m_tileRendering = *next;
    m_tileRenderingKey = current;
    const auto source = std::make_shared<const ColorPipeline::WorkingImage>(ColorPipeline::sharedCopy(whole));
    m_tileWatcher.setFuture(m_tasks.submit<RenderJobs::Tile>(
        QStringLiteral("detail-tile"), Tasks::Priority::Foreground,
        [source, settings = m_host.shownRecipe(), region, measures, display = m_host.display()](Tasks::Context &) {
            return RenderJobs::tile(*source, settings, region, measures, display.get());
        }).future);
    emit changed();
}

void DetailView::startOriginalTile(const DetailTiles::Tile &tile, const QByteArray &framing)
{
    const ColorPipeline::WorkingImage &whole = m_host.fullResolution();
    const ipr::Recti crop = RenderJobs::detailCrop(m_host.shownRecipe().geometry, whole.linearRgba.size());
    const ipr::Recti region = DetailTiles::rectOf(tile, viewSize()) + crop.tl();
    std::optional<std::vector<float>> floor;
    if (m_originalFloorKey == framing)
        floor = m_originalFloor;
    m_tileRendering = tile;
    m_tileRenderingKey = framing;
    m_tileRenderingOriginal = true;
    const auto source = std::make_shared<const ColorPipeline::WorkingImage>(ColorPipeline::sharedCopy(whole));
    m_tileWatcher.setFuture(m_tasks.submit<RenderJobs::Tile>(
        QStringLiteral("detail-original-tile"), Tasks::Priority::Foreground,
        [source, geometry = m_host.shownRecipe().geometry, region, floor, display = m_host.display()](Tasks::Context &) {
            return RenderJobs::originalTile(*source, geometry, region, floor, display.get());
        }).future);
    emit changed();
}

void DetailView::drop()
{
    m_delay.stop();
    m_provider.setDetailImage({});
    m_imageKey.clear();
    m_failedKey.clear();
    dropTiles();
    dropOriginalTiles();
    m_tileFailedKey.clear();
    m_wholeMeasures = {};
    m_wholeMeasuresKey.clear();
    if (!m_source.isEmpty()) {
        m_source.clear();
        emit changed();
    }
}

void DetailView::dropTiles()
{
    m_tileKey.clear();
    ++m_tileRevision;   // the next settings' tiles never reuse an address the view loaded
    m_provider.clearDetailTiles(QStringLiteral("tile-"));
    if (!m_tiles.empty()) {
        m_tiles.clear();
        emit tilesChanged();
    }
}

void DetailView::dropOriginalTiles()
{
    m_provider.clearDetailTiles(QStringLiteral("otile-"));
    if (!m_originalTiles.empty()) {
        m_originalTiles.clear();
        emit tilesChanged();
    }
}

// Behind a move: the tiles beyond the visible part and its ring are freed.
void DetailView::releaseFarTiles()
{
    const ipr::Size view = viewSize();
    const auto far = [&](const DetailTiles::Tile &tile) { return !DetailTiles::kept(tile, view, m_view); };
    bool changedTiles = false;
    for (const DetailTiles::Tile &tile : m_originalTiles)
        if (far(tile)) {
            m_provider.setDetailTile(QStringLiteral("otile-%1-%2").arg(tile.column).arg(tile.row), {});
            changedTiles = true;
        }
    m_originalTiles.erase(std::remove_if(m_originalTiles.begin(), m_originalTiles.end(), far), m_originalTiles.end());
    for (const DetailTiles::Tile &tile : m_tiles)
        if (far(tile)) {
            m_provider.setDetailTile(QStringLiteral("tile-%1-%2").arg(tile.column).arg(tile.row), {});
            changedTiles = true;
        }
    if (!changedTiles)
        return;
    m_tiles.erase(std::remove_if(m_tiles.begin(), m_tiles.end(), far), m_tiles.end());
    emit tilesChanged();
}
