#ifndef IPR_EDITOR_DETAILVIEW_H
#define IPR_EDITOR_DETAILVIEW_H

#include "ColorPipeline.h"
#include "DetailTiles.h"
#include "EditRecipe.h"
#include "ImageCacheController.h"
#include "RenderChain.h"
#include "RenderJobs.h"
#include "TaskRunner.h"

#include <QByteArray>
#include <QFutureWatcher>
#include <QObject>
#include <QSize>
#include <QString>
#include <QTimer>
#include <QVariantList>

#include <memory>
#include <vector>

class ImageProvider;

// The full-resolution view of the zoom (palier E8 of plan-imageeditor-orchestrateur): asked for by
// the view, rendered once the settings rest, as a whole image or, for a recipe that renders by
// region, as tiles of the visible part and its ring; the original's tiles for the comparison.
// What a former photo or former settings rendered is never shown, and is freed as soon as it is
// stale or no longer wanted. The editor tells it when the preview or the photo changed (refresh).
class DetailView final : public QObject
{
    Q_OBJECT

public:
    // What the detail reaches in the editor.
    class Host
    {
    public:
        virtual ~Host() = default;
        // The photo at full resolution, null without one, and whether it is only a proxy restored from
        // the cache: a proxy has no finer pixels to show.
        virtual const ColorPipeline::WorkingImage &fullResolution() const = 0;
        virtual bool fullResolutionIsProxy() const = 0;
        // The recipe shown, which an adjustment held off can differ from the edited one.
        virtual EditRecipe::Settings shownRecipe() const = 0;
        // The open photo and its decoded source: a detail of another one is stale.
        virtual QByteArray sourceIdentity() const = 0;
        // Nothing hides the detail: a finer image than the preview, no overlay, no tool drawing on the
        // preview, no light preview, no opening under way.
        virtual bool detailVisible() const = 0;
        // The original shows its own pixels (not after the neural stage).
        virtual bool originalComparable() const = 0;
        // The preview renders: the detail waits for it.
        virtual bool previewRendering() const = 0;
        // The monitor the detail is rendered for; null: sRGB.
        virtual std::shared_ptr<const DisplayColor::Profile> display() const = 0;
        virtual void reportStatus(const QString &message) = 0;
    };

    DetailView(Host &host, ImageProvider &provider, Tasks::TaskRunner &tasks,
               std::shared_ptr<ImageCacheController> cache, QObject *parent = nullptr);

    bool wanted() const { return m_wanted; }
    void setWanted(bool wanted);
    // The whole detail image's address, empty when tiles show or nothing does.
    QString imageSource() const { return m_source; }
    bool rendering() const { return m_watcher.isRunning() || m_tileWatcher.isRunning(); }
    // The displayed image at full resolution: the crop, or the whole canvas.
    QSize size() const;
    // Each tile {x, y, width, height, source}, in pixels of size().
    QVariantList tiles() const;
    QVariantList originalTiles() const;
    bool originalWanted() const { return m_originalWanted; }
    void setOriginalWanted(bool wanted);
    // The visible part, in pixels of size(), and the point the tiles start from.
    void setView(double x, double y, double width, double height, double focusX, double focusY);

    // The preview, the settings, the photo or what hides the detail changed.
    void refresh();

signals:
    void changed();
    void tilesChanged();

private:
    QByteArray displayIdentity() const;
    QByteArray key() const;
    bool showable() const;
    bool tiled() const;
    bool originalTiled() const;
    QByteArray originalKey() const;
    QByteArray measuresKey() const;
    ipr::Size viewSize() const;
    ipr::Recti viewRect() const;
    void startRender();
    void rendered();
    void tileRendered();
    void scheduleTile();
    void startOriginalTile(const DetailTiles::Tile &tile, const QByteArray &key);
    void drop();
    void dropTiles();
    void dropOriginalTiles();
    void releaseFarTiles();

    Host &m_host;
    ImageProvider &m_provider;
    Tasks::TaskRunner &m_tasks;
    std::shared_ptr<ImageCacheController> m_cache;

    bool m_wanted = false;
    QString m_source;
    QByteArray m_imageKey;    // what the provider's detail image shows
    QByteArray m_renderKey;   // what the running render will show
    QByteArray m_failedKey;   // not retried until the settings or the source change
    int m_revision = 0;
    QTimer m_delay;           // the settings rest before a full-resolution render
    QFutureWatcher<RenderChain::Preview> m_watcher;

    // Tiles: those ready for m_tileKey's settings, the one rendering, the view they serve.
    std::vector<DetailTiles::Tile> m_tiles;
    int m_tileRevision = 0;
    QByteArray m_tileKey;
    QByteArray m_tileFailedKey;
    DetailTiles::Tile m_tileRendering;
    QByteArray m_tileRenderingKey;
    bool m_tileRenderingOriginal = false;
    QFutureWatcher<RenderJobs::Tile> m_tileWatcher;
    bool m_originalWanted = false;
    std::vector<DetailTiles::Tile> m_originalTiles;   // ready for m_originalTileKey's framing
    QByteArray m_originalTileKey;
    std::vector<float> m_originalFloor;               // the whole source's warp floor, for its key
    QByteArray m_originalFloorKey;
    ipr::Recti m_view;                                // visible part, pixels of size(); empty: not told yet
    ipr::Point2d m_focus;
    ipr::Point2d m_motion;
    RenderChain::WholeMeasures m_wholeMeasures;
    QByteArray m_wholeMeasuresKey;
};

#endif // IPR_EDITOR_DETAILVIEW_H
