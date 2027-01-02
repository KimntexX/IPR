#ifndef IPR_EDITOR_IMAGEEDITOR_H
#define IPR_EDITOR_IMAGEEDITOR_H

#include "ColorPipeline.h"
#include "ImageImporter.h"
#include "ColorMixer.h"
#include "EditSession.h"
#include "EditRecipe.h"
#include "ExportService.h"
#include "GeometryControls.h"
#include "ImageLoading.h"
#include "MaskControls.h"
#include "BeforeDevelopment.h"
#include "DetailView.h"
#include "ImageToolHost.h"
#include "MaskRefiner.h"
#include "ObjectPicker.h"
#include "ImageListModel.h"
#include "ImageFilterModel.h"
#include "FilmstripAnnotations.h"
#include "FileDuplication.h"
#include "PanelHost.h"
#include "PhotoInfo.h"
#include "Prefetcher.h"
#include "PreviewAhead.h"
#include "RetouchControls.h"
#include "ToneCurve.h"
#include "DecodedImageCache.h"
#include "ImageCacheController.h"
#include "MaskRefinement.h"
#include "ObjectSelection.h"
#include "DetailTiles.h"
#include "RenderChain.h"
#include "RenderJobs.h"
#include "RenderStageCache.h"
#include "RawDecoder.h"
#include "RawSelection.h"
#include "NeuralCfa.h"
#include "StackSession.h"
#include "CarouselSession.h"
#include "TaskRunner.h"

#include <QColor>
#include <QFutureWatcher>

class QTemporaryDir;
class PresetLibrary;
#include <QHash>
#include <QPointer>
#include <QImage>
#include <QTimer>
#include <QUrl>
#include <QVariantList>
#include <QVariantMap>
#include <QSet>
#include <QSize>
#include <QStringList>

#include <atomic>
#include <functional>
#include <optional>

class ImageProvider;
class SegmentationService;
class ThumbnailProvider;

class ImageEditor final : public QObject, private PanelHost, private DetailView::Host, private ImageToolHost
{
    Q_OBJECT
    // The photos of the folder as the film strip shows them: filtered by imageFilter.
    Q_PROPERTY(QAbstractItemModel *imageModel READ imageModel CONSTANT)
    Q_PROPERTY(ImageFilterModel *imageFilter READ imageFilter CONSTANT)
    Q_PROPERTY(QString neuralDenoiseEngine READ neuralDenoiseEngine NOTIFY rawDevelopmentChanged)
    Q_PROPERTY(bool neuralDenoiseAllowed READ neuralDenoiseAllowed NOTIFY rawDevelopmentChanged)
    Q_PROPERTY(bool neuralDenoiseActive READ neuralDenoiseActive NOTIFY rawDevelopmentChanged)
    Q_PROPERTY(int neuralDenoiseStrength READ neuralDenoiseStrength NOTIFY rawDevelopmentChanged)
    Q_PROPERTY(QString neuralDenoiseUnavailableReason READ neuralDenoiseUnavailableReason NOTIFY rawDevelopmentChanged)
    // The photo's camera or ISO has no qualified noise law: the network's is estimated from the photo.
    Q_PROPERTY(bool neuralNoiseLawEstimated READ neuralNoiseLawEstimated NOTIFY rawDevelopmentChanged)
    Q_PROPERTY(QObject *stacking READ stacking CONSTANT)
    Q_PROPERTY(QObject *carousel READ carousel CONSTANT)
    Q_PROPERTY(GeometryControls *geometryControls READ geometryControls CONSTANT)
    Q_PROPERTY(RetouchControls *retouchControls READ retouchControls CONSTANT)
    Q_PROPERTY(MaskControls *maskControls READ maskControls CONSTANT)
    Q_PROPERTY(QUrl folder READ folder NOTIFY folderChanged)
    Q_PROPERTY(QString imageSource READ imageSource NOTIFY previewChanged)
    // Rises when the monitor profile changes: the thumbnails' addresses carry it.
    Q_PROPERTY(int displayRevision READ displayRevision NOTIFY displayRevisionChanged)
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
    // Gestures whose previews are computed on fewer pixels, until the release: geometry, tones and colour.
    Q_PROPERTY(bool geometryPreviewActive READ geometryPreviewActive NOTIFY lightPreviewChanged)
    Q_PROPERTY(bool tonePreviewActive READ tonePreviewActive NOTIFY lightPreviewChanged)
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
    // The signature the open photo's exports carry, for the preview: visible, state
    // (automatic, applied or removed) and the style of PhotoSignature::toVariant.
    Q_PROPERTY(QVariantMap signature READ signature NOTIFY signatureChanged)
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
    // The zone of one mask in the preview (-1: none); never saved nor exported.
    Q_PROPERTY(bool maskRefinementBusy READ maskRefinementBusy NOTIFY maskRefinementChanged)
    // What an AI model is doing now, empty when none works: the interface waits for it.
    Q_PROPERTY(QString aiActivity READ aiActivity NOTIFY aiActivityChanged)
    Q_PROPERTY(int maskRefinementPreview READ maskRefinementPreview NOTIFY maskRefinementChanged)
    Q_PROPERTY(QString maskRefinementMessage READ maskRefinementMessage NOTIFY maskRefinementChanged)
    // The refinement shown comes from the detection model (B5) rather than the edge refinement.
    Q_PROPERTY(bool maskRefinementByModel READ maskRefinementByModel NOTIFY maskRefinementChanged)
    // The clicks that guide it, as [x, y, positive] on the mask's canvas.
    Q_PROPERTY(QVariantList maskRefinementClicks READ maskRefinementClicks NOTIFY maskRefinementChanged)
    // Choosing an object by clicks (B6): "mask" or "retouch" while a selection is open, else "".
    Q_PROPERTY(QString objectSelectionTarget READ objectSelectionTarget NOTIFY objectSelectionChanged)
    // The model is analysing the canvas, or answering the last clicks.
    Q_PROPERTY(bool objectSelectionBusy READ objectSelectionBusy NOTIFY objectSelectionChanged)
    // The analysis is done: clicks are answered.
    Q_PROPERTY(bool objectSelectionReady READ objectSelectionReady NOTIFY objectSelectionChanged)
    Q_PROPERTY(bool objectSelectionHasProposal READ objectSelectionHasProposal NOTIFY objectSelectionChanged)
    Q_PROPERTY(int objectSelectionClicks READ objectSelectionClicks NOTIFY objectSelectionChanged)
    Q_PROPERTY(QString objectSelectionMessage READ objectSelectionMessage NOTIFY objectSelectionChanged)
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

    using Settings = EditRecipe::Settings;
    using ExportResult = ExportService::Result;
    using LoadResult = ImageLoading::Result;
    ~ImageEditor() override;

    QAbstractItemModel *imageModel();
    ImageFilterModel *imageFilter() { return &m_imageFilter; }
    QObject *stacking() { return m_stacking.get(); }
    QObject *carousel() { return m_carousel.get(); }
    QUrl folder() const;
    QString imageSource() const;
    QString originalImageSource() const;
    bool detailWanted() const { return m_detail->wanted(); }
    void setDetailWanted(bool wanted) { m_detail->setWanted(wanted); }
    QString detailImageSource() const;
    bool detailRendering() const { return m_detail->rendering(); }
    double detailRatio() const;
    QVariantList detailTiles() const { return cameraDetailShown() ? QVariantList() : m_detail->tiles(); }
    QVariantList originalDetailTiles() const { return cameraDetailShown() ? QVariantList() : m_detail->originalTiles(); }
    bool detailOriginalWanted() const { return m_detail->originalWanted(); }
    void setDetailOriginalWanted(bool wanted) { m_detail->setOriginalWanted(wanted); }
    QSize detailSize() const { return cameraDetailShown() ? m_cameraDetailSize : m_detail->size(); }
    // The visible part of the displayed image, in pixels of detailSize, and the point the tiles
    // spread from (the pointer after a zoom, else the view's centre).
    Q_INVOKABLE void setDetailView(double x, double y, double width, double height, double focusX, double focusY)
    {
        m_detail->setView(x, y, width, height, focusX, focusY);
    }
    QString statusMessage() const;
    bool hasImage() const;
    bool busy() const;
    bool geometryPreviewActive() const { return m_geometryGesture; }
    bool tonePreviewActive() const { return m_toneGesture; }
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
    QVariantMap signature() const;
    // The signature of every export whose photo has none of its own; none to leave them unsigned.
    void setAutomaticSignature(const ExportService::AutomaticSignature &signature);
    bool batchApplying() const { return m_batchApplying; }
    bool batchExporting() const { return m_batchExporting; }
    int batchExportDone() const { return m_batchExportDone; }
    int batchExportTotal() const { return m_batchExportTotal; }
    QVariantList cameraProfiles() const;
    bool rawImage() const;
    bool rawProfileFastPathAvailable() const;
    Q_INVOKABLE void resetRawDevelopment();
    bool lensCorrectionEnabled() const { return m_raw.lensCorrectionEnabled; }
    bool chromaticAberrationEnabled() const { return m_raw.chromaticAberrationEnabled; }
    Q_INVOKABLE void setLensCorrectionEnabled(bool enabled);
    Q_INVOKABLE void setChromaticAberrationEnabled(bool enabled);
    QString opticalDevelopmentStatus() const;
    // Takes again the lens profile of the preferred source, in place of the recipe's.
    Q_INVOKABLE void searchLensProfile();
    QString selectedCameraProfile() const { return m_raw.cameraProfile; }
    bool rawNormalizationEnabled() const { return m_raw.normalizationEnabled; }
    QString rawNormalizationManifest() const;
    QString rawDevelopmentStatus() const;
    Q_INVOKABLE void setCameraProfile(const QString &path);
    // The user's own camera profiles (CameraProfileLibrary), for the camera of the photo. A new one is
    // applied to it. Each gives the reason of a refusal, empty when it is done.
    Q_INVOKABLE QString importCameraProfile(const QUrl &file);
    Q_INVOKABLE QString createCameraProfile(const QString &style, const QString &name, int contrast, int saturation);
    // False for the profile of the photo, which must take another one first.
    Q_INVOKABLE bool removeCameraProfile(const QString &path);
    Q_INVOKABLE void setRawNormalizationEnabled(bool enabled);
    Q_INVOKABLE void setRawNormalizationManifest(const QUrl &file);
    Q_INVOKABLE QUrl defaultExportFile(const QString &format,
                                     const QUrl &previousTarget = QUrl()) const;
    Q_INVOKABLE QVariantList toneCurve(int channel) const;
    // A curve's value at x for points {x, y}, as the engine evaluates it (UI drawing).
    Q_INVOKABLE double toneCurveValue(const QVariantList &points, double x) const;
    // displayRevision: QML passes the editor's, so that the address changes with the monitor.
    Q_INVOKABLE QString thumbnailSource(const QUrl &fileUrl, int displayRevision = 0) const;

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
    // Writes a signature (a style of PhotoSignature::toVariant) into the recipe of each file,
    // given as URLs or local paths; removeSignature leaves them unsigned, even when every export
    // is. The open photo changes at once, as one step of its history; the others in the background.
    Q_INVOKABLE void applySignature(const QStringList &files, const QVariantMap &style);
    Q_INVOKABLE void removeSignature(const QStringList &files);
    // Presets (#50), from the library given by setPresetLibrary. A preset is applied only when the
    // user chooses one: to `files` (URLs or local paths), the open photo at once as one step of its
    // history, the others in the background; to the open photo when `files` is empty.
    void setPresetLibrary(PresetLibrary *library);
    Q_INVOKABLE void applyPreset(const QString &id, const QStringList &files = {});
    // A preset of the user's from the open photo's settings, for the groups keyed in `groups`, and
    // the settings of one taken again from it. Each returns an error, empty when done.
    Q_INVOKABLE QString createPreset(const QString &name, const QString &category, const QStringList &groups);
    Q_INVOKABLE QString updatePreset(const QString &id);
    // Exports the selected images, each with its own sidecar recipe, one after the
    // other at full resolution, into a folder under unique names (name-IPR.ext).
    // Exports the photos of fileUrls (file URLs, in any order; the selection's are selectedImageUrls)
    // with their saved recipes into folder.
    Q_INVOKABLE void exportImages(const QStringList &fileUrls, const QUrl &folder, const QString &format, int quality);
    Q_INVOKABLE void cancelBatchExport();
    bool hasCopiedAdjustments() const { return m_edit.hasCopy(); }
    Q_INVOKABLE void copyAdjustments();
    Q_INVOKABLE void pasteAdjustments();
    Q_INVOKABLE void saveCurrentAdjustments();
    // Copies the open photo's file beside it, in the background, with the recipe on screen, unsaved
    // edits included (#100). The copy joins the film strip; the open photo and the selection stay.
    Q_INVOKABLE void duplicateCurrentImage();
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
    bool canUndo() const { return m_edit.history().canUndo(); }
    bool canRedo() const { return m_edit.history().canRedo(); }
    QVariantList historySteps() const { return m_edit.steps(); }
    int historyPosition() const { return m_edit.history().position(); }
    QVariantList snapshots() const { return m_edit.snapshots(); }
    Q_INVOKABLE int colorMixerValue(int band, int component) const;
    // Colour a mixer slider reaches at a value, for the UI tracks (ColorMixer::trackColour).
    Q_INVOKABLE QColor colorMixerTrackColor(int band, int component, int value) const;
    Q_INVOKABLE int colorGradingValue(int zone, int component) const;
    // Colour grading blending [0, 100] (default 50) and balance [-100, 100] (default 0).
    Q_INVOKABLE int colorGradingBlending() const { return m_edit.settings().gradingBlending; }
    Q_INVOKABLE int colorGradingBalance() const { return m_edit.settings().gradingBalance; }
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
    // The Auto button: estimates the white balance from the RAW's camera signal and writes it
    // into the temperature and tint, as one history step. Empty on success, else why not.
    Q_INVOKABLE QString applyAutoWhiteBalance();
    Q_INVOKABLE double adjustmentValue(const QString &name) const;
    // While asked, the preview and the full-resolution view show the photo without these
    // adjustments (keys of AdjustmentTable::holdOff, masks included): never the recipe, its history,
    // its sidecar or an export. Cleared at each opening.
    Q_INVOKABLE void suspendAdjustments(const QStringList &names, bool suspended);
    Q_INVOKABLE void setImageRating(int rating);
    Q_INVOKABLE void setImageColorLabel(const QString &colorLabel);
    Q_INVOKABLE void setImageFlagged(bool flagged);
    Q_INVOKABLE void setDecodedImageCacheBudgetBytes(qulonglong budgetBytes);
    // Single noise reduction control: one amount in [0, 100] sets both strengths.
    Q_INVOKABLE void setDenoiseAmount(int value);
    Q_INVOKABLE void setNeuralDenoisePreferences(bool enabled, const QString &modelPath = {});
    // The monitor the screen images are converted for (#94); null: sRGB. The master, the
    // recipes and the exports do not change; the preview, the zoom and the thumbnails are
    // shown again for it.
    void setDisplayProfile(std::shared_ptr<const DisplayColor::Profile> profile);
    int displayRevision() const { return m_displayRevision; }
    Q_INVOKABLE void setNeuralDenoiseEnabled(bool enabled);
    Q_INVOKABLE void setNeuralDenoiseStrength(int strength);
    bool neuralDenoiseAllowed() const { return m_neuralAllowed; }
    bool neuralDenoiseActive() const { return m_neuralApplied && m_raw.neuralStrength > 0; }
    int neuralDenoiseStrength() const { return m_raw.neuralStrength > 0 ? m_raw.neuralStrength : 50; }
    QString neuralDenoiseUnavailableReason() const;
    bool neuralNoiseLawEstimated() const;
    QString neuralDenoiseEngine() const;
    Q_INVOKABLE void setColorMixer(int band, int hue, int saturation,
                                   int luminance);
    Q_INVOKABLE void setColorGrading(int zone, int hue, int saturation);
    Q_INVOKABLE void setColorGradingLuminance(int zone, int luminance);
    Q_INVOKABLE void setColorGradingBlending(int blending);
    Q_INVOKABLE void setColorGradingBalance(int balance);
    Q_INVOKABLE void setToneCurve(int channel, const QVariantList &points);
    Q_INVOKABLE void resetToneCurve(int channel);
    Q_INVOKABLE void resetToneCurves();
    Q_INVOKABLE void resetAdjustments();
    // The geometry panel's commands; the crop being edited shows the whole canvas.
    GeometryControls *geometryControls() const { return m_geometryControls.get(); }
    bool cropEditing() const;
    void setCropEditing(bool editing);

    // The masks panel's commands; refining a mask stays here, below.
    MaskControls *maskControls() const { return m_maskControls.get(); }
    // The retouch panel's commands.
    RetouchControls *retouchControls() const { return m_retouchControls.get(); }
    // Choosing an object by clicks (B6), with the detection model. A selection adds an object
    // shape to a mask (-1: a new mask), or makes a new retouch of that kind ("remove", "heal" or
    // "clone") whose zone is the object. Nothing changes before applyObjectSelection.
    Q_INVOKABLE bool beginObjectSelection(int mask) { return m_objectPicker->beginForMask(mask); }
    Q_INVOKABLE bool beginObjectRetouch(const QString &kind) { return m_objectPicker->beginForRetouch(kind); }
    // x, y: normalized coordinates of the selection's canvas (the mask's, or the current one
    // for a retouch); positive keeps the region, negative excludes it.
    Q_INVOKABLE void addObjectSelectionClick(double x, double y, bool positive) { m_objectPicker->addClick(x, y, positive); }
    Q_INVOKABLE void removeObjectSelectionClick(int index) { m_objectPicker->removeClick(index); }
    // combine: "add", "subtract" or "intersect" for a shape added to a mask; ignored for a new
    // mask or a retouch. The index of the mask or of the new retouch, -1 when refused.
    Q_INVOKABLE int applyObjectSelection(const QString &combine = QStringLiteral("add"))
    {
        return m_objectPicker->apply(combine);
    }
    Q_INVOKABLE void cancelObjectSelection() { m_objectPicker->cancel(); }
    QString objectSelectionTarget() const { return m_objectPicker->target(); }
    bool objectSelectionBusy() const { return m_objectPicker->busy(); }
    bool objectSelectionReady() const { return m_objectPicker->ready(); }
    bool objectSelectionHasProposal() const { return m_objectPicker->hasProposal(); }
    int objectSelectionClicks() const { return m_objectPicker->clicks(); }
    QString objectSelectionMessage() const { return m_objectPicker->message(); }
    Q_INVOKABLE bool canRefineLocalMask(int mask) const { return m_maskRefiner->canRefine(mask); }
    Q_INVOKABLE void refineLocalMask(int mask) { m_maskRefiner->refine(mask); }
    Q_INVOKABLE void addMaskRefinementClick(double x, double y, bool positive) { m_maskRefiner->addClick(x, y, positive); }
    Q_INVOKABLE void removeMaskRefinementClick(int index) { m_maskRefiner->removeClick(index); }
    Q_INVOKABLE bool applyLocalMaskRefinement() { return m_maskRefiner->apply(); }
    Q_INVOKABLE void cancelLocalMaskRefinement() { m_maskRefiner->cancel(); }
    bool maskRefinementBusy() const { return m_maskRefiner->busy(); }
    int maskRefinementPreview() const { return m_maskRefiner->preview(); }
    QString maskRefinementMessage() const { return m_maskRefiner->message(); }
    bool maskRefinementByModel() const { return m_maskRefiner->byModel(); }
    QVariantList maskRefinementClicks() const;
    QString aiActivity() const { return m_aiActivity; }
    // Optional detection model for the refinement; it must outlive the editor.
    void setSegmentationService(SegmentationService *service)
    {
        m_objectPicker->setService(service);
        m_maskRefiner->setService(service);
    }
    Q_INVOKABLE void exportImage(const QUrl &target, const QString &format,
                                 int quality);
    bool exportPhotoForDestination(const QString &target, int quality,
                                   const std::shared_ptr<QTemporaryDir> &directory);
    bool exportSelectionFileForDestination(const QString &file, int quality,
                                            const std::shared_ptr<QTemporaryDir> &directory);

signals:
    void displayRevisionChanged();
    void destinationExported(const QString &path, const QString &error);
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
    void lightPreviewChanged();
    void imageInfoChanged();
    void histogramChanged();
    void decodedImageCacheChanged();
    void selectionChanged();
    void batchApplyChanged();
    void signatureChanged();
    void batchExportChanged();
    void copiedAdjustmentsChanged();
    void historyChanged();
    void toneCurveChanged(int channel);
    void toneCurvesReset();
    void adjustmentsReset(int temperatureKelvin, int tint);
    void pointColorsChanged();
    void maskRefinementChanged();
    void aiActivityChanged();
    void objectSelectionChanged();
    void cropEditingChanged();
    void pointColorOverlayChanged();

private:
    // Offline test exporter: reuse the pipeline without loading/saving sidecars.
    friend class IprTestImageGenerator;

    using ToneCurvePoint = ToneCurve::Point;

    using RawDevelopment = EditRecipe::RawDevelopment;

    using UserImageMetadata = EditRecipe::UserImageMetadata;

    DecodedImageCache::Entry retainedCurrentEntry() const;
    void commitGeometry(Geometry::Settings next) override;
    bool commitLocalMasks(LocalAdjustments::Masks next) override;
    // What the interface tells of the open photo.
    PhotoInfo::Facts photoFacts() const;
    // ImageToolHost: what the object selection and the mask refinement reach.
    bool photoSettled() const override;
    quint64 sourceGeneration() const override { return m_sourceGeneration; }
    QString photoPath() const override { return m_currentFile.toLocalFile(); }
    void proposalChanged() override;
    void toolStarting(const QObject *tool) override;
    bool commitRetouches(Retouch::Operations next) override;
    bool originalFramingStale() const;
    RawDecoder::Options developmentOptions() const;
    // The preview's source (edit proxy, or the image) and its pixel scale.
    const ColorPipeline::WorkingImage &previewSource() const override;
    double previewPixelScale() const override;
    // PanelHost: the recipe and the photo the panels edit.
    const Settings &recipe() const override { return m_edit.settings(); }
    // The recipe of the opening state: what a reset gives and what a suspended adjustment shows.
    Settings neutralAdjustments() const;
    // DetailView::Host: the recipe with the suspended adjustments at their neutral value.
    Settings shownRecipe() const override;
    ipr::Size sourceSize() const override;
    void overlayChanged() override;
    void reportStatus(const QString &message) override { setStatusMessage(message); }
    // The cache identity of the open photo's development, with its neural stage when allowed.
    QString developmentKey(const QString &fileName) const;
    void reloadRawDevelopment();
    QStringList usableCameraProfiles() const;
    void takeNewCameraProfile(const QString &path);
    RawDevelopment rawDevelopmentRecipe() const;
    void beginLoad(const QString &fileName, const QString &extension, bool freshOpen);
    void applyLoadedImage(LoadResult loaded);
    // What the editor does when its tasks and models report.
    void embeddedPreviewReady();
    void filesRemoved(const QStringList &files);
    void memoryChanged();
    void previewRendered();
    void batchApplied();
    void duplicated();
    void batchExportProgressed(int done);
    void batchExported();
    void exported();
    void loadFinished();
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
    void showEmbeddedPreview(const QImage &preview);
    void startCameraDetail();
    void cameraDetailReady();
    void dropCameraDetail();
    // The zoom shows the camera's full-size preview: the photo waits for its development.
    bool cameraDetailShown() const;
    // Decodes ahead the previews of the photos after `target` in the direction from the open one.
    void planPreviewsAhead(const QUrl &target);
    // Culling (#91): a photo reached while another opens is shown at once by its preview, takes
    // the stars and labels, and is developed once the user pauses on it.
    void showPendingPhoto(const QUrl &fileUrl);
    void startPendingDevelopment();
    // The open photo is the developed one, not a preview waiting for its development.
    bool photoDeveloped() const;
    // Stars, colour label or flag changed on the open photo, through `change`.
    void annotate(const std::function<void(UserImageMetadata &)> &change);
    // Writes the annotations of photos not developed into their sidecars.
    void flushPendingAnnotations();
    // The current development's cache key without the network.
    QString plainCacheKey() const;
    // Develops (or finds in the cache) the "before" of a photo the network was applied to.
    // The full-resolution view: what it shows, when it is shown, its background render.
    // DetailView::Host: what the full-resolution view reaches.
    const ColorPipeline::WorkingImage &fullResolution() const override { return m_original; }
    bool fullResolutionIsProxy() const override { return m_masterIsProxy; }
    QByteArray sourceIdentity() const override;
    bool detailVisible() const override;
    bool originalComparable() const override { return !m_neuralApplied; }
    bool previewRendering() const override { return m_renderWatcher.isRunning(); }
    std::shared_ptr<const DisplayColor::Profile> display() const override { return m_display; }
    void restoreBeforeEmbeddedPreview();
    void schedulePrefetch();
    void setBusy(bool busy);
    void refreshBusyState();
    void setStatusMessage(const QString &message);
    void reportError(const QString &message) override;
    // For what comes back at every render or save: once, until the message changes.
    void reportNewError(const QString &message);
    QString currentFileKey() const;
    // The open photo pinned in the filtered strip, with its stars, label and flag as IPR knows them.
    void syncFilmstripPhoto();

    ImageProvider *m_provider;
    ThumbnailProvider *m_thumbnailProvider;
    ImageListModel m_imageModel;
    ImageFilterModel m_imageFilter;   // after m_imageModel, its source
    QUrl m_folder;
    QUrl m_currentFile;
    QUrl m_displayedFile;
    QUrl m_queuedFile;   // reached while a RAW setting of the open photo develops
    QUrl m_pendingFile;  // reached while another photo opened: shown, its development not started
    QTimer m_developDelay;   // the pause on a reached photo before its development
    QTimer m_annotationDebounce;
    QSet<QString> m_unsavedAnnotations;   // keys of photos annotated before their development
    ColorPipeline::WorkingImage m_original;
    ColorPipeline::WorkingImage m_editProxy;
    ColorPipeline::WorkingImage m_geometryProxy;
    ImageMetadata m_sourceMetadata;
    ImageImport::Provenance m_importProvenance;
    ImageImport::Capabilities m_importCapabilities;
    QStringList m_importWarnings;
    RawSelection::Choice m_raw;   // the RAW development chosen for the open photo
    bool m_denoiseBeforeProfile = false;   // signed development, chosen by format at each opening
    bool m_neuralAllowed = false;
    bool m_neuralReload = false;
    bool m_neuralApplied = false;
    QString m_neuralReason;
    QString m_neuralModelPath;
    mutable QString m_neuralServiceId;
    mutable QString m_neuralError;
    mutable std::shared_ptr<NeuralCfa::Service> m_neuralService;
    std::shared_ptr<NeuralCfa::Service> neuralService() const;
    // A recipe saved with an earlier model takes the installed one (same strength).
    void adoptInstalledNeuralModel();
    bool m_neuralModelUpdated = false;     // until the development reports it
    bool m_geometryGesture = false;
    bool m_toneGesture = false;               // tones or colour, on the same light proxy
    std::optional<Settings> m_gestureStart;   // the recipe when the gesture began
    QSet<QString> m_suspendedAdjustments;    // held off in the view only (suspendAdjustments)
    quint64 m_renderGeneration = 0;           // the source the running render works on
    bool lightPreview() const { return m_geometryGesture || m_toneGesture; }
    bool gestureSparesDetail() const;
    void scheduleSoon();
    // Renders the preview again without recording the recipe: scheduleRender records it.
    void requestPreview();
    void leaveLightPreview();
    RawDevelopment m_appliedRawDevelopment;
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
    std::unique_ptr<CarouselSession> m_carousel;
    std::unique_ptr<GeometryControls> m_geometryControls;
    std::unique_ptr<RetouchControls> m_retouchControls;
    std::unique_ptr<MaskControls> m_maskControls;
    QString m_aiActivity;
    bool m_loadNeural = false;     // the running development applies the neural stage
    bool m_exportNeural = false;   // the running export develops the master with it
    // Follows the AI tasks as they start and end.
    void refreshAiActivity();
    ImageCacheController &m_decodedImageCache;
    // Preview only; cleared with the image it belongs to.
    RenderStageCache &m_renderStageCache;
    QString m_currentCacheKey;
    // The key of the image on screen. It differs from m_currentCacheKey while another photo opens,
    // and stays the screen's own when that opening is abandoned.
    QString m_displayedCacheKey;
    EditSession m_edit;   // the open photo's recipe, history and companion state
    int m_pointColorOverlay = -1;
    QString m_imageSource;
    QString m_originalImageSource;
    Geometry::Settings m_originalGeometry;   // the framing the published original shows
    bool m_originalWholeCanvas = false;
    bool m_cropEditing = false;
    QString m_statusMessage = tr("Choisissez un dossier contenant des images.");
    QString m_memoryWaitMessage;
    // Camera-rendered embedded JPEG shown while the IPR development runs, with its photo.
    struct EmbeddedPreview
    {
        QString file;
        QImage image;
    };
    QFutureWatcher<EmbeddedPreview> m_embeddedWatcher;
    std::unique_ptr<PreviewAhead> m_previewAhead;   // the previews of the photos ahead (#91)
    // The camera's full-size preview of a photo the user rests on, for checking focus at 100 %
    // before its development (#91); decoded after a short rest, released with the preview.
    QFutureWatcher<EmbeddedPreview> m_cameraDetailWatcher;
    QTimer m_cameraDetailDelay;
    QString m_cameraDetailFile;   // the photo whose full-size preview the provider holds
    QSize m_cameraDetailSize;
    quint64 m_cameraDetailSerial = 0;
    std::shared_ptr<const DisplayColor::Profile> m_display;
    int m_displayRevision = 0;
    int m_travel = 1;   // the direction of the last move in the filmstrip
    quint64 m_embeddedSerial = 0;
    QString m_embeddedFile;   // the photo whose preview is requested or shown
    // The comparison's "before" while the network is applied: the edit proxy of the same
    // development without the network, keyed by that development's cache key.
    quint64 m_sourceGeneration = 0;        // a new decoded source: a detail of the former is stale
    bool m_embeddedPreview = false;
    QImage m_restorePreview, m_restoreOriginal;
    QString m_restoreImageSource, m_restoreOriginalSource;
    bool m_masterIsProxy = false; // restored from a proxy-only cache entry
    QSize m_fullSize;
    QTimer m_renderDebounce;
    QTimer m_sidecarDebounce;
    QFutureWatcher<RenderChain::Preview> m_renderWatcher;
    bool startPhotoExport(const QUrl &target, const QString &format, int quality,
                          std::shared_ptr<QTemporaryDir> directory = {});
    bool startBatchExport(const QStringList &files, const QUrl &folder, const QString &format, int quality,
                          std::shared_ptr<QTemporaryDir> directory = {});
    bool m_destinationPhotoExport = false;
    bool m_destinationBatchExport = false;
    QFutureWatcher<ExportResult> m_exportWatcher;
    using BatchResult = ExportService::BatchResult;
    // Decodes a selected file with its saved recipe, for a batch export.
    ExportService::Decoder batchDecoder() const;
    void finishBatch(const BatchResult &result, const QString &done);
    bool asShotWhiteBalance() const;
    void markSignature(const QStringList &files, const PhotoSignature::Mark &mark);
    QFutureWatcher<BatchResult> m_batchApplyWatcher;
    QFutureWatcher<FileDuplication::Result> m_duplicateWatcher;
    QFutureWatcher<BatchResult> m_batchExportWatcher;
    ImageCacheController::CancelToken m_batchExportCancel;
    // Set at the start, cleared once the result is handled (not when the task ends).
    bool m_batchApplying = false;
    // What the running application writes, for its closing message.
    enum class BatchApplication { Adjustments, SignatureAdded, SignatureRemoved, Preset };
    // The open photo takes the preset's groups as one step of its history.
    bool applyPresetToPhoto(const Preset::Document &preset);
    QPointer<PresetLibrary> m_presets;
    QString m_batchPresetName;
    BatchApplication m_batchApplication = BatchApplication::Adjustments;
    // The signature of every export whose photo has none of its own (the user's choice).
    ExportService::AutomaticSignature m_automaticSignature;
    bool m_batchExporting = false;
    int m_batchExportDone = 0;
    int m_batchExportTotal = 0;
    QFutureWatcher<LoadResult> m_loadWatcher;
    std::unique_ptr<Prefetcher> m_prefetch;   // the neighbours developed in advance
    std::shared_ptr<std::atomic_bool> m_loadCancel;
    // One thread per channel: the tasks mostly wait for memory or run the modules'
    // own parallel loops, and none must queue behind another's wait. Closing waits a
    // minute at most, longer than a RAW development.
    Tasks::TaskRunner m_tasks{8, 60000};
    // After m_tasks: they submit to it.
    std::unique_ptr<DetailView> m_detail;
    std::unique_ptr<ObjectPicker> m_objectPicker;
    std::unique_ptr<MaskRefiner> m_maskRefiner;
    std::unique_ptr<BeforeDevelopment> m_before;   // the comparison's development without the network
    std::unique_ptr<FilmstripAnnotations> m_annotations;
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
