#ifndef IPR_EDITOR_IMAGEEDITOR_H
#define IPR_EDITOR_IMAGEEDITOR_H

#include "ColorPipeline.h"
#include "ImageExporter.h"
#include "ImageImporter.h"
#include "ColorMixer.h"
#include "EditHistory.h"
#include "EditRecipe.h"
#include "ToneCurve.h"
#include "DecodedImageCache.h"
#include "ImageCacheController.h"
#include "MaskRefinement.h"
#include "ObjectSelection.h"
#include "DetailTiles.h"
#include "RenderChain.h"
#include "RenderStageCache.h"
#include "RawDecoder.h"
#include "NeuralCfa.h"
#include "StackSession.h"
#include "TaskRunner.h"

#include <QAbstractListModel>
#include <QColor>
#include <QFileSystemWatcher>
#include <QFutureWatcher>
#include <QHash>
#include <QImage>
#include <QTimer>
#include <QUrl>
#include <QVariantList>
#include <QVariantMap>
#include <QVector>
#include <QSet>
#include <QSize>
#include <QStringList>

#include <array>
#include <atomic>
#include <optional>

class ImageProvider;
class SegmentationService;
class ThumbnailProvider;

class ImageListModel final : public QAbstractListModel
{
    Q_OBJECT

public:
    enum Role
    {
        FileNameRole = Qt::UserRole + 1,
        FileUrlRole
    };
    Q_ENUM(Role)

    explicit ImageListModel(QObject *parent = nullptr);

    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    void setFolder(const QUrl &folder);
    int count() const;
    QStringList localFiles(int first, int last) const;

signals:
    // Images that left the folder outside IPR (deleted, moved or renamed).
    void entriesRemoved(const QStringList &localFiles);

private:
    struct Entry
    {
        QString fileName;
        QUrl fileUrl;
    };
    static QList<Entry> listFolder(const QString &path);
    void refresh();

    QList<Entry> m_entries;
    QString m_folderPath;
    QFileSystemWatcher m_watcher;
    QTimer m_refreshTimer;
};

class ImageEditor final : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QAbstractItemModel *imageModel READ imageModel CONSTANT)
    Q_PROPERTY(QString neuralDenoiseEngine READ neuralDenoiseEngine NOTIFY rawDevelopmentChanged)
    Q_PROPERTY(bool neuralDenoiseAllowed READ neuralDenoiseAllowed NOTIFY rawDevelopmentChanged)
    Q_PROPERTY(bool neuralDenoiseActive READ neuralDenoiseActive NOTIFY rawDevelopmentChanged)
    Q_PROPERTY(int neuralDenoiseStrength READ neuralDenoiseStrength NOTIFY rawDevelopmentChanged)
    Q_PROPERTY(QString neuralDenoiseUnavailableReason READ neuralDenoiseUnavailableReason NOTIFY rawDevelopmentChanged)
    // The photo's camera or ISO has no qualified noise law: the network's is estimated from the photo.
    Q_PROPERTY(bool neuralNoiseLawEstimated READ neuralNoiseLawEstimated NOTIFY rawDevelopmentChanged)
    Q_PROPERTY(QObject *stacking READ stacking CONSTANT)
    Q_PROPERTY(QUrl folder READ folder NOTIFY folderChanged)
    Q_PROPERTY(QString imageSource READ imageSource NOTIFY previewChanged)
    Q_PROPERTY(bool embeddedPreview READ embeddedPreview NOTIFY previewChanged)
    Q_PROPERTY(QString originalImageSource READ originalImageSource NOTIFY previewChanged)
    // Zoomed beyond the preview: the whole image at full resolution, as exported,
    // rendered in the background once the settings rest. Empty while it is not ready.
    Q_PROPERTY(bool detailWanted READ detailWanted WRITE setDetailWanted NOTIFY detailChanged)
    Q_PROPERTY(QString detailImageSource READ detailImageSource NOTIFY detailChanged)
    Q_PROPERTY(bool detailRendering READ detailRendering NOTIFY detailChanged)
    // Full-resolution pixels per preview pixel; 1 when no full resolution can be shown.
    Q_PROPERTY(double detailRatio READ detailRatio NOTIFY previewChanged)
    // When the recipe renders by region (RenderChain::rendersByRegion), the full resolution comes
    // as tiles of the visible part (setDetailView) instead of the whole image: each one
    // {x, y, width, height, source}, in pixels of detailSize, the displayed image at full resolution.
    Q_PROPERTY(QVariantList detailTiles READ detailTiles NOTIFY detailTilesChanged)
    // The before/after comparison or the held original is shown: the original comes as tiles too,
    // same places, rendered after the current ones (it does not depend on the sliders). None while
    // the AI denoising is applied: its original, the development without it, exists only as a proxy.
    Q_PROPERTY(bool detailOriginalWanted READ detailOriginalWanted WRITE setDetailOriginalWanted NOTIFY detailChanged)
    Q_PROPERTY(QVariantList originalDetailTiles READ originalDetailTiles NOTIFY detailTilesChanged)
    Q_PROPERTY(QSize detailSize READ detailSize NOTIFY previewChanged)
    Q_PROPERTY(QString statusMessage READ statusMessage NOTIFY statusMessageChanged)
    Q_PROPERTY(bool hasImage READ hasImage NOTIFY hasImageChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
    Q_PROPERTY(bool geometryPreviewActive READ geometryPreviewActive NOTIFY geometryPreviewChanged)
    Q_PROPERTY(QString imageInfo READ imageInfo NOTIFY imageInfoChanged)
    Q_PROPERTY(QVariantMap imageDetails READ imageDetails NOTIFY imageInfoChanged)
    Q_PROPERTY(int imageRating READ imageRating NOTIFY imageInfoChanged)
    Q_PROPERTY(QString imageColorLabel READ imageColorLabel NOTIFY imageInfoChanged)
    Q_PROPERTY(bool imageFlagged READ imageFlagged NOTIFY imageInfoChanged)
    Q_PROPERTY(QVariantList histogram READ histogram NOTIFY histogramChanged)
    Q_PROPERTY(qulonglong decodedImageCacheBudgetBytes
               READ decodedImageCacheBudgetBytes
               WRITE setDecodedImageCacheBudgetBytes
               NOTIFY decodedImageCacheChanged)
    Q_PROPERTY(qulonglong decodedImageCacheSizeBytes
               READ decodedImageCacheSizeBytes NOTIFY decodedImageCacheChanged)
    Q_PROPERTY(int decodedImageCacheEntryCount
               READ decodedImageCacheEntryCount NOTIFY decodedImageCacheChanged)
    Q_PROPERTY(QVariantMap memoryCacheStatus READ memoryCacheStatus NOTIFY decodedImageCacheChanged)
    Q_PROPERTY(int selectedImageCount READ selectedImageCount NOTIFY selectionChanged)
    Q_PROPERTY(QStringList selectedImageUrls READ selectedImageUrls NOTIFY selectionChanged)
    Q_PROPERTY(bool batchApplying READ batchApplying NOTIFY batchApplyChanged)
    Q_PROPERTY(bool batchExporting READ batchExporting NOTIFY batchExportChanged)
    Q_PROPERTY(int batchExportDone READ batchExportDone NOTIFY batchExportChanged)
    Q_PROPERTY(int batchExportTotal READ batchExportTotal NOTIFY batchExportChanged)
    Q_PROPERTY(bool hasCopiedAdjustments READ hasCopiedAdjustments NOTIFY copiedAdjustmentsChanged)
    // Edit history of the open image (ADR-0021): steps as {changes: changed recipe
    // fields}, the first being the opening state; snapshots as {name, created}.
    Q_PROPERTY(bool canUndo READ canUndo NOTIFY historyChanged)
    Q_PROPERTY(bool canRedo READ canRedo NOTIFY historyChanged)
    Q_PROPERTY(QVariantList historySteps READ historySteps NOTIFY historyChanged)
    Q_PROPERTY(int historyPosition READ historyPosition NOTIFY historyChanged)
    Q_PROPERTY(QVariantList snapshots READ snapshots NOTIFY historyChanged)
    // Point colour: the picked points in picking order, each {colour (sRGB swatch of
    // its source), hue, saturation, luminance, variance, range}.
    Q_PROPERTY(QVariantMap geometry READ geometry NOTIFY geometryChanged)
    Q_PROPERTY(QVariantList localMasks READ localMasks NOTIFY localMasksChanged)
    // The zone of one mask in the preview (-1: none); never saved nor exported.
    Q_PROPERTY(int localMaskOverlay READ localMaskOverlay WRITE setLocalMaskOverlay NOTIFY localMaskOverlayChanged)
    Q_PROPERTY(bool maskRefinementBusy READ maskRefinementBusy NOTIFY maskRefinementChanged)
    Q_PROPERTY(int maskRefinementPreview READ maskRefinementPreview NOTIFY maskRefinementChanged)
    Q_PROPERTY(QString maskRefinementMessage READ maskRefinementMessage NOTIFY maskRefinementChanged)
    // The refinement shown comes from the detection model (B5) rather than the edge refinement.
    Q_PROPERTY(bool maskRefinementByModel READ maskRefinementByModel NOTIFY maskRefinementChanged)
    // Choosing an object by clicks (B6): "mask" or "retouch" while a selection is open, else "".
    Q_PROPERTY(QString objectSelectionTarget READ objectSelectionTarget NOTIFY objectSelectionChanged)
    // The model is analysing the canvas, or answering the last clicks.
    Q_PROPERTY(bool objectSelectionBusy READ objectSelectionBusy NOTIFY objectSelectionChanged)
    // The analysis is done: clicks are answered.
    Q_PROPERTY(bool objectSelectionReady READ objectSelectionReady NOTIFY objectSelectionChanged)
    Q_PROPERTY(bool objectSelectionHasProposal READ objectSelectionHasProposal NOTIFY objectSelectionChanged)
    Q_PROPERTY(int objectSelectionClicks READ objectSelectionClicks NOTIFY objectSelectionChanged)
    Q_PROPERTY(QString objectSelectionMessage READ objectSelectionMessage NOTIFY objectSelectionChanged)
    Q_PROPERTY(QVariantList retouches READ retouches NOTIFY retouchesChanged)
    Q_PROPERTY(int retouchOverlay READ retouchOverlay WRITE setRetouchOverlay NOTIFY retouchOverlayChanged)
    Q_PROPERTY(bool cropEditing READ cropEditing WRITE setCropEditing NOTIFY cropEditingChanged)
    Q_PROPERTY(QVariantList pointColors READ pointColors NOTIFY pointColorsChanged)
    // Range overlay of one point in the preview (-1: none); never saved nor exported.
    Q_PROPERTY(int pointColorOverlay READ pointColorOverlay WRITE setPointColorOverlay NOTIFY pointColorOverlayChanged)
    Q_PROPERTY(QVariantList cameraProfiles READ cameraProfiles NOTIFY rawDevelopmentChanged)
    Q_PROPERTY(bool rawImage READ rawImage NOTIFY rawDevelopmentChanged)
    Q_PROPERTY(bool rawProfileFastPathAvailable READ rawProfileFastPathAvailable NOTIFY rawDevelopmentChanged)
    Q_PROPERTY(QString selectedCameraProfile READ selectedCameraProfile WRITE setCameraProfile NOTIFY rawDevelopmentChanged)
    Q_PROPERTY(bool rawNormalizationEnabled READ rawNormalizationEnabled WRITE setRawNormalizationEnabled NOTIFY rawDevelopmentChanged)
    Q_PROPERTY(QString rawNormalizationManifest READ rawNormalizationManifest NOTIFY rawDevelopmentChanged)
    Q_PROPERTY(QString rawDevelopmentStatus READ rawDevelopmentStatus NOTIFY rawDevelopmentChanged)
    Q_PROPERTY(bool automaticWhiteBalance READ automaticWhiteBalance NOTIFY rawDevelopmentChanged)
    Q_PROPERTY(bool lensCorrectionEnabled READ lensCorrectionEnabled WRITE setLensCorrectionEnabled NOTIFY rawDevelopmentChanged)
    Q_PROPERTY(bool chromaticAberrationEnabled READ chromaticAberrationEnabled WRITE setChromaticAberrationEnabled NOTIFY rawDevelopmentChanged)
    Q_PROPERTY(QString opticalDevelopmentStatus READ opticalDevelopmentStatus NOTIFY rawDevelopmentChanged)

public:
    enum ToneCurveChannel
    {
        LuminanceCurve,
        RedCurve,
        GreenCurve,
        BlueCurve
    };
    Q_ENUM(ToneCurveChannel)
    static_assert(LuminanceCurve == ToneCurve::Luminance && RedCurve == ToneCurve::Red &&
                  GreenCurve == ToneCurve::Green && BlueCurve == ToneCurve::Blue,
                  "QML curve channels follow ToneCurve::Channel");

    explicit ImageEditor(ImageProvider *provider,
                         ThumbnailProvider *thumbnailProvider = nullptr,
                         QObject *parent = nullptr,
                         ImageCacheController::Sampler memorySampler = {});
    // RAW calibration the IHM applies by default (ADR-0007), for offline tools.
    static QString defaultCalibrationManifest();

    // Offline tools (test generator, render server): the export pipeline
    // without sidecars or preferences.
    using Settings = EditRecipe::Settings;
    using ExportResult = ImageExporter::Result;
    // Move only: a copy shares the images read only, through sharedCopy.
    struct LoadResult : ImageImport::Result
    {
        ColorPipeline::WorkingImage editProxy;
        QString cacheKey;
        bool memoryPressure = false;
        QSize fullSize;          // true source size, also when image is a proxy
        bool proxyOnly = false;  // image is the edit proxy restored from the cache
        bool neuralApplied = false;
        QString neuralReason;
    };
    static LoadResult sharedCopy(const LoadResult &loaded);
    static LoadResult loadFromDisk(const QString &fileName,
                                   bool automaticWhiteBalance,
                                   const RawDecoder::Options &rawOptions = {});
    static ExportResult writeImage(const ColorPipeline::WorkingImage &source,
                                   const Settings &settings,
                                   const QString &target, const QString &format,
                                   int quality);
    // The 16-bit sRGB pixels of a TIFF export, in memory; null with *error set
    // on failure.
    static QImage renderSrgb16(const ColorPipeline::WorkingImage &source,
                               const Settings &settings, QString *error);
    ~ImageEditor() override;

    QAbstractItemModel *imageModel();
    QObject *stacking() { return m_stacking.get(); }
    QUrl folder() const;
    QString imageSource() const;
    QString originalImageSource() const;
    bool detailWanted() const { return m_detailWanted; }
    void setDetailWanted(bool wanted);
    QString detailImageSource() const { return m_detailSource; }
    bool detailRendering() const { return m_detailWatcher.isRunning() || m_tileWatcher.isRunning(); }
    double detailRatio() const;
    QVariantList detailTiles() const;
    QVariantList originalDetailTiles() const;
    bool detailOriginalWanted() const { return m_detailOriginalWanted; }
    void setDetailOriginalWanted(bool wanted);
    QSize detailSize() const;
    // The visible part of the displayed image, in pixels of detailSize, and the point the tiles
    // spread from (the pointer after a zoom, else the view's centre).
    Q_INVOKABLE void setDetailView(double x, double y, double width, double height, double focusX, double focusY);
    QString statusMessage() const;
    bool hasImage() const;
    bool busy() const;
    bool geometryPreviewActive() const { return m_geometryGesture; }
    QString imageInfo() const;
    QVariantMap imageDetails() const;
    int imageRating() const;
    QString imageColorLabel() const;
    bool imageFlagged() const;
    QVariantList histogram() const;
    bool embeddedPreview() const { return m_embeddedPreview; }
    qulonglong decodedImageCacheBudgetBytes() const;
    qulonglong decodedImageCacheSizeBytes() const;
    int decodedImageCacheEntryCount() const;
    QVariantMap memoryCacheStatus() const;
    int selectedImageCount() const;
    QStringList selectedImageUrls() const;
    bool batchApplying() const { return m_batchApplying; }
    bool batchExporting() const { return m_batchExporting; }
    int batchExportDone() const { return m_batchExportDone; }
    int batchExportTotal() const { return m_batchExportTotal; }
    QVariantList cameraProfiles() const;
    bool rawImage() const;
    bool rawProfileFastPathAvailable() const;
    Q_INVOKABLE void resetRawDevelopment();
    bool lensCorrectionEnabled() const { return m_lensCorrectionEnabled; }
    bool chromaticAberrationEnabled() const { return m_chromaticAberrationEnabled; }
    Q_INVOKABLE void setLensCorrectionEnabled(bool enabled);
    Q_INVOKABLE void setChromaticAberrationEnabled(bool enabled);
    QString opticalDevelopmentStatus() const;
    QString selectedCameraProfile() const { return m_cameraProfile; }
    bool rawNormalizationEnabled() const { return m_rawNormalizationEnabled; }
    bool automaticWhiteBalance() const { return m_settings.automaticWhiteBalance; }
    QString rawNormalizationManifest() const;
    QString rawDevelopmentStatus() const;
    Q_INVOKABLE void setCameraProfile(const QString &path);
    Q_INVOKABLE void setRawNormalizationEnabled(bool enabled);
    Q_INVOKABLE void setRawNormalizationManifest(const QUrl &file);
    Q_INVOKABLE QUrl defaultExportFile(const QString &format,
                                     const QUrl &previousTarget = QUrl()) const;
    Q_INVOKABLE QVariantList toneCurve(int channel) const;
    // A curve's value at x for points {x, y}, as the engine evaluates it (UI drawing).
    Q_INVOKABLE double toneCurveValue(const QVariantList &points, double x) const;
    Q_INVOKABLE QString thumbnailSource(const QUrl &fileUrl) const;

    Q_INVOKABLE void openFolder(const QUrl &folder);
    Q_INVOKABLE void openImage(const QUrl &fileUrl);
    Q_INVOKABLE QStringList imageFileFilters() const;
    Q_INVOKABLE void loadImage(const QUrl &fileUrl);
    Q_INVOKABLE void setThumbnailWindow(int firstVisible, int lastVisible,
                                        int prefetchCount);
    Q_INVOKABLE void setImageSelected(const QUrl &fileUrl, bool selected);
    Q_INVOKABLE bool isImageSelected(const QUrl &fileUrl) const;
    Q_INVOKABLE void clearImageSelection();
    // Writes the current adjustments into the selected images' sidecars, in the
    // background. Each target keeps its RAW development, automatic white balance and
    // annotations; an as-shot white balance stays as shot (the target's own).
    Q_INVOKABLE void applyAdjustmentsToSelection();
    // Exports the selected images, each with its own sidecar recipe, one after the
    // other at full resolution, into a folder under unique names (name-IPR.ext).
    Q_INVOKABLE void exportSelection(const QUrl &folder, const QString &format, int quality);
    Q_INVOKABLE void cancelBatchExport();
    bool hasCopiedAdjustments() const { return m_hasCopiedAdjustments; }
    Q_INVOKABLE void copyAdjustments();
    Q_INVOKABLE void pasteAdjustments();
    Q_INVOKABLE void saveCurrentAdjustments();
    // A gesture (a slider drag, from press to release) makes one history step,
    // whatever its intermediate values; a change outside a gesture is a step.
    Q_INVOKABLE void beginAdjustmentGesture();
    Q_INVOKABLE void endAdjustmentGesture();
    Q_INVOKABLE void undo();
    Q_INVOKABLE void redo();
    Q_INVOKABLE void goToHistoryStep(int step);
    // Takes that edit out of the history: the render follows if the current recipe changes.
    Q_INVOKABLE void removeHistoryStep(int step);
    Q_INVOKABLE void addSnapshot(const QString &name);
    Q_INVOKABLE void removeSnapshot(int index);
    // Applies a snapshot's recipe as a new step.
    Q_INVOKABLE void restoreSnapshot(int index);
    bool canUndo() const { return m_history.canUndo(); }
    bool canRedo() const { return m_history.canRedo(); }
    QVariantList historySteps() const;
    int historyPosition() const { return m_history.position(); }
    QVariantList snapshots() const;
    Q_INVOKABLE int colorMixerValue(int band, int component) const;
    // Colour a mixer slider reaches at a value, for the UI tracks (ColorMixer::trackColour).
    Q_INVOKABLE QColor colorMixerTrackColor(int band, int component, int value) const;
    Q_INVOKABLE int colorGradingValue(int zone, int component) const;
    // Colour grading blending [0, 100] (default 50) and balance [-100, 100] (default 0).
    Q_INVOKABLE int colorGradingBlending() const { return m_settings.gradingBlending; }
    Q_INVOKABLE int colorGradingBalance() const { return m_settings.gradingBalance; }
    // Colour a grading zone gives at a hue and saturation, for the UI wheel and track
    // (ColorGrading::displayColour).
    Q_INVOKABLE QColor colorGradingDisplayColor(int zone, int hue, int saturation) const;
    QVariantList pointColors() const;
    // Picks the colour at (x, y), in [0, 1] of the preview, as the point colour sees
    // it, and adds a point on it; false without image, outside it or at eight points.
    Q_INVOKABLE bool addPointColorAt(qreal x, qreal y);
    // component: 0 hue, 1 saturation, 2 luminance, 3 variance ([-100, 100]), 4 range ([0, 100]).
    Q_INVOKABLE void setPointColorValue(int index, int component, int value);
    Q_INVOKABLE void removePointColor(int index);
    int pointColorOverlay() const { return m_pointColorOverlay; }
    void setPointColorOverlay(int index);
    // A plain adjustment of the recipe, by its name in AdjustmentTable; bounded there.
    Q_INVOKABLE void setAdjustment(const QString &name, double value);
    Q_INVOKABLE double adjustmentValue(const QString &name) const;
    Q_INVOKABLE void setImageRating(int rating);
    Q_INVOKABLE void setImageColorLabel(const QString &colorLabel);
    Q_INVOKABLE void setImageFlagged(bool flagged);
    Q_INVOKABLE void setDecodedImageCacheBudgetBytes(qulonglong budgetBytes);
    // Single noise reduction control: one amount in [0, 100] sets both strengths.
    Q_INVOKABLE void setDenoiseAmount(int value);
    Q_INVOKABLE void setDenoiseBeforeProfile(bool enabled);
    Q_INVOKABLE void setNeuralDenoisePreferences(bool enabled, const QString &modelPath = {});
    Q_INVOKABLE void setNeuralDenoiseEnabled(bool enabled);
    Q_INVOKABLE void setNeuralDenoiseStrength(int strength);
    bool neuralDenoiseAllowed() const { return m_neuralAllowed; }
    bool neuralDenoiseActive() const { return m_neuralApplied && m_neuralStrength > 0; }
    int neuralDenoiseStrength() const { return m_neuralStrength > 0 ? m_neuralStrength : 50; }
    QString neuralDenoiseUnavailableReason() const;
    bool neuralNoiseLawEstimated() const;
    QString neuralDenoiseEngine() const;
    Q_INVOKABLE void setColorMixer(int band, int hue, int saturation,
                                   int luminance);
    Q_INVOKABLE void setColorGrading(int zone, int hue, int saturation);
    Q_INVOKABLE void setColorGradingLuminance(int zone, int luminance);
    Q_INVOKABLE void setColorGradingBlending(int blending);
    Q_INVOKABLE void setColorGradingBalance(int balance);
    Q_INVOKABLE void setAutomaticWhiteBalance(bool enabled);
    Q_INVOKABLE void setToneCurve(int channel, const QVariantList &points);
    Q_INVOKABLE void resetToneCurve(int channel);
    Q_INVOKABLE void resetToneCurves();
    Q_INVOKABLE void resetAdjustments();
    // The geometry panel. Names: rotation, vertical, horizontal, aspect, scale, offsetX, offsetY.
    QVariantMap geometry() const;
    bool cropEditing() const;
    void setCropEditing(bool editing);
    Q_INVOKABLE void setGeometryValue(const QString &name, double value);
    Q_INVOKABLE void turnGeometry();
    Q_INVOKABLE void mirrorGeometry(bool horizontal);
    Q_INVOKABLE void setGeometryCrop(double x, double y, double width, double height);
    Q_INVOKABLE void setGeometryCropRatio(double ratio);
    Q_INVOKABLE void setGeometryConstrain(bool constrain);
    Q_INVOKABLE void resetGeometryCrop();
    Q_INVOKABLE void resetGeometry();
    // Proposes a rotation, and perspectives if the lines allow them, from the photo's straight
    // lines: "level", "vertical" or "full". The result goes in the geometry, where it can be
    // changed or undone; a refusal changes nothing and says why in the status.
    Q_INVOKABLE void proposeStraightening(const QString &mode);

    // The masks' panel. Coordinates: the normalized canvas (LocalAdjustments). Kinds: linear,
    // radial, brush. Combinations: add, subtract, intersect. A bad index does nothing.
    QVariantList localMasks() const;
    int localMaskOverlay() const { return m_localMaskOverlay; }
    QVariantList retouches() const;
    int retouchOverlay() const { return m_retouchOverlay; }
    void setRetouchOverlay(int retouch);
    // kind: "remove", "heal" or "clone". Returns its index, -1 when refused.
    Q_INVOKABLE int addRetouch(const QString &kind);
    Q_INVOKABLE void removeRetouch(int retouch);
    Q_INVOKABLE void setRetouchVisible(int retouch, bool visible);
    Q_INVOKABLE void setRetouchOpacity(int retouch, double opacity);
    // From a zone's pixel to its source, shares of the canvas's sides.
    Q_INVOKABLE void setRetouchSource(int retouch, double shiftX, double shiftY);
    // points: u, v, u, v..., on the normalized canvas.
    Q_INVOKABLE void addRetouchStroke(int retouch, const QVariantList &points, double size, double feather);
    // Widening of a retouch's object, a share of the canvas's long side.
    Q_INVOKABLE void setRetouchObjectMargin(int retouch, double margin);
    // Choosing an object by clicks (B6), with the detection model. A selection adds an object
    // shape to a mask (-1: a new mask), or makes a new retouch of that kind ("remove", "heal" or
    // "clone") whose zone is the object. Nothing changes before applyObjectSelection.
    Q_INVOKABLE bool beginObjectSelection(int mask);
    Q_INVOKABLE bool beginObjectRetouch(const QString &kind);
    // x, y: normalized coordinates of the selection's canvas (the mask's, or the current one
    // for a retouch); positive keeps the region, negative excludes it.
    Q_INVOKABLE void addObjectSelectionClick(double x, double y, bool positive);
    Q_INVOKABLE void undoObjectSelectionClick();
    // combine: "add", "subtract" or "intersect" for a shape added to a mask; ignored for a new
    // mask or a retouch. The index of the mask or of the new retouch, -1 when refused.
    Q_INVOKABLE int applyObjectSelection(const QString &combine = QStringLiteral("add"));
    Q_INVOKABLE void cancelObjectSelection();
    QString objectSelectionTarget() const;
    bool objectSelectionBusy() const { return m_objectAnalysisWatcher.isRunning() || m_objectClickWatcher.isRunning(); }
    bool objectSelectionReady() const { return bool(m_objectEmbedding); }
    bool objectSelectionHasProposal() const { return bool(m_objectProposal); }
    int objectSelectionClicks() const { return int(m_objectClicks.size()); }
    QString objectSelectionMessage() const { return m_objectMessage; }
    void setLocalMaskOverlay(int mask);
    // The index of the new mask, -1 when it could not be added.
    Q_INVOKABLE int addLocalMask(const QString &kind);
    Q_INVOKABLE void removeLocalMask(int mask);
    Q_INVOKABLE int duplicateLocalMask(int mask);
    Q_INVOKABLE bool moveLocalMask(int from, int to);
    Q_INVOKABLE void setLocalMaskName(int mask, const QString &name);
    Q_INVOKABLE void setLocalMaskVisible(int mask, bool visible);
    Q_INVOKABLE void setLocalMaskOpacity(int mask, double opacity);
    Q_INVOKABLE void setLocalMaskValue(int mask, const QString &parameter, double value);
    Q_INVOKABLE int addLocalMaskShape(int mask, const QString &kind, const QString &combine);
    Q_INVOKABLE void removeLocalMaskShape(int mask, int shape);
    Q_INVOKABLE void setLocalMaskShape(int mask, int shape, const QVariantMap &values);
    // points: [x0, y0, x1, y1, ...] on the normalized canvas, a stroke as one history step.
    Q_INVOKABLE void addLocalMaskStroke(int mask, int shape, const QVariantList &points, double size, double feather, double flow);
    Q_INVOKABLE void setLocalMaskContour(int mask, int shape, const QVariantList &points);
    Q_INVOKABLE bool canRefineLocalMask(int mask) const;
    Q_INVOKABLE void refineLocalMask(int mask);
    Q_INVOKABLE bool applyLocalMaskRefinement();
    Q_INVOKABLE void cancelLocalMaskRefinement();
    bool maskRefinementBusy() const { return m_maskRefinementActive; }
    int maskRefinementPreview() const { return m_maskRefinementCorrection.runs.isEmpty() ? -1 : m_maskRefinementTarget; }
    QString maskRefinementMessage() const { return m_maskRefinementMessage; }
    bool maskRefinementByModel() const { return m_maskRefinementByModel; }
    // Optional detection model for the refinement; it must outlive the editor.
    void setSegmentationService(SegmentationService *service) { m_segmentationService = service; }
    Q_INVOKABLE void exportImage(const QUrl &target, const QString &format,
                                 int quality);

signals:
    void rawDevelopmentChanged();
    void folderChanged();
    void previewChanged();
    void detailChanged();
    void detailTilesChanged();
    void statusMessageChanged();
    // A command failed or was refused: the interface shows it where the user just acted.
    void errorReported(const QString &message);
    void hasImageChanged();
    void busyChanged();
    void geometryPreviewChanged();
    void imageInfoChanged();
    void histogramChanged();
    void decodedImageCacheChanged();
    void selectionChanged();
    void batchApplyChanged();
    void batchExportChanged();
    void copiedAdjustmentsChanged();
    void historyChanged();
    void toneCurveChanged(int channel);
    void toneCurvesReset();
    void adjustmentsReset(int temperatureKelvin, int tint);
    void pointColorsChanged();
    void geometryChanged();
    void localMasksChanged();
    void localMaskOverlayChanged();
    void maskRefinementChanged();
    void objectSelectionChanged();
    void retouchesChanged();
    void retouchOverlayChanged();
    void cropEditingChanged();
    void pointColorOverlayChanged();

private:
    // Offline test exporter: reuse the pipeline without loading/saving sidecars.
    friend class IprTestImageGenerator;

    using ToneCurvePoint = ToneCurve::Point;

    using RawDevelopment = EditRecipe::RawDevelopment;

    using UserImageMetadata = EditRecipe::UserImageMetadata;

    static DecodedImageCache::Entry retainedEntry(const ColorPipeline::WorkingImage &image,
        const ColorPipeline::WorkingImage &proxy, const ImageMetadata &metadata,
        std::shared_ptr<RawDecoder::DcpSource> dcpSource, QSize fullSize, bool imageIsProxy);
    DecodedImageCache::Entry retainedCurrentEntry() const;
    void commitGeometry(Geometry::Settings next);
    bool commitLocalMasks(LocalAdjustments::Masks next);
    void finishLocalMaskRefinement();
    void refreshMaskRefinementPreview();
    enum class ObjectTarget { None, Mask, Retouch };
    bool startObjectSelection(ObjectTarget target, const Geometry::Settings &frame);
    void finishObjectAnalysis();
    void answerObjectClicks();
    void finishObjectClicks();
    void clearObjectSelection();
    bool commitRetouches(Retouch::Operations next);
    bool originalFramingStale() const;
    RawDecoder::Options developmentOptions() const;
    // The preview's source (edit proxy, or the image) and its pixel scale.
    const ColorPipeline::WorkingImage &previewSource() const;
    double previewPixelScale() const;
    static QString cacheKeyForFile(const QString &fileName,
                                   bool automaticWhiteBalance,
                                   const QString &profile = {}, const QString &manifest = {},
                                   const QString &lensProfile = {}, bool lensResolved = false,
                                   bool lensCorrection = true, bool chromaticAberration = true,
                                   bool cameraSignalExperiment = false,
                                   int neuralStrength = 0, const QString &neuralModelId = {});
    void reloadRawDevelopment();
    RawDevelopment rawDevelopmentRecipe() const;
    void beginLoad(const QString &fileName, const QString &extension,
                   bool automaticWhiteBalance, bool freshOpen);
    void applyLoadedImage(LoadResult loaded);
    void releaseCurrentImage();
    void scheduleRender();
    void scheduleSidecarSave();
    bool saveCurrentSidecar();
    bool historyEditable() const;
    void recordHistory();
    void restoreRecipe(const std::optional<QCborMap> &recipe);
    void attachMaskAssets();
    QCborMap currentRecipe() const;
    void setRawDevelopment(const RawDevelopment &raw);
    void startRender();
    void startEmbeddedPreview(const QString &fileName);
    // The current development's cache key without the network.
    QString plainCacheKey() const;
    // Develops (or finds in the cache) the "before" of a photo the network was applied to.
    void startBeforeDevelopment();
    void dropBeforeDevelopment();
    // The full-resolution view: what it shows, when it is shown, its background render.
    QByteArray detailKey() const;
    bool detailShowable() const;
    void refreshDetail();
    void startDetailRender();
    void dropDetail();
    // The tiles of the full-resolution view, for a recipe that renders by region.
    struct TileRender
    {
        QImage image;
        std::optional<RenderChain::WholeMeasures> measures;   // measured for this tile, to keep
        std::optional<std::vector<float>> originalFloor;      // measured for an original tile, to keep
        QString error;
    };
    QByteArray originalTileKey() const;
    bool originalTiled() const;
    void startOriginalTile(const DetailTiles::Tile &tile, const QByteArray &key);
    void dropOriginalTiles();
    bool tiledDetail() const;
    ipr::Recti detailViewRect() const;
    void scheduleTile();
    void dropTiles();
    void releaseFarTiles();
    void restoreBeforeEmbeddedPreview();
    void schedulePrefetch();
    void startPrefetch();
    void cancelPrefetch();
    static RawDecoder::Options optionsForFile(const QString &path, bool *automaticWhiteBalance, QString *key);
    void setBusy(bool busy);
    void refreshBusyState();
    void setStatusMessage(const QString &message);
    void reportError(const QString &message);
    // For what comes back at every render or save: once, until the message changes.
    void reportNewError(const QString &message);
    QString currentFileKey() const;

    ImageProvider *m_provider;
    ThumbnailProvider *m_thumbnailProvider;
    ImageListModel m_imageModel;
    QUrl m_folder;
    QUrl m_currentFile;
    QUrl m_displayedFile;
    QUrl m_queuedFile;
    ColorPipeline::WorkingImage m_original;
    ColorPipeline::WorkingImage m_editProxy;
    ColorPipeline::WorkingImage m_geometryProxy;
    ImageMetadata m_sourceMetadata;
    ImageImport::Provenance m_importProvenance;
    ImageImport::Capabilities m_importCapabilities;
    QStringList m_importWarnings;
    QString m_cameraProfile;
    QString m_normalizationManifest;
    bool m_rawNormalizationEnabled = true;
    bool m_denoiseBeforeProfile = false;   // experimental session switch, kept across images
    bool m_neuralAllowed = false;
    bool m_neuralReload = false;
    bool m_neuralApplied = false;
    QString m_neuralReason;
    int m_neuralStrength = 0;
    QString m_neuralModelId;
    QString m_neuralModelPath;
    mutable QString m_neuralServiceId;
    mutable QString m_neuralError;
    mutable std::shared_ptr<NeuralCfa::Service> m_neuralService;
    std::shared_ptr<NeuralCfa::Service> neuralService() const;
    // A recipe saved with an earlier model takes the installed one (same strength).
    void adoptInstalledNeuralModel();
    bool m_neuralModelUpdated = false;     // until the development reports it
    bool m_sidecarReadOnly = false;        // the open image's .ipr comes from a newer IPR
    EditHistory m_history;                 // of the open image, saved in its .ipr
    bool m_inAdjustmentGesture = false;
    bool m_geometryGesture = false;
    bool m_restoringHistory = false;
    QString m_rawDevelopmentWarning;
    QString m_profileSha256;
    QString m_manifestSha256;
    QString m_lensProfile;
    QString m_lensProfileSha256;
    bool m_lensProfileResolved = false;
    bool m_lensCorrectionEnabled = true;
    bool m_chromaticAberrationEnabled = true;
    RawDevelopment m_appliedRawDevelopment;
    bool m_appliedAutomaticWhiteBalance = false;
    std::shared_ptr<RawDecoder::DcpSource> m_dcpSource;
    QHash<QString, UserImageMetadata> m_userImageMetadata;
    QSet<QString> m_selectedImageKeys;
    // What the running tasks reach besides their own copies: shared with them, so
    // that a task left running at close never touches a destroyed object.
    struct TaskResources
    {
        explicit TaskResources(ImageCacheController::Sampler sampler) : cache(nullptr, std::move(sampler)) {}
        ImageCacheController cache;
        RenderStageCache stages;
    };
    std::shared_ptr<TaskResources> m_taskResources;
    std::unique_ptr<StackSession> m_stacking;
    int m_localMaskOverlay = -1;
    int m_maskRefinementTarget = -1;
    bool m_maskRefinementActive = false;
    quint64 m_maskRefinementGeneration = 0;
    LocalAdjustments::Mask m_maskRefinementBase;
    MaskRaster::Correction m_maskRefinementCorrection;
    QString m_maskRefinementMessage;
    bool m_maskRefinementByModel = false;
    SegmentationService *m_segmentationService = nullptr;
    QFutureWatcher<MaskRefinement::Proposal> m_maskRefinementWatcher;
    ObjectTarget m_objectTarget = ObjectTarget::None;
    int m_objectMask = -1;
    Retouch::Kind m_objectRetouchKind = Retouch::Kind::Remove;
    Geometry::Settings m_objectFrame;
    quint64 m_objectGeneration = 0;
    LocalAdjustments::Mask m_objectMaskBase;   // the target mask when the selection began
    std::shared_ptr<ipr::neural::ObjectSegmenter> m_objectSegmenter;
    std::shared_ptr<const ipr::neural::ImageEmbedding> m_objectEmbedding;
    std::vector<LocalAdjustments::ObjectClick> m_objectClicks;
    std::vector<LocalAdjustments::ObjectClick> m_objectAnsweredClicks;   // what the proposal answers
    std::shared_ptr<const ipr::Image> m_objectProposal;
    quint64 m_objectProposalSerial = 0;   // tells the render's caches one proposal from the next
    QString m_objectMessage;
    QFutureWatcher<ObjectSelection::Analysis> m_objectAnalysisWatcher;
    struct ObjectAnswer { std::shared_ptr<const ipr::Image> mask; QString error; };
    QFutureWatcher<ObjectAnswer> m_objectClickWatcher;
    int m_retouchOverlay = -1;
    ImageCacheController &m_decodedImageCache;
    // Preview only; cleared with the image it belongs to.
    RenderStageCache &m_renderStageCache;
    QString m_currentCacheKey;
    Settings m_settings;
    int m_pointColorOverlay = -1;
    Settings m_copiedAdjustments;
    int m_copiedNeuralStrength = 0;
    QString m_copiedNeuralModelId;
    bool m_hasCopiedAdjustments = false;
    QString m_imageSource;
    QString m_originalImageSource;
    Geometry::Settings m_originalGeometry;   // the framing the published original shows
    bool m_originalWholeCanvas = false;
    bool m_cropEditing = false;
    QString m_statusMessage = tr("Choisissez un dossier contenant des images.");
    QString m_memoryWaitMessage;
    // Camera-rendered embedded JPEG shown while the IPR development runs.
    QFutureWatcher<QImage> m_embeddedWatcher;
    quint64 m_embeddedRevision = 0, m_embeddedSerial = 0;
    // The comparison's "before" while the network is applied: the edit proxy of the same
    // development without the network, keyed by that development's cache key.
    ColorPipeline::WorkingImage m_beforeProxy;
    QString m_beforeKey;
    QFutureWatcher<LoadResult> m_beforeWatcher;
    std::shared_ptr<std::atomic_bool> m_beforeCancel;
    bool m_beforePending = false;
    bool m_detailWanted = false;
    QString m_detailSource;
    QByteArray m_detailImageKey;           // what the provider's detail image shows
    QByteArray m_detailRenderKey;          // what the running render will show
    QByteArray m_detailFailedKey;          // not retried until the settings or the source change
    quint64 m_sourceGeneration = 0;        // a new decoded source: a detail of the former is stale
    int m_detailRevision = 0;
    QTimer m_detailDelay;                  // the settings rest before a full-resolution render
    QFutureWatcher<RenderChain::Preview> m_detailWatcher;
    // Tiles: those ready for m_tileKey's settings, the one rendering, the view they serve.
    std::vector<DetailTiles::Tile> m_tiles;
    int m_tileRevision = 0;
    QByteArray m_tileKey;
    QByteArray m_tileFailedKey;
    DetailTiles::Tile m_tileRendering;
    QByteArray m_tileRenderingKey;
    QFutureWatcher<TileRender> m_tileWatcher;
    bool m_tileRenderingOriginal = false;
    bool m_detailOriginalWanted = false;
    std::vector<DetailTiles::Tile> m_originalTiles;   // ready for m_originalTileKey's framing
    QByteArray m_originalTileKey;
    std::vector<float> m_originalFloor;               // the whole source's warp floor, for its key
    QByteArray m_originalFloorKey;
    ipr::Recti m_tileView;                 // visible part, pixels of detailSize; empty: not told yet
    ipr::Point2d m_tileFocus;
    ipr::Point2d m_tileMotion;
    RenderChain::WholeMeasures m_wholeMeasures;
    QByteArray m_wholeMeasuresKey;
    bool m_embeddedPreview = false;
    QImage m_restorePreview, m_restoreOriginal;
    QString m_restoreImageSource, m_restoreOriginalSource;
    bool m_masterIsProxy = false; // restored from a proxy-only cache entry
    QSize m_fullSize;
    QTimer m_renderDebounce;
    QTimer m_sidecarDebounce;
    QFutureWatcher<RenderChain::Preview> m_renderWatcher;
    QFutureWatcher<ExportResult> m_exportWatcher;
    struct BatchResult
    {
        int written = 0;
        QStringList failed;   // file names, with the reason
        bool cancelled = false;
    };
    static BatchResult applyToFiles(const QStringList &files, const Settings &settings, bool asShot,
                                    const QHash<QString, UserImageMetadata> &annotations);
    static BatchResult exportFiles(Tasks::Context &context, const QStringList &files, const QString &folder,
                            const QString &format, int quality, ImageCacheController *controller,
                              ImageCacheController::CancelToken cancel,
                              std::shared_ptr<NeuralCfa::Service> neural = {},
                              const QString &neuralError = {}, bool neuralAllowed = false);
    void finishBatch(const BatchResult &result, const QString &done);
    bool asShotWhiteBalance() const;
    QFutureWatcher<BatchResult> m_batchApplyWatcher;
    QFutureWatcher<BatchResult> m_batchExportWatcher;
    ImageCacheController::CancelToken m_batchExportCancel;
    // Set at the start, cleared once the result is handled (not when the task ends).
    bool m_batchApplying = false;
    bool m_batchExporting = false;
    int m_batchExportDone = 0;
    int m_batchExportTotal = 0;
    bool m_copiedAsShot = false;
    QFutureWatcher<LoadResult> m_loadWatcher;
    QFutureWatcher<LoadResult> m_prefetchWatcher;
    QTimer m_prefetchTimer;
    QStringList m_prefetchQueue;
    QString m_prefetchFile;
    bool m_prefetchTaskActive = false;
    std::shared_ptr<LoadResult> m_prefetchTransfer;
    bool m_prefetchSuspended = false;
    quint64 m_prefetchGeneration = 0, m_activePrefetchGeneration = 0;
    std::shared_ptr<std::atomic_bool> m_prefetchCancel;
    std::shared_ptr<std::atomic_bool> m_loadCancel;
    // One thread per channel: the tasks mostly wait for memory or run the modules'
    // own parallel loops, and none must queue behind another's wait. Closing waits a
    // minute at most, longer than a RAW development.
    Tasks::TaskRunner m_tasks{8, 60000};
    quint64 m_requestedRevision = 0;
    quint64 m_activeRevision = 0;
    quint64 m_requestedLoadRevision = 0;
    quint64 m_activeLoadRevision = 0;
    bool m_pendingLoadIsFreshOpen = true;
    bool m_renderPending = false;
    bool m_busy = false;
    QVariantList m_histogram;
};

#endif // IPR_EDITOR_IMAGEEDITOR_H
