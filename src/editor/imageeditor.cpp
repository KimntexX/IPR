#include "imageeditor.h"
#include "BeforeDevelopment.h"
#include "DetailView.h"
#include "DisplayColor.h"
#include "PhotoInfo.h"
#include "MaskRefiner.h"
#include "ObjectPicker.h"
#include "PresetLibrary.h"
#include "AdjustmentTable.h"
#include "NeuralDevelopment.h"
#include "DetailProcessing.h"
#include "ColorGrading.h"
#include "ImageExporter.h"
#include "RecipeCodec.h"
#include "Sidecar.h"
#include "MaskAssets.h"
#include "SegmentationModel.h"
#include "ToneCurve.h"
#include "RawDecoder.h"
#include "AutoWhiteBalance.h"
#include "CameraProfileEngine.h"
#include "CameraProfileLibrary.h"
#include "LensSource.h"
#include "imageprovider.h"
#include "ThumbnailProvider.h"

#include "Pixels.h"

#include <QDir>
#include <QCryptographicHash>
#include <QCoreApplication>
#include <QDateTime>
#include <QDebug>
#include <QLocale>
#include <QFileInfo>
#include <QTemporaryDir>
#include <QScopeGuard>

#include "Image.h"

#include <algorithm>
#include <cmath>
#include <optional>
#include <utility>
#include <QCborValue>
#include <vector>

namespace {

QString selectionKey(const QUrl &url)
{
    if (!url.isLocalFile()) return {};
    const QFileInfo info(url.toLocalFile());
    const QString canonical = info.canonicalFilePath();
    return canonical.isEmpty() ? info.absoluteFilePath() : canonical;
}

}

QStringList ImageEditor::imageFileFilters() const
{
    return {tr("Images (%1)").arg(ImageListModel::patterns().join(QLatin1Char(' ')))};
}


ImageEditor::ImageEditor(ImageProvider *provider,
                         ThumbnailProvider *thumbnailProvider, QObject *parent,
                         ImageCacheController::Sampler memorySampler)
    : QObject(parent)
    , m_provider(provider)
    , m_thumbnailProvider(thumbnailProvider)
    , m_imageModel(this)
    , m_imageFilter(this)
    , m_original()
    , m_taskResources(std::make_shared<TaskResources>(std::move(memorySampler)))
    , m_decodedImageCache(m_taskResources->cache)
    , m_renderStageCache(m_taskResources->stages)
{
    m_geometryControls = std::make_unique<GeometryControls>(static_cast<PanelHost &>(*this));
    m_retouchControls = std::make_unique<RetouchControls>(static_cast<PanelHost &>(*this));
    m_maskControls = std::make_unique<MaskControls>(static_cast<PanelHost &>(*this));
    m_stacking = std::make_unique<StackSession>(
        [manifest = RawSelection::defaultManifest()](const QString &file, const std::function<bool()> &cancelled) {
            RawDecoder::Options options;
            options.normalizationManifest = manifest;
            options.useNormalizationEnvironment = false;
            options.preferCameraNeutral = true;
            options.signedDevelopment = true;
            options.cancellationRequested = cancelled;
            StackSession::Decoded decoded;
            const ColorPipeline::WorkingImage image = RawDecoder::decode(file, options, &decoded.metadata, &decoded.error);
            if (image.dcpContext) {
                decoded.context = image.dcpContext;
                decoded.cameraRgb = image.dcpContext->cameraRgb.share();
            }
            return decoded;
        },
        std::shared_ptr<ImageCacheController>(m_taskResources, &m_taskResources->cache));
    m_carousel = std::make_unique<CarouselSession>(
        [this] {
            saveCurrentSidecar(); // the carousel renders the latest edits of the open photo
            return batchDecoder();
        },
        std::shared_ptr<ImageCacheController>(m_taskResources, &m_taskResources->cache));
    connect(&m_embeddedWatcher, &QFutureWatcher<EmbeddedPreview>::finished, this, &ImageEditor::embeddedPreviewReady);
    connect(&m_cameraDetailWatcher, &QFutureWatcher<EmbeddedPreview>::finished, this, &ImageEditor::cameraDetailReady);
    m_cameraDetailDelay.setSingleShot(true);
    m_cameraDetailDelay.setInterval(300);   // a photo only passed by is not decoded at full size
    connect(&m_cameraDetailDelay, &QTimer::timeout, this, &ImageEditor::startCameraDetail);
    m_previewAhead = std::make_unique<PreviewAhead>([this](const QString &file) {
        return m_tasks.submit<QImage>(QStringLiteral("previewAhead"), Tasks::Priority::Background, [file](Tasks::Context &) {
            return ImageLoading::quickPreview(file, QSize(2048, 2048));
        }).future;
    });
    m_before = std::make_unique<BeforeDevelopment>(
        [this](const QString &key, const ImageCacheController::CancelToken &cancel) {
            RawDecoder::Options options = developmentOptions();
            options.cfaStageFactory = {};
            options.cancellationRequested = [cancel] { return cancel->load(); };
            return m_tasks.submit<LoadResult>(
                QStringLiteral("beforeDevelopment"), Tasks::Priority::Interactive,
                [fileName = m_currentFile.toLocalFile(),
                 options, key, cancel, resources = m_taskResources](Tasks::Context &) {
                    return ImageLoading::withoutNetwork(fileName, options, key, cancel, resources->cache);
                }).future;
        });
    connect(m_before.get(), &BeforeDevelopment::ready, this, [this] {
        m_originalImageSource.clear();   // the original is rendered again from it
        scheduleRender();
    });
    connect(m_before.get(), &BeforeDevelopment::failed, this, [this](const QString &error) {
        reportNewError(tr("Vue Avant sans débruitage IA indisponible : %1").arg(error));
    });
    m_prefetch = std::make_unique<Prefetcher>(
        m_decodedImageCache,
        [this](const QString &file, const ImageCacheController::CancelToken &cancel,
               const std::shared_ptr<LoadResult> &transfer) {
            return m_tasks.submit<LoadResult>(
                QStringLiteral("prefetch"), Tasks::Priority::Background,
                [file, cancel, resources = m_taskResources, transfer](Tasks::Context &) {
                    return ImageLoading::prefetch(file, cancel, resources->cache, transfer);
                }).future;
        },
        [this] { return !busy(); });
    connect(&m_imageModel, &ImageListModel::entriesRemoved, this, &ImageEditor::filesRemoved);
    m_imageFilter.setSourceModel(&m_imageModel);
    m_annotations = std::make_unique<FilmstripAnnotations>(m_imageModel, m_tasks);
    connect(this, &ImageEditor::imageInfoChanged, this, &ImageEditor::syncFilmstripPhoto);
    connect(this, &ImageEditor::hasImageChanged, this, &ImageEditor::syncFilmstripPhoto);
    connect(&m_decodedImageCache, &ImageCacheController::changed, this, &ImageEditor::memoryChanged);
    m_renderDebounce.setSingleShot(true);
    connect(&m_renderDebounce, &QTimer::timeout, this, &ImageEditor::startRender);
    for (QFutureWatcherBase *watcher : std::initializer_list<QFutureWatcherBase *>{
             &m_loadWatcher, &m_exportWatcher}) {
        connect(watcher, &QFutureWatcherBase::started, this, &ImageEditor::refreshAiActivity);
        connect(watcher, &QFutureWatcherBase::finished, this, &ImageEditor::refreshAiActivity);
    }
    m_sidecarDebounce.setSingleShot(true);
    m_sidecarDebounce.setInterval(450);
    // A key held down passes photos by; the one the user stops on is developed.
    m_developDelay.setSingleShot(true);
    m_developDelay.setInterval(500);
    connect(&m_developDelay, &QTimer::timeout, this, &ImageEditor::startPendingDevelopment);
    m_annotationDebounce.setSingleShot(true);
    m_annotationDebounce.setInterval(450);
    connect(&m_annotationDebounce, &QTimer::timeout, this, &ImageEditor::flushPendingAnnotations);
    connect(&m_sidecarDebounce, &QTimer::timeout,
            this, &ImageEditor::saveCurrentSidecar);
    m_detail = std::make_unique<DetailView>(static_cast<DetailView::Host &>(*this), *m_provider, m_tasks,
        std::shared_ptr<ImageCacheController>(m_taskResources, &m_taskResources->cache));
    connect(m_detail.get(), &DetailView::changed, this, &ImageEditor::detailChanged);
    connect(m_detail.get(), &DetailView::tilesChanged, this, &ImageEditor::detailTilesChanged);

    const auto cache = std::shared_ptr<ImageCacheController>(m_taskResources, &m_taskResources->cache);
    m_objectPicker = std::make_unique<ObjectPicker>(static_cast<ImageToolHost &>(*this), m_tasks, cache);
    m_maskRefiner = std::make_unique<MaskRefiner>(static_cast<ImageToolHost &>(*this), m_tasks, cache);
    connect(m_objectPicker.get(), &ObjectPicker::changed, this, &ImageEditor::objectSelectionChanged);
    connect(m_maskRefiner.get(), &MaskRefiner::changed, this, &ImageEditor::maskRefinementChanged);
    connect(m_objectPicker.get(), &ObjectPicker::activityChanged, this, &ImageEditor::refreshAiActivity);
    connect(m_maskRefiner.get(), &MaskRefiner::activityChanged, this, &ImageEditor::refreshAiActivity);
    connect(&m_renderWatcher, &QFutureWatcher<RenderChain::Preview>::finished, this, &ImageEditor::previewRendered);

    connect(&m_batchApplyWatcher, &QFutureWatcher<BatchResult>::finished, this, &ImageEditor::batchApplied);
    connect(&m_duplicateWatcher, &QFutureWatcher<FileDuplication::Result>::finished, this, &ImageEditor::duplicated);
    // The open photo's signature follows its recipe: opened, undone, redone or reset.
    connect(this, &ImageEditor::historyChanged, this, &ImageEditor::signatureChanged);
    connect(this, &ImageEditor::hasImageChanged, this, &ImageEditor::signatureChanged);
    connect(&m_batchExportWatcher, &QFutureWatcher<BatchResult>::progressValueChanged, this, &ImageEditor::batchExportProgressed);
    connect(&m_batchExportWatcher, &QFutureWatcher<BatchResult>::finished, this, &ImageEditor::batchExported);

    connect(&m_exportWatcher, &QFutureWatcher<ExportResult>::finished, this, &ImageEditor::exported);

    // Decoding (especially RAW demosaicing) can take seconds on large files;
    // running it as a task keeps the UI thread responsive, as rendering and export.
    connect(&m_loadWatcher, &QFutureWatcher<LoadResult>::finished, this, &ImageEditor::loadFinished);
}


// Shows the camera's embedded preview while the development runs.
void ImageEditor::embeddedPreviewReady()
{
    EmbeddedPreview preview;
    try { preview = Tasks::takeResult(m_embeddedWatcher.future()); } catch (...) { /* optional interim view */ }
    // Only while that very photo waits for its development: a fast cache hit wins.
    if (preview.file == m_currentFile.toLocalFile())
        showEmbeddedPreview(preview.image);
}

void ImageEditor::showEmbeddedPreview(const QImage &preview)
{
    if (preview.isNull() || photoDeveloped())
        return;
    if (!m_embeddedPreview) {
        m_restorePreview = m_provider->image();
        m_restoreOriginal = m_provider->originalImage();
        m_restoreImageSource = m_imageSource;
        m_restoreOriginalSource = m_originalImageSource;
    }
    m_embeddedPreview = true;
    m_provider->setImages(preview, preview);
    ++m_embeddedSerial;
    m_imageSource = QStringLiteral("image://editor/preview?embedded=%1").arg(m_embeddedSerial);
    m_originalImageSource = QStringLiteral("image://editor/original?embedded=%1").arg(m_embeddedSerial);
    m_histogram.clear();
    setStatusMessage(m_pendingFile.isEmpty() ? tr("Aperçu du boîtier affiché. IPR développe le RAW…")
                                             : tr("Aperçu affiché. IPR développe la photo dès que vous vous y arrêtez."));
    emit histogramChanged();
    emit previewChanged();
}

namespace {
QString removedOutsideIpr(const QString &file)
{
    return ImageEditor::tr("« %1 » a été supprimée, déplacée ou renommée hors d'IPR.")
        .arg(QFileInfo(file).fileName());
}
}

// Forgets photos removed from the folder, and says when the open one went.
void ImageEditor::filesRemoved(const QStringList &files)
{
    bool deselected = false;
    for (const QString &file : files) {
        // Selection keys are canonical (selectionKey); a removed file no longer
        // resolves, its folder still does (a symbolic link, macOS's /var).
        const QFileInfo info(file);
        const QString folder = QFileInfo(info.absolutePath()).canonicalFilePath();
        const QString key = folder.isEmpty() ? info.absoluteFilePath() : QDir(folder).filePath(info.fileName());
        deselected = m_selectedImageKeys.remove(key) || deselected;
        // The pixels stay on screen; saving its settings will fail until it comes back.
        if (m_displayedFile.isLocalFile() &&
            QFileInfo(m_displayedFile.toLocalFile()).absoluteFilePath() == QFileInfo(file).absoluteFilePath())
            setStatusMessage(removedOutsideIpr(file));
    }
    if (deselected)
        emit selectionChanged();
}

// Reports a wait for memory, and pauses or resumes the prefetch.
void ImageEditor::memoryChanged()
{
    emit decodedImageCacheChanged();
    const auto stats = m_decodedImageCache.statistics();
    constexpr double GiB = 1024.0 * 1024.0 * 1024.0;
    if (stats.waitingRequests) {
        m_memoryWaitMessage = tr("En attente de libération de mémoire : %1 Gio requis, %2 Gio disponibles. "
            "Images anciennes déchargées ; fermer d'autres applications si l'attente persiste.")
            .arg(stats.waitingBytes / GiB, 0, 'f', 1).arg(stats.admissibleBytes / GiB, 0, 'f', 1);
        setStatusMessage(m_memoryWaitMessage);
    } else if (!m_memoryWaitMessage.isEmpty()) {
        if (m_statusMessage == m_memoryWaitMessage) setStatusMessage(tr("Mémoire libérée. IPR reprend le traitement."));
        m_memoryWaitMessage.clear();
    }
    if (stats.pressure) {
        m_prefetch->suspend();
        m_previewAhead->clear();
        dropCameraDetail();
    } else if (m_prefetch->suspended() && !busy()) {
        m_prefetch->resume(); schedulePrefetch();
    }
}

// Publishes the preview, its original and histogram, then renders again if asked.
void ImageEditor::previewRendered()
{
    RenderChain::Preview rendered;
    try { rendered = Tasks::takeResult(m_renderWatcher.future()); }
    catch (...) { rendered.error = tr("Le rendu a été interrompu. Relancez le traitement si nécessaire."); }
    if (!rendered.error.isEmpty() && m_activeRevision == m_requestedRevision)
        reportNewError(rendered.error);
    // Within a gesture a preview shows although the hand has moved on since: the next one is on its way.
    const bool current = m_activeRevision == m_requestedRevision;
    const bool onTheWay = m_edit.inGesture() && m_renderGeneration == m_sourceGeneration && !m_loadWatcher.isRunning();
    if ((current || onTheWay) && !rendered.preview.isNull()) {
        // Publish the pair together. The neutral baseline is encoded only
        // once per decoded source, never on each slider change.
        const QImage original = rendered.originalPreview.isNull()
            ? m_provider->originalImage() : rendered.originalPreview;
        m_provider->setImages(rendered.preview, original);
        if (!rendered.originalPreview.isNull()) {
            m_originalImageSource = QStringLiteral("image://editor/original?revision=%1")
                                        .arg(m_activeRevision);
            m_originalGeometry = rendered.originalGeometry;
            m_originalWholeCanvas = rendered.originalWholeCanvas;
        }
        m_imageSource = QStringLiteral("image://editor/preview?revision=%1")
                            .arg(m_activeRevision);
        m_histogram = rendered.histogram;
        emit previewChanged();
        emit histogramChanged();
        m_detail->refresh();
        if (current && rendered.retouchesNotDone > 0)
            reportNewError(tr("%n retouche(s) laissée(s) sans effet : la zone est trop grande pour être reconstruite, ou sa source sort de l'image.", nullptr, rendered.retouchesNotDone));
    }

    if (m_renderPending) {
        m_renderPending = false;
        startRender();
    } else {
        refreshBusyState();
        if (!busy()) schedulePrefetch();
    }
}

// Ends an application of the recipe to the selection.
void ImageEditor::batchApplied()
{
    BatchResult result;
    try { result = Tasks::takeResult(m_batchApplyWatcher.future()); }
    catch (...) { result.failed.append(tr("traitement interrompu")); }
    const int written = result.written;
    finishBatch(result, m_batchApplication == BatchApplication::SignatureAdded
                            ? tr("Signature ajoutée à %n image(s).", nullptr, written)
                        : m_batchApplication == BatchApplication::SignatureRemoved
                            ? tr("Signature retirée de %n image(s).", nullptr, written)
                        : m_batchApplication == BatchApplication::Preset
                            ? tr("Préréglage « %1 » appliqué à %n image(s).", nullptr, written).arg(m_batchPresetName)
                            : tr("Réglages appliqués à %n image(s).", nullptr, written));
    m_batchApplication = BatchApplication::Adjustments;
    m_batchApplying = false;
    emit batchApplyChanged();
}

// Shows how far a batch export went.
void ImageEditor::batchExportProgressed(int done)
{
    m_batchExportDone = done;
    setStatusMessage(tr("Export par lot : %1 / %2…").arg(done).arg(m_batchExportTotal));
    emit batchExportChanged();
}

// Ends a batch export.
void ImageEditor::batchExported()
{
    BatchResult result;
    try { result = Tasks::takeResult(m_batchExportWatcher.future()); }
    catch (...) { result.failed.append(tr("traitement interrompu")); }
    finishBatch(result, result.cancelled
        ? tr("Export par lot annulé : %n image(s) exportée(s).", nullptr, result.written)
        : tr("Export par lot terminé : %n image(s) exportée(s).", nullptr, result.written));
    m_batchExportCancel.reset();
    m_batchExporting = false;
    const bool destination = std::exchange(m_destinationBatchExport, false);
    emit batchExportChanged();
    if (!busy()) schedulePrefetch();
    if (destination)
        emit destinationExported(result.writtenPaths.value(0), result.failed.value(0));
}

// Reports the export of the open photo.
void ImageEditor::exported()
{
    ExportResult result;
    try { result = Tasks::takeResult(m_exportWatcher.future()); }
    catch (...) { result = {false, tr("Échec de l'export : ressources insuffisantes ou traitement interrompu.")}; }
    if (result.success)
        setStatusMessage(result.message);
    else
        reportError(result.message);
    const bool destination = std::exchange(m_destinationPhotoExport, false);
    refreshBusyState();
    if (!busy()) schedulePrefetch();
    if (destination)
        emit destinationExported(result.success ? result.path : QString{}, result.success ? QString{} : result.message);
}

// Opens a queued photo instead, drops a superseded result, or applies it.
void ImageEditor::loadFinished()
{
    LoadResult loaded;
    try { loaded = Tasks::takeResult(m_loadWatcher.future()); }
    catch (const std::exception &error) {
        qWarning().noquote() << "IPR opening |" << QString::fromLocal8Bit(error.what());
        loaded.error = tr("IPR n’a pas pu ouvrir cette photo. Le journal indique le motif (Aide > Ouvrir le dossier du journal).");
    }
    catch (...) {
        qWarning().noquote() << "IPR opening | unknown exception";
        loaded.error = tr("IPR n’a pas pu ouvrir cette photo. Le journal indique le motif (Aide > Ouvrir le dossier du journal).");
    }
    if (!m_queuedFile.isEmpty()) {
        const QUrl queued = std::exchange(m_queuedFile, QUrl());
        loadImage(queued);
        return;
    }
    if (!m_pendingFile.isEmpty()) {   // left for another photo: its development waits for a pause
        refreshBusyState();
        startPendingDevelopment();
        return;
    }
    // Consume the result so a completed future cannot retain a second
    // full-resolution pre-DCP buffer after navigation through the LRU.
    if (m_activeLoadRevision != m_requestedLoadRevision) {
        // A newer loadImage() or RAW development call superseded
        // this one while it was decoding; discard the stale result.
        refreshBusyState();
        return;
    }
    applyLoadedImage(std::move(loaded));
}

ImageEditor::~ImageEditor()
{
    m_developDelay.stop();
    flushPendingAnnotations();
    m_prefetch->cancel();
    if (m_loadCancel) m_loadCancel->store(true);
    m_before->drop();
    if (m_batchExportCancel) m_batchExportCancel->store(true);
    // Workers waiting for memory must not delay or deadlock closing.
    m_decodedImageCache.abortWaiting();
    // Final flush, even when the 450 ms debounce has not elapsed yet.
    m_sidecarDebounce.stop();
    // A running export or batch application ends; a stuck task cannot hold the close.
    m_tasks.shutdown();
    if (!m_pendingLoadIsFreshOpen && !m_original.isNull()) {
        // If closed during a RAW edit, persist the last committed base, not a
        // requested profile whose worker result has not yet been published.
        m_raw.cameraProfile = m_appliedRawDevelopment.profile;
        m_raw.profileSha256 = m_appliedRawDevelopment.profileSha256;
        m_raw.manifest = m_appliedRawDevelopment.manifest;
        m_raw.manifestSha256 = m_appliedRawDevelopment.manifestSha256;
        m_raw.normalizationEnabled = m_appliedRawDevelopment.normalizationEnabled;
        m_raw.lensProfile = m_appliedRawDevelopment.lensProfile;
        m_raw.lensProfileSha256 = m_appliedRawDevelopment.lensProfileSha256;
        m_raw.lensProfileResolved = m_appliedRawDevelopment.lensProfileResolved;
        m_raw.lensCorrectionEnabled = m_appliedRawDevelopment.lensCorrectionEnabled;
        m_raw.chromaticAberrationEnabled = m_appliedRawDevelopment.chromaticAberrationEnabled;
    }
    saveCurrentSidecar();
}

QAbstractItemModel *ImageEditor::imageModel()
{
    return &m_imageFilter;
}

void ImageEditor::syncFilmstripPhoto()
{
    const QString file = hasImage() && m_currentFile.isLocalFile() ? m_currentFile.toLocalFile() : QString();
    m_imageFilter.setPinnedFile(file);
    if (!file.isEmpty())
        m_imageModel.setAnnotation(file, {imageRating(), imageColorLabel(), imageFlagged()});
}

QUrl ImageEditor::folder() const
{
    return m_folder;
}

QString ImageEditor::imageSource() const
{
    return m_imageSource;
}

QString ImageEditor::originalImageSource() const
{
    return m_originalImageSource;
}

QString ImageEditor::statusMessage() const
{
    return m_statusMessage;
}

bool ImageEditor::hasImage() const
{
    return !m_original.isNull();
}

bool ImageEditor::busy() const
{
    return m_busy;
}

QVariantList ImageEditor::histogram() const
{
    return m_histogram;
}

PhotoInfo::Facts ImageEditor::photoFacts() const
{
    PhotoInfo::Facts facts;
    facts.file = m_currentFile.toLocalFile();
    facts.displayedFile = m_displayedFile.toLocalFile();
    if (!m_original.isNull())
        facts.fullSize = m_fullSize;
    facts.metadata = m_sourceMetadata;
    facts.provenance = m_importProvenance;
    facts.importWarnings = m_importWarnings;
    facts.cameraProfileName = RawSelection::profileName(m_raw, m_sourceMetadata);
    facts.colorProfile = m_original.sourceProfile;
    facts.rating = imageRating();
    facts.colorLabel = imageColorLabel();
    facts.flagged = imageFlagged();
    return facts;
}

QString ImageEditor::imageInfo() const
{
    return PhotoInfo::summary(photoFacts());
}

QVariantMap ImageEditor::imageDetails() const
{
    return PhotoInfo::details(photoFacts());
}

int ImageEditor::imageRating() const
{
    const auto metadata = m_userImageMetadata.constFind(currentFileKey());
    return metadata != m_userImageMetadata.cend() && metadata->ratingSet ? metadata->rating
           : photoDeveloped()                                            ? m_sourceMetadata.rating
                                                                         : 0;
}

QString ImageEditor::imageColorLabel() const
{
    const auto metadata = m_userImageMetadata.constFind(currentFileKey());
    return metadata != m_userImageMetadata.cend() && metadata->colorLabelSet ? metadata->colorLabel
           : photoDeveloped()                                                ? m_sourceMetadata.colorLabel
                                                                             : QString();
}

bool ImageEditor::imageFlagged() const
{
    const auto metadata = m_userImageMetadata.constFind(currentFileKey());
    return metadata != m_userImageMetadata.cend() && metadata->flagged;
}

qulonglong ImageEditor::decodedImageCacheBudgetBytes() const
{
    return m_decodedImageCache.budgetBytes();
}

qulonglong ImageEditor::decodedImageCacheSizeBytes() const
{
    return m_decodedImageCache.sizeBytes();
}

int ImageEditor::decodedImageCacheEntryCount() const
{
    return static_cast<int>(m_decodedImageCache.count());
}

QVariantMap ImageEditor::memoryCacheStatus() const
{
    const auto s = m_decodedImageCache.statistics();
    return {{"availableBytes", QVariant::fromValue(s.memory.availableBytes)},
        {"totalBytes", QVariant::fromValue(s.memory.totalBytes)},
        {"reservedBytes", QVariant::fromValue(s.reservedBytes)},
        {"pressure", s.pressure}, {"available", s.memory.valid},
        {"hits", QVariant::fromValue(s.hits)}, {"misses", QVariant::fromValue(s.misses)}};
}

int ImageEditor::selectedImageCount() const
{
    return static_cast<int>(m_selectedImageKeys.size());
}

QStringList ImageEditor::selectedImageUrls() const
{
    QStringList urls;
    urls.reserve(m_selectedImageKeys.size());
    for (const QString &fileName : m_selectedImageKeys)
        urls.append(QUrl::fromLocalFile(fileName).toString());
    return urls;
}

QVariantList ImageEditor::cameraProfiles() const
{
    return RawSelection::cameraProfiles(m_raw, usableCameraProfiles());
}

// Those found when the photo was decoded, and the user's own as they are now: a photo kept in memory
// does not know the profile added since.
QStringList ImageEditor::usableCameraProfiles() const
{
    QStringList paths;
    for (const QString &path : m_sourceMetadata.availableDcpProfiles)
        if (QFileInfo::exists(path))
            paths.append(path);
    if (rawImage())
        paths += CameraProfileLibrary::own(m_sourceMetadata.cameraMake, m_sourceMetadata.cameraModel);
    paths.removeDuplicates();
    return paths;
}

QString ImageEditor::importCameraProfile(const QUrl &file)
{
    if (!rawImage())
        return tr("Ouvrez d’abord un RAW du boîtier concerné.");
    QString error;
    const QString path = CameraProfileLibrary::add(file.toLocalFile(), m_sourceMetadata.cameraMake, m_sourceMetadata.cameraModel, &error);
    if (!path.isEmpty())
        takeNewCameraProfile(path);
    return error;
}

QString ImageEditor::createCameraProfile(const QString &style, const QString &name, int contrast, int saturation)
{
    if (!rawImage())
        return tr("Ouvrez d’abord un RAW du boîtier concerné.");
    QString error;
    const QString path = CameraProfileLibrary::create(style, {name, contrast, saturation}, m_sourceMetadata.cameraMake, m_sourceMetadata.cameraModel, &error);
    if (!path.isEmpty())
        takeNewCameraProfile(path);
    return error;
}

void ImageEditor::takeNewCameraProfile(const QString &path)
{
    setCameraProfile(path);
    emit rawDevelopmentChanged();   // also when the editor is busy and the photo keeps its profile
}

bool ImageEditor::removeCameraProfile(const QString &path)
{
    if (path == m_raw.cameraProfile || !CameraProfileLibrary::remove(path))
        return false;
    emit rawDevelopmentChanged();
    return true;
}

bool ImageEditor::rawImage() const
{
    return hasImage() && m_importCapabilities.cameraDevelopment;
}

bool ImageEditor::rawProfileFastPathAvailable() const
{
    return rawImage() && m_importCapabilities.profileWithoutRedecode && !m_raw.normalizationEnabled && m_dcpSource && !m_dcpSource->cameraRgb.empty()
        && m_dcpSource->lensCorrectionEnabled == m_raw.lensCorrectionEnabled
        && m_dcpSource->chromaticAberrationEnabled == m_raw.chromaticAberrationEnabled
        && m_dcpSource->metadata.lcpPath == m_raw.lensProfile
        && m_dcpSource->metadata.lcpSha256 == RawSelection::digest(m_raw.lensProfile);
}

void ImageEditor::resetRawDevelopment()
{
    if (busy() || !rawImage()) return;
    m_raw.cameraProfile.clear();
    m_raw.profileSha256.clear();
    m_raw.manifest.clear();
    m_raw.manifestSha256.clear();
    m_raw.normalizationEnabled = false;
    m_raw.warning.clear();
    reloadRawDevelopment();
}

QString ImageEditor::rawNormalizationManifest() const
{
    return RawSelection::manifest(m_raw);
}

void ImageEditor::setLensCorrectionEnabled(bool enabled)
{
    if (busy() || !rawImage() || enabled == m_raw.lensCorrectionEnabled) return;
    m_raw.lensCorrectionEnabled = enabled;
    reloadRawDevelopment();
}

void ImageEditor::setChromaticAberrationEnabled(bool enabled)
{
    if (busy() || !rawImage() || enabled == m_raw.chromaticAberrationEnabled) return;
    m_raw.chromaticAberrationEnabled = enabled;
    reloadRawDevelopment();
}

void ImageEditor::searchLensProfile()
{
    if (busy() || !rawImage()) return;
    LensSource::sourcesChanged();
    m_raw.lensProfile.clear();
    m_raw.lensProfileSha256.clear();
    m_raw.lensProfileResolved = false;
    m_raw.warning.clear();
    reloadRawDevelopment();
}

QString ImageEditor::opticalDevelopmentStatus() const
{
    return RawSelection::opticalStatus(m_raw, m_sourceMetadata, rawImage());
}

QString ImageEditor::rawDevelopmentStatus() const
{
    return RawSelection::developmentStatus(m_raw, m_sourceMetadata, hasImage());
}

void ImageEditor::reloadRawDevelopment()
{
    emit rawDevelopmentChanged();
    if (!m_currentFile.isLocalFile() || m_original.isNull())
        return;
    const auto path = m_currentFile.toLocalFile();
    if (RawDecoder::supportedExtensions().contains(QFileInfo(path).suffix().toLower()))
        beginLoad(path, QFileInfo(path).suffix().toLower(), false);
}

void ImageEditor::setCameraProfile(const QString &path)
{
    if (busy() || path == m_raw.cameraProfile ||
        (!path.isEmpty() && !usableCameraProfiles().contains(path)))
        return;
    m_raw.cameraProfile = path;
    m_raw.profileSha256 = RawSelection::digest(path);
    m_raw.warning.clear();
    reloadRawDevelopment();
}

void ImageEditor::setRawNormalizationEnabled(bool enabled)
{
    if (busy() || enabled == m_raw.normalizationEnabled)
        return;
    m_raw.normalizationEnabled = enabled;
    reloadRawDevelopment();
}

void ImageEditor::setRawNormalizationManifest(const QUrl &file)
{
    if (busy() || !file.isLocalFile())
        return;
    const QFileInfo info(file.toLocalFile());
    if (!info.isFile() || info.size() > 1024 * 1024) {
        reportError(tr("Choisissez un fichier de calibration valide de 1 Mio maximum."));
        return;
    }
    m_raw.manifest = info.absoluteFilePath();
    m_raw.manifestSha256 = RawSelection::digest(m_raw.manifest);
    m_raw.warning.clear();
    if (m_raw.normalizationEnabled)
        reloadRawDevelopment();
    else {
        m_appliedRawDevelopment = rawDevelopmentRecipe();
        scheduleSidecarSave();
        emit rawDevelopmentChanged();
    }
}

QUrl ImageEditor::defaultExportFile(const QString &format, const QUrl &previousTarget) const
{
    if (!m_currentFile.isLocalFile())
        return {};

    const QString suffix = ImageExporter::suffix(ImageExporter::normalizedFormat(format));
    if (suffix.isEmpty())
        return {};

    const QFileInfo source(m_currentFile.toLocalFile());
    const QString baseName = source.completeBaseName().isEmpty()
                                 ? QStringLiteral("image")
                                 : source.completeBaseName();
    QDir destination = source.dir();
    if (!previousTarget.isEmpty()) {
        const QString previousPath = ImageExporter::localPath(previousTarget);
        if (previousPath.isEmpty())
            return {};
        destination = QFileInfo(previousPath).dir();
    }
    return QUrl::fromLocalFile(ImageExporter::availablePath(destination.filePath(
        baseName + QStringLiteral("-IPR.") + suffix)));
}

QVariantList ImageEditor::toneCurve(int channel) const
{
    if (channel < LuminanceCurve || channel > BlueCurve)
        return {};

    const QVector<ToneCurvePoint> &curve =
        m_edit.settings().toneCurves[static_cast<size_t>(channel)];
    QVariantList points;
    points.reserve(curve.size() + 2);
    if (curve.isEmpty()) {
        points.append(QVariantMap{{QStringLiteral("x"), 0.0},
                                  {QStringLiteral("y"), 0.0}});
        points.append(QVariantMap{{QStringLiteral("x"), 1.0},
                                  {QStringLiteral("y"), 1.0}});
        return points;
    }
    for (const ToneCurvePoint &point : curve) {
        points.append(QVariantMap{{QStringLiteral("x"), point.x},
                                  {QStringLiteral("y"), point.y}});
    }
    return points;
}

double ImageEditor::toneCurveValue(const QVariantList &points, double x) const
{
    QVector<ToneCurvePoint> curve;
    curve.reserve(points.size());
    for (const QVariant &value : points) {
        const QVariantMap point = value.toMap();
        curve.append({point.value(QStringLiteral("x")).toFloat(), point.value(QStringLiteral("y")).toFloat()});
    }
    std::sort(curve.begin(), curve.end(), [](const ToneCurvePoint &a, const ToneCurvePoint &b) { return a.x < b.x; });
    return curve.isEmpty() ? x : ToneCurve::evaluate(curve, float(x));
}

void ImageEditor::setToneCurve(int channel, const QVariantList &points)
{
    if (channel < LuminanceCurve || channel > BlueCurve)
        return;

    QVector<ToneCurvePoint> received;
    received.reserve(points.size());
    for (const QVariant &value : points) {
        const QVariantMap point = value.toMap();
        bool xOk = false;
        bool yOk = false;
        const float x = point.value(QStringLiteral("x")).toFloat(&xOk);
        const float y = point.value(QStringLiteral("y")).toFloat(&yOk);
        if (xOk && yOk)
            received.append({x, y});
    }
    // The end points are the curve's own (raised black, clipped whites).
    m_edit.settings().toneCurves[static_cast<size_t>(channel)] = ToneCurve::normalized(std::move(received));
    emit toneCurveChanged(channel);
    scheduleRender();
}

void ImageEditor::resetToneCurve(int channel)
{
    if (channel < LuminanceCurve || channel > BlueCurve)
        return;
    m_edit.settings().toneCurves[static_cast<size_t>(channel)].clear();
    emit toneCurveChanged(channel);
    scheduleRender();
}

void ImageEditor::resetToneCurves()
{
    for (int channel = LuminanceCurve; channel <= BlueCurve; ++channel)
        m_edit.settings().toneCurves[static_cast<size_t>(channel)].clear();
    emit toneCurvesReset();
    scheduleRender();
}

void ImageEditor::openFolder(const QUrl &folder)
{
    if (!folder.isLocalFile()) {
        reportError(tr("Le dossier sélectionné n'est pas un dossier local."));
        return;
    }

    if (m_thumbnailProvider)
        m_thumbnailProvider->setActiveFiles({});
    m_folder = folder;
    m_previewAhead->clear();
    m_imageModel.setFolder(folder);
    emit folderChanged();
    setStatusMessage(tr("%n image(s) trouvée(s) dans %1.", nullptr, m_imageModel.count())
                         .arg(folder.toLocalFile()));
}

void ImageEditor::openImage(const QUrl &fileUrl)
{
    if (!fileUrl.isLocalFile()) {
        reportError(tr("Le fichier sélectionné n'est pas local."));
        return;
    }

    const QFileInfo fileInfo(fileUrl.toLocalFile());
    if (!fileInfo.exists() || !fileInfo.isFile()) {
        reportError(tr("Le fichier a été déplacé ou supprimé. Choisissez-le de nouveau."));
        return;
    }

    // Opening a single image always rebuilds the filmstrip from its parent
    // folder, so the selected file becomes part of the same navigation flow.
    openFolder(QUrl::fromLocalFile(fileInfo.absolutePath()));
    loadImage(fileUrl);
}

QString ImageEditor::thumbnailSource(const QUrl &fileUrl, int displayRevision) const
{
    if (!fileUrl.isLocalFile())
        return {};
    // The revision makes QML ask again for a thumbnail converted for another monitor.
    return QStringLiteral("image://thumbnail/") +
           QString::fromLatin1(QUrl::toPercentEncoding(fileUrl.toLocalFile())) +
           (displayRevision > 0 ? QStringLiteral("?display=%1").arg(displayRevision) : QString());
}

void ImageEditor::setDisplayProfile(std::shared_ptr<const DisplayColor::Profile> profile)
{
    const QByteArray before = m_display ? m_display->identity() : QByteArray();
    const QByteArray after = profile ? profile->identity() : QByteArray();
    m_display = std::move(profile);
    if (m_provider) m_provider->setDisplayProfile(m_display);
    if (m_thumbnailProvider) m_thumbnailProvider->setDisplayProfile(m_display);
    if (before == after)
        return;
    ++m_displayRevision;
    emit displayRevisionChanged();
    if (m_original.isNull())
        return;
    // The preview and the original are rendered again for this monitor; the zoom follows, its
    // images being keyed by the profile.
    m_originalImageSource.clear();
    scheduleRender();
    m_detail->refresh();
}

void ImageEditor::setThumbnailWindow(int firstVisible, int lastVisible,
                                     int prefetchCount)
{
    if (!m_thumbnailProvider)
        return;

    const int count = m_imageFilter.count();
    if (count == 0 || lastVisible < firstVisible) {
        m_thumbnailProvider->setActiveFiles({});
        return;
    }

    const int margin = std::max(0, prefetchCount);
    const int first = std::max(0, firstVisible - margin);
    const int last = std::min(count - 1, lastVisible + margin);
    m_thumbnailProvider->setActiveFiles(m_imageFilter.localFiles(first, last));
}

void ImageEditor::setImageRating(int rating)
{
    annotate([rating](UserImageMetadata &metadata) {
        metadata.rating = qBound(0, rating, 5);
        metadata.ratingSet = true;
    });
}

void ImageEditor::setImageColorLabel(const QString &colorLabel)
{
    annotate([&colorLabel](UserImageMetadata &metadata) {
        metadata.colorLabel = colorLabel;
        metadata.colorLabelSet = true;
    });
}

void ImageEditor::setImageFlagged(bool flagged)
{
    annotate([flagged](UserImageMetadata &metadata) { metadata.flagged = flagged; });
}

// A developed photo saves its annotations with its settings; a photo shown by its preview only
// keeps them until it is left, developed or the application closes, or after a short pause.
void ImageEditor::annotate(const std::function<void(UserImageMetadata &)> &change)
{
    if (m_currentFile.isEmpty())
        return;
    const QString key = currentFileKey();
    change(m_userImageMetadata[key]);
    emit imageInfoChanged();
    if (photoDeveloped()) {
        scheduleSidecarSave();
        return;
    }
    m_unsavedAnnotations.insert(key);
    m_annotationDebounce.start();
}

void ImageEditor::flushPendingAnnotations()
{
    m_annotationDebounce.stop();
    for (const QString &key : std::exchange(m_unsavedAnnotations, {})) {
        if (!ExportService::annotateFile(key, m_userImageMetadata.value(key)))
            reportNewError(tr("Échec de l’enregistrement de la note de « %1 » : vérifiez les permissions du dossier.")
                               .arg(QFileInfo(key).fileName()));
    }
}

bool ImageEditor::photoDeveloped() const
{
    return !m_original.isNull() && m_currentFile == m_displayedFile && m_pendingFile.isEmpty() &&
           !(m_pendingLoadIsFreshOpen && m_loadWatcher.isRunning());
}

void ImageEditor::showPendingPhoto(const QUrl &fileUrl)
{
    flushPendingAnnotations();   // those of the photo left
    m_pendingFile = fileUrl;
    m_currentFile = fileUrl;
    m_provider->setUrl(fileUrl);
    const QString key = currentFileKey();
    if (const std::optional<UserImageMetadata> saved = Sidecar::readMetadata(key))
        m_userImageMetadata.insert(key, *saved);
    else
        m_userImageMetadata.remove(key);
    refreshBusyState();
    setStatusMessage(tr("Aperçu de %1…").arg(QFileInfo(key).fileName()));
    startEmbeddedPreview(fileUrl.toLocalFile());
    emit imageInfoChanged();
}

// Once the user has paused on the photo and the development left has stopped.
void ImageEditor::startPendingDevelopment()
{
    if (m_pendingFile.isEmpty() || m_developDelay.isActive() || m_loadWatcher.isRunning())
        return;
    const QString fileName = std::exchange(m_pendingFile, QUrl()).toLocalFile();
    beginLoad(fileName, QFileInfo(fileName).suffix().toLower(), true);
}

void ImageEditor::setImageSelected(const QUrl &fileUrl, bool selected)
{
    const QString key = selectionKey(fileUrl);
    if (key.isEmpty())
        return;
    const bool changed = selected ? !m_selectedImageKeys.contains(key)
                                  : m_selectedImageKeys.contains(key);
    if (selected)
        m_selectedImageKeys.insert(key);
    else
        m_selectedImageKeys.remove(key);
    if (changed)
        emit selectionChanged();
}

bool ImageEditor::isImageSelected(const QUrl &fileUrl) const
{
    const QString key = selectionKey(fileUrl);
    return !key.isEmpty() && m_selectedImageKeys.contains(key);
}

void ImageEditor::clearImageSelection()
{
    if (m_selectedImageKeys.isEmpty())
        return;
    m_selectedImageKeys.clear();
    emit selectionChanged();
}

bool ImageEditor::asShotWhiteBalance() const
{
    return m_edit.settings().tint == 0 && m_edit.settings().temperature ==
        static_cast<int>(std::lround(m_original.referenceWhiteBalanceKelvin.value_or(5200.0)));
}

void ImageEditor::applyAdjustmentsToSelection()
{
    if (m_selectedImageKeys.isEmpty() || m_currentFile.isEmpty() ||
        !hasImage() || busy() || embeddedPreview() || batchApplying() || batchExporting())
        return;
    // The open image already holds these settings: save them now, the others in the background.
    QStringList targets;
    bool current = false;
    for (const QString &fileName : std::as_const(m_selectedImageKeys)) {
        if (fileName == currentFileKey()) current = true;
        else targets.append(fileName);
    }
    targets.sort();
    if (current) {
        m_sidecarDebounce.stop();
        if (!saveCurrentSidecar()) current = false;
    }
    QHash<QString, UserImageMetadata> annotations;
    for (const QString &fileName : std::as_const(targets))
        annotations.insert(fileName, m_userImageMetadata.value(fileName));
    setStatusMessage(tr("Application des réglages à %n image(s)…", nullptr, int(targets.size()) + int(current)));
    m_batchApplyWatcher.setFuture(m_tasks.submit<BatchResult>(
        QStringLiteral("batchApply"), Tasks::Priority::Foreground,
        [targets, settings = m_edit.settings(), asShot = asShotWhiteBalance(), annotations, current](Tasks::Context &) {
            BatchResult result = ExportService::applyToFiles(targets, settings, asShot, annotations);
            result.written += int(current);
            return result;
        }).future);
    m_batchApplying = true;
    emit batchApplyChanged();
}

QVariantMap ImageEditor::signature() const
{
    const PhotoSignature::Mark mark = hasImage() ? m_edit.settings().signature : PhotoSignature::Mark{};
    const std::optional<PhotoSignature::Style> shown =
        hasImage() ? PhotoSignature::effective(mark, m_automaticSignature) : std::nullopt;
    QVariantMap values = shown ? PhotoSignature::toVariant(*shown) : QVariantMap{};
    values.insert(QStringLiteral("visible"), shown.has_value());
    values.insert(QStringLiteral("state"),
                  mark.state == PhotoSignature::State::Applied   ? QStringLiteral("applied")
                  : mark.state == PhotoSignature::State::Removed ? QStringLiteral("removed")
                                                                  : QStringLiteral("automatic"));
    return values;
}

void ImageEditor::setAutomaticSignature(const ExportService::AutomaticSignature &signature)
{
    m_automaticSignature = signature;
    emit signatureChanged();
}

void ImageEditor::applySignature(const QStringList &files, const QVariantMap &style)
{
    PhotoSignature::Mark mark;
    mark.state = PhotoSignature::State::Applied;
    mark.style = PhotoSignature::fromVariant(style);
    if (!PhotoSignature::drawable(mark.style)) {
        reportError(tr("Écrivez le texte de la signature avant de l’ajouter."));
        return;
    }
    markSignature(files, mark);
}

void ImageEditor::removeSignature(const QStringList &files)
{
    PhotoSignature::Mark mark;
    mark.state = PhotoSignature::State::Removed;
    markSignature(files, mark);
}

// The open photo takes the mark as a step of its history; the other files in the background.
void ImageEditor::markSignature(const QStringList &files, const PhotoSignature::Mark &mark)
{
    if (batchApplying() || batchExporting()) {
        reportError(tr("Attendez la fin du traitement de la sélection en cours."));
        return;
    }
    const QString current = hasImage() ? currentFileKey() : QString();
    QStringList targets;
    bool includesCurrent = false;
    for (const QString &file : files) {
        const QUrl url = file.contains(QStringLiteral("://")) ? QUrl(file) : QUrl::fromLocalFile(file);
        const QString key = selectionKey(url);
        if (key.isEmpty() || targets.contains(key)) continue;
        if (key == current) includesCurrent = true;
        else targets.append(key);
    }
    if (includesCurrent && !historyEditable()) {
        reportError(tr("Attendez la fin du développement de la photo ouverte."));
        return;
    }
    if (targets.isEmpty() && !includesCurrent)
        return;
    const bool added = mark.state == PhotoSignature::State::Applied;
    if (includesCurrent && !(m_edit.settings().signature == mark)) {
        m_edit.settings().signature = mark;
        scheduleSidecarSave();
        emit signatureChanged();
    }
    if (targets.isEmpty()) {
        setStatusMessage(added ? tr("Signature ajoutée à la photo.") : tr("Signature retirée de la photo."));
        return;
    }
    targets.sort();
    QHash<QString, UserImageMetadata> annotations;
    for (const QString &fileName : std::as_const(targets))
        annotations.insert(fileName, m_userImageMetadata.value(fileName));
    m_batchApplication = added ? BatchApplication::SignatureAdded : BatchApplication::SignatureRemoved;
    setStatusMessage(added ? tr("Ajout de la signature à %n image(s)…", nullptr, int(targets.size()) + int(includesCurrent))
                           : tr("Retrait de la signature de %n image(s)…", nullptr, int(targets.size()) + int(includesCurrent)));
    m_batchApplyWatcher.setFuture(m_tasks.submit<BatchResult>(
        QStringLiteral("batchSignature"), Tasks::Priority::Foreground,
        [targets, mark, annotations, includesCurrent](Tasks::Context &) {
            BatchResult result = ExportService::markFiles(targets, mark, annotations);
            result.written += int(includesCurrent);
            return result;
        }).future);
    m_batchApplying = true;
    emit batchApplyChanged();
}

void ImageEditor::setPresetLibrary(PresetLibrary *library)
{
    m_presets = library;
}

bool ImageEditor::applyPresetToPhoto(const Preset::Document &preset)
{
    const std::optional<Settings> applied = Preset::applied(preset, m_edit.settings());
    if (!applied) {
        reportError(tr("Le préréglage « %1 » contient des valeurs illisibles.").arg(preset.name));
        return false;
    }
    m_edit.settings() = *applied;
    emit toneCurvesReset();
    emit adjustmentsReset(static_cast<int>(std::lround(m_original.referenceWhiteBalanceKelvin.value_or(5200.0))), 0);
    emit pointColorsChanged();
    scheduleRender();
    return true;
}

// The open photo takes the preset at once, as one step of its history; the other files in the background.
void ImageEditor::applyPreset(const QString &id, const QStringList &files)
{
    const std::optional<Preset::Document> preset = m_presets ? m_presets->preset(id) : std::nullopt;
    if (!preset) {
        reportError(tr("Ce préréglage n’existe plus."));
        return;
    }
    if (batchApplying() || batchExporting()) {
        reportError(tr("Attendez la fin du traitement de la sélection en cours."));
        return;
    }
    const QString current = hasImage() ? currentFileKey() : QString();
    QStringList targets;
    bool includesCurrent = files.isEmpty() && hasImage();
    for (const QString &file : files) {
        const QUrl url = file.contains(QStringLiteral("://")) ? QUrl(file) : QUrl::fromLocalFile(file);
        const QString key = selectionKey(url);
        if (key.isEmpty() || targets.contains(key)) continue;
        if (key == current) includesCurrent = true;
        else targets.append(key);
    }
    if (includesCurrent && (embeddedPreview() || !historyEditable())) {
        reportError(tr("Attendez la fin du développement de la photo ouverte."));
        return;
    }
    if (includesCurrent && !applyPresetToPhoto(*preset))
        return;
    if (targets.isEmpty()) {
        if (includesCurrent)
            setStatusMessage(tr("Préréglage « %1 » appliqué.").arg(preset->name));
        return;
    }
    targets.sort();
    QHash<QString, UserImageMetadata> annotations;
    for (const QString &fileName : std::as_const(targets))
        annotations.insert(fileName, m_userImageMetadata.value(fileName));
    m_batchApplication = BatchApplication::Preset;
    m_batchPresetName = preset->name;
    setStatusMessage(tr("Application du préréglage « %1 » à %n image(s)…", nullptr,
                        int(targets.size()) + int(includesCurrent)).arg(preset->name));
    m_batchApplyWatcher.setFuture(m_tasks.submit<BatchResult>(
        QStringLiteral("batchPreset"), Tasks::Priority::Foreground,
        [targets, preset = *preset, annotations, includesCurrent](Tasks::Context &) {
            BatchResult result = ExportService::applyPresetToFiles(targets, preset, annotations);
            result.written += int(includesCurrent);
            return result;
        }).future);
    m_batchApplying = true;
    emit batchApplyChanged();
}

QString ImageEditor::createPreset(const QString &name, const QString &category, const QStringList &groups)
{
    if (!m_presets)
        return tr("Les préréglages ne sont pas disponibles.");
    if (!hasImage() || embeddedPreview() || !historyEditable())
        return tr("Ouvrez une photo et attendez son développement pour créer un préréglage de ses réglages.");
    std::vector<Preset::Group> chosen;
    for (const QString &key : groups)
        if (const std::optional<Preset::Group> group = Preset::groupNamed(key))
            chosen.push_back(*group);
    QString error;
    if (m_presets->add(Preset::capture(m_edit.settings(), chosen, name, category), &error).isEmpty())
        return error;
    setStatusMessage(tr("Préréglage « %1 » créé.").arg(name.trimmed()));
    return {};
}

QString ImageEditor::updatePreset(const QString &id)
{
    const std::optional<Preset::Document> preset = m_presets ? m_presets->preset(id) : std::nullopt;
    if (!preset)
        return tr("Ce préréglage n’existe plus.");
    if (!hasImage() || embeddedPreview() || !historyEditable())
        return tr("Ouvrez une photo et attendez son développement pour reprendre ses réglages.");
    const QString error = m_presets->replaceSettings(
        id, Preset::capture(m_edit.settings(), preset->groups, preset->name, preset->category));
    if (error.isEmpty())
        setStatusMessage(tr("Préréglage « %1 » mis à jour avec les réglages de la photo.").arg(preset->name));
    return error;
}

void ImageEditor::finishBatch(const BatchResult &result, const QString &done)
{
    const ExportService::Summary message = ExportService::summary(result, done);
    if (message.error) reportError(message.message);
    else setStatusMessage(message.message);
}

void ImageEditor::exportImages(const QStringList &fileUrls, const QUrl &folder, const QString &format, int quality)
{
    QStringList files;
    for (const QString &url : fileUrls) {
        const QString key = selectionKey(QUrl(url));
        if (!key.isEmpty() && !files.contains(key))
            files.append(key);
    }
    files.sort();
    startBatchExport(files, folder, format, quality);
}

bool ImageEditor::exportSelectionFileForDestination(const QString &file, int quality,
                                                     const std::shared_ptr<QTemporaryDir> &directory)
{
    return directory && directory->isValid()
        && startBatchExport({file}, QUrl::fromLocalFile(directory->path()), QStringLiteral("JPEG"), quality, directory);
}

bool ImageEditor::startBatchExport(const QStringList &files, const QUrl &folder, const QString &format, int quality,
                                   std::shared_ptr<QTemporaryDir> directory)
{
    const QString folderPath = ImageExporter::localPath(folder);
    if (files.isEmpty() || folderPath.isEmpty() || !QFileInfo(folderPath).isDir()) {
        reportError(tr("Choisissez un dossier local pour l'export par lot."));
        return false;
    }
    if (!ImageExporter::supports(format)) {
        reportError(tr("Format d'export non pris en charge : %1").arg(format));
        return false;
    }
    if (batchExporting() || batchApplying() || m_exportWatcher.isRunning()) {
        reportError(tr("Attendez la fin de l’export en cours."));
        return false;
    }
    // Each image is exported with its saved recipe: the open one's must be on disk.
    if (hasImage() && files.contains(currentFileKey())) {
        m_sidecarDebounce.stop();
        saveCurrentSidecar();
    }
    m_destinationBatchExport = bool(directory);
    m_batchExportDone = 0;
    m_batchExportTotal = int(files.size());
    m_batchExportCancel = std::make_shared<std::atomic_bool>(false);
    m_prefetch->cancel();
    setStatusMessage(tr("Export par lot : 0 / %1…").arg(m_batchExportTotal));
    m_batchExportWatcher.setFuture(m_tasks.submit<BatchResult>(
        QStringLiteral("batchExport"), Tasks::Priority::Foreground,
        [files, folderPath, format = ImageExporter::normalizedFormat(format), quality,
         resources = m_taskResources, cancel = m_batchExportCancel, decode = batchDecoder(),
         automatic = m_automaticSignature, directory = std::move(directory)](Tasks::Context &context) {
            Q_UNUSED(directory); // A temporary export owns its directory until the encoder finishes.
            return ExportService::exportFiles(context, files, folderPath, format, quality, &resources->cache, cancel,
                                              decode, automatic);
        }).future);
    m_batchExporting = true;
    emit batchExportChanged();
    return true;
}

void ImageEditor::cancelBatchExport()
{
    if (m_batchExportCancel) m_batchExportCancel->store(true);
}

ExportService::Decoder ImageEditor::batchDecoder() const
{
    return [neural = m_neuralAllowed ? neuralService() : nullptr, neuralError = m_neuralError,
            neuralAllowed = m_neuralAllowed](const QString &fileName, const ImageCacheController::CancelToken &cancel) {
        ExportService::Decoded decoded;
        QString key;
        RawDecoder::Options options = RawSelection::optionsForFile(fileName, &key);
        if (key.isEmpty()) {
            // A pinned profile changed since it was saved: never export with a substitute.
            decoded.error = tr("profil enregistré modifié");
            return decoded;
        }
        options.cancellationRequested = [cancel] { return cancel && cancel->load(); };
        if (neuralAllowed) {
            if (const auto document = Sidecar::read(fileName); document && document->raw.neuralStrength > 0) {
                // A recipe saved with an earlier model takes the installed one, as the editor does.
                options.cfaStageFactory = NeuralDevelopment::Factory{
                    neural, document->raw.neuralStrength/100.0f, neuralError, {}};
            }
        }
        LoadResult loaded = ImageLoading::fromDisk(fileName, options);
        decoded.image = std::move(loaded.image);
        decoded.error = loaded.error;
        decoded.neuralApplied = loaded.neuralApplied;
        decoded.neuralReason = loaded.neuralReason;
        return decoded;
    };
}

QColor ImageEditor::colorMixerTrackColor(int band, int component, int value) const
{
    const ipr::Vec3f colour = ColorMixer::trackColour(band, component, value);
    return QColor::fromRgbF(colour[0], colour[1], colour[2]);
}

QColor ImageEditor::colorGradingDisplayColor(int zone, int hue, int saturation) const
{
    const ipr::Vec3f colour = ColorGrading::displayColour(zone, hue, saturation);
    return QColor::fromRgbF(colour[0], colour[1], colour[2]);
}

QVariantList ImageEditor::pointColors() const
{
    QVariantList points;
    const size_t count = std::min(m_edit.settings().pointColor.count, PointColor::MaxPoints);
    for (size_t i = 0; i < count; ++i) {
        const PointColor::Point &p = m_edit.settings().pointColor.points[i];
        const ipr::Vec3f swatch = WorkingColor::encodedInGamut(WorkingColor::workingToOklab(PointColor::fromHsv(p.source)));
        points.append(QVariantMap{{"colour", QColor::fromRgbF(swatch[0], swatch[1], swatch[2])},
                                  {"hue", p.hueShift}, {"saturation", p.saturationShift},
                                  {"luminance", p.luminanceShift}, {"variance", p.variance}, {"range", p.range}});
    }
    return points;
}

bool ImageEditor::addPointColorAt(qreal x, qreal y)
{
    const ColorPipeline::WorkingImage &source = previewSource();
    if (source.isNull() || m_edit.settings().pointColor.count >= PointColor::MaxPoints)
        return false;
    // The colour entering the point colour: the tones' output the preview keeps,
    // or rendered here when it was not kept, then saturation, vibrance and mixer.
    const double pixelScale = previewPixelScale();
    const ipr::Image tones = RenderChain::tonesOutput(source, m_edit.settings(), pixelScale, &m_renderStageCache);
    if (tones.empty())
        return false;
    // The tones cover the whole canvas; the view may show its crop.
    const ipr::Point2d onCanvas = m_cropEditing ? ipr::Point2d(x, y)
                                               : Geometry::viewToCanvas(m_edit.settings().geometry, {x, y});
    const auto colour = PerceptualColour::colourBeforePointColour(tones, onCanvas.x, onCanvas.y, 2,
                                                                  RenderChain::perceptualParameters(m_edit.settings()));
    if (!colour)
        return false;
    PointColor::Point point;
    point.source = PointColor::toHsv(*colour);
    m_edit.settings().pointColor.points[m_edit.settings().pointColor.count++] = point;
    emit pointColorsChanged();
    scheduleSidecarSave();
    return true;
}

void ImageEditor::setPointColorValue(int index, int component, int value)
{
    if (index < 0 || index >= int(std::min(m_edit.settings().pointColor.count, PointColor::MaxPoints)) ||
        component < 0 || component > 4)
        return;
    PointColor::Point &point = m_edit.settings().pointColor.points[size_t(index)];
    int &target = component == 0 ? point.hueShift : component == 1 ? point.saturationShift
                  : component == 2 ? point.luminanceShift : component == 3 ? point.variance : point.range;
    value = qBound(component == 4 ? 0 : -100, value, 100);
    if (target == value)
        return;
    target = value;
    emit pointColorsChanged();
    scheduleRender();
}

void ImageEditor::setPointColorOverlay(int index)
{
    index = index >= 0 && index < int(std::min(m_edit.settings().pointColor.count, PointColor::MaxPoints)) ? index : -1;
    if (m_pointColorOverlay == index)
        return;
    m_pointColorOverlay = index;
    emit pointColorOverlayChanged();
    scheduleRender();
}

void ImageEditor::removePointColor(int index)
{
    PointColor::Parameters &points = m_edit.settings().pointColor;
    if (index < 0 || index >= int(std::min(points.count, PointColor::MaxPoints)))
        return;
    std::move(points.points.begin() + index + 1, points.points.begin() + points.count, points.points.begin() + index);
    points.points[--points.count] = {};
    emit pointColorsChanged();
    scheduleRender();
}

int ImageEditor::colorMixerValue(int band, int component) const
{
    if (band < 0 || band >= static_cast<int>(m_edit.settings().mixerHue.size()))
        return 0;
    if (component == 0)
        return m_edit.settings().mixerHue[static_cast<size_t>(band)];
    if (component == 1)
        return m_edit.settings().mixerSaturation[static_cast<size_t>(band)];
    if (component == 2)
        return m_edit.settings().mixerLuminance[static_cast<size_t>(band)];
    return 0;
}

int ImageEditor::colorGradingValue(int zone, int component) const
{
    if (zone < 0 || zone >= static_cast<int>(m_edit.settings().gradingHue.size()))
        return 0;
    const size_t index = static_cast<size_t>(zone);
    return component == 0 ? m_edit.settings().gradingHue[index]
         : component == 1 ? m_edit.settings().gradingSaturation[index] : m_edit.settings().gradingLuminance[index];
}

void ImageEditor::setAdjustment(const QString &name, double value)
{
    if (AdjustmentTable::write(m_edit.settings(), name, value) == AdjustmentTable::Written::Changed)
        scheduleRender();
}

QString ImageEditor::applyAutoWhiteBalance()
{
    if (!rawImage() || busy())
        return tr("Ouvrez une photo RAW pour estimer sa balance des blancs.");
    // The edit proxy holds the same camera signal, smaller: enough to find the greys.
    const auto &context = m_editProxy.dcpContext ? m_editProxy.dcpContext : m_original.dcpContext;
    if (!context)
        return tr("Ouvrez une photo RAW pour estimer sa balance des blancs.");
    QString error;
    const auto estimated = AutoWhiteBalance::estimate(*context, &error);
    if (!estimated)
        return error;
    beginAdjustmentGesture();
    setAdjustment(QStringLiteral("temperature"), estimated->temperature);
    setAdjustment(QStringLiteral("tint"), estimated->tint);
    endAdjustmentGesture();
    emit adjustmentsReset(static_cast<int>(std::lround(
        m_original.referenceWhiteBalanceKelvin.value_or(5200.0))), m_edit.settings().tint);
    return {};
}

double ImageEditor::adjustmentValue(const QString &name) const
{
    double value = 0.0;
    if (AdjustmentTable::read(m_edit.settings(), name, value))
        return value;
    if (name == QStringLiteral("denoiseAmount")) {
        // -1: a custom pair from the advanced controls, not reachable by one amount.
        DetailProcessing::DenoiseSettings law;
        return DetailProcessing::denoiseFromAmount(m_edit.settings().denoiseLuminance, law) &&
                       law.chrominance == m_edit.settings().denoiseChrominance
                   ? m_edit.settings().denoiseLuminance : -1.0;
    }
    if (name == QStringLiteral("denoiseBeforeProfile")) return m_edit.settings().denoiseBeforeProfile ? 1.0 : 0.0;
    return 0.0;
}

void ImageEditor::suspendAdjustments(const QStringList &names, bool suspended)
{
    bool changed = false;
    const Settings neutral = neutralAdjustments();
    for (const QString &name : names) {
        Settings probe = m_edit.settings();
        if (!AdjustmentTable::holdOff(probe, neutral, name))
            continue;   // names nothing that can be held off
        if (!suspended)
            changed |= m_suspendedAdjustments.remove(name);
        else if (!m_suspendedAdjustments.contains(name)) {
            m_suspendedAdjustments.insert(name);
            changed = true;
        }
    }
    if (changed) {
        requestPreview();
        m_detail->refresh();
    }
}

EditRecipe::Settings ImageEditor::neutralAdjustments() const
{
    Settings neutral;
    neutral.temperature = static_cast<int>(std::lround(m_original.referenceWhiteBalanceKelvin.value_or(5200.0)));
    return neutral;
}

EditRecipe::Settings ImageEditor::shownRecipe() const
{
    Settings shown = m_edit.settings();
    if (!m_suspendedAdjustments.isEmpty()) {
        const Settings neutral = neutralAdjustments();
        for (const QString &name : m_suspendedAdjustments)
            AdjustmentTable::holdOff(shown, neutral, name);
    }
    return shown;
}

void ImageEditor::loadImage(const QUrl &fileUrl)
{
    if (!fileUrl.isLocalFile()) {
        reportError(tr("Le fichier sélectionné n'est pas local."));
        return;
    }

    planPreviewsAhead(fileUrl);
    // Moving on while a photo opens: the new one shows at once and is developed after a pause.
    if (!m_pendingFile.isEmpty() || (m_loadWatcher.isRunning() && m_pendingLoadIsFreshOpen)) {
        if (m_loadWatcher.isRunning() && m_loadCancel) m_loadCancel->store(true);
        m_prefetch->cancel();
        showPendingPhoto(fileUrl);
        m_developDelay.start();
        return;
    }
    if (m_loadWatcher.isRunning()) {
        m_queuedFile = fileUrl; // Coalesce navigation; never replace a running watcher's future.
        if (m_loadCancel) m_loadCancel->store(true);
        m_prefetch->cancel();
        return;
    }

    const QString fileName = fileUrl.toLocalFile();
    const QString extension = QFileInfo(fileName).suffix().toLower();
    beginLoad(fileName, extension, true);
}

void ImageEditor::setDecodedImageCacheBudgetBytes(qulonglong budgetBytes)
{
    // Always forward: budgetBytes() is the effective budget published
    // asynchronously (0 until the first sample), not the requested cap.
    m_decodedImageCache.setBudgetBytes(budgetBytes);
    emit decodedImageCacheChanged();
}


void ImageEditor::setDenoiseAmount(int value)
{
    DetailProcessing::DenoiseSettings strengths;
    if (!DetailProcessing::denoiseFromAmount(qBound(0, value, 100), strengths))
        return;
    if (m_edit.settings().denoiseLuminance == strengths.luminance &&
        m_edit.settings().denoiseChrominance == strengths.chrominance)
        return;
    m_edit.settings().denoiseLuminance = strengths.luminance;
    m_edit.settings().denoiseChrominance = strengths.chrominance;
    scheduleRender();
}

std::shared_ptr<NeuralCfa::Service> ImageEditor::neuralService() const
{
    if (!m_neuralService)
        m_neuralService = NeuralDevelopment::create(m_neuralModelPath, &m_neuralServiceId, &m_neuralError);
    return m_neuralService;
}

void ImageEditor::adoptInstalledNeuralModel()
{
    if (!m_neuralAllowed || m_raw.neuralStrength <= 0 || m_raw.neuralModelId.isEmpty() || !neuralService()) return;
    if (m_raw.neuralModelId == m_neuralServiceId) return;
    m_raw.neuralModelId = m_neuralServiceId;
    m_neuralModelUpdated = true;
}

QString ImageEditor::neuralDenoiseEngine() const
{
    return m_neuralService ? m_neuralService->engine() : QStringLiteral("Unavailable");
}

QString ImageEditor::neuralDenoiseUnavailableReason() const
{
    if (!rawImage()) return tr("Débruitage IA réservé aux images RAW.");
    if (!m_neuralAllowed) return tr("Autorisez le débruitage IA dans les préférences.");
    const auto service = neuralService();
    if (!service) return m_neuralError;
    QString reason;
    if (!service->available(m_sourceMetadata.cameraMake, m_sourceMetadata.cameraModel, m_sourceMetadata.iso, &reason,
                            m_sourceMetadata.rawMode))
        return reason;
    return m_neuralReason;
}

bool ImageEditor::neuralNoiseLawEstimated() const
{
    if (!rawImage() || !m_neuralAllowed)
        return false;
    const auto service = neuralService();
    return service && service->estimated(m_sourceMetadata.cameraMake, m_sourceMetadata.cameraModel, m_sourceMetadata.iso,
                                         m_sourceMetadata.rawMode);
}

void ImageEditor::setNeuralDenoisePreferences(bool enabled, const QString &modelPath)
{
    if (enabled == m_neuralAllowed && modelPath == m_neuralModelPath) return;
    if (modelPath != m_neuralModelPath) {
        m_neuralService.reset(); m_neuralServiceId.clear(); m_neuralError.clear();
    }
    m_neuralModelPath = modelPath;
    m_neuralReason.clear();
    m_neuralAllowed = enabled;
    // Permission changes availability only, never the current photo or its recipe.
    if (enabled) { m_prefetch->cancel(); neuralService(); }
    emit rawDevelopmentChanged();
}

void ImageEditor::setNeuralDenoiseEnabled(bool enabled)
{
    if (busy() || !rawImage()) return;
    if (enabled && !neuralDenoiseUnavailableReason().isEmpty()) {
        setStatusMessage(neuralDenoiseUnavailableReason()); return;
    }
    if (enabled == neuralDenoiseActive()) return;
    m_raw.neuralStrength = enabled ? 50 : 0;
    m_neuralReason.clear();
    m_raw.neuralModelId = enabled ? m_neuralServiceId : QString();
    m_neuralReload = true;
    reloadRawDevelopment();
}

void ImageEditor::setNeuralDenoiseStrength(int strength)
{
    if (busy() || !m_neuralAllowed || !neuralDenoiseActive()) return;
    strength = std::clamp(strength, 0, 100);
    if (strength == m_raw.neuralStrength) return;
    m_raw.neuralStrength = strength;
    if (strength == 0) m_raw.neuralModelId.clear();
    m_neuralReload = true;
    reloadRawDevelopment();
}

void ImageEditor::setColorMixer(int band, int hue, int saturation, int luminance)
{
    if (band < 0 || band >= static_cast<int>(m_edit.settings().mixerHue.size()))
        return;
    const size_t index = static_cast<size_t>(band);
    hue = qBound(-100, hue, 100);
    saturation = qBound(-100, saturation, 100);
    luminance = qBound(-100, luminance, 100);
    if (m_edit.settings().mixerHue[index] == hue &&
        m_edit.settings().mixerSaturation[index] == saturation &&
        m_edit.settings().mixerLuminance[index] == luminance)
        return;
    m_edit.settings().mixerHue[index] = hue;
    m_edit.settings().mixerSaturation[index] = saturation;
    m_edit.settings().mixerLuminance[index] = luminance;
    scheduleRender();
}

void ImageEditor::setColorGrading(int zone, int hue, int saturation)
{
    if (zone < 0 || zone >= static_cast<int>(m_edit.settings().gradingHue.size()))
        return;
    const size_t index = static_cast<size_t>(zone);
    hue = qBound(0, hue, 359);
    saturation = qBound(0, saturation, 100);
    if (m_edit.settings().gradingHue[index] == hue &&
        m_edit.settings().gradingSaturation[index] == saturation)
        return;
    m_edit.settings().gradingHue[index] = hue;
    m_edit.settings().gradingSaturation[index] = saturation;
    scheduleRender();
}

void ImageEditor::setColorGradingLuminance(int zone, int luminance)
{
    if (zone < 0 || zone >= static_cast<int>(m_edit.settings().gradingLuminance.size()))
        return;
    luminance = qBound(-100, luminance, 100);
    int &target = m_edit.settings().gradingLuminance[static_cast<size_t>(zone)];
    if (target == luminance)
        return;
    target = luminance;
    scheduleRender();
}

void ImageEditor::setColorGradingBlending(int blending)
{
    blending = qBound(0, blending, 100);
    if (m_edit.settings().gradingBlending == blending)
        return;
    m_edit.settings().gradingBlending = blending;
    scheduleRender();
}

void ImageEditor::setColorGradingBalance(int balance)
{
    balance = qBound(-100, balance, 100);
    if (m_edit.settings().gradingBalance == balance)
        return;
    m_edit.settings().gradingBalance = balance;
    scheduleRender();
}
void ImageEditor::copyAdjustments()
{
    if (!hasImage() || busy() || embeddedPreview()) return;
    m_edit.copy({m_edit.settings(), m_neuralApplied ? m_raw.neuralStrength : 0,
                 m_neuralApplied ? m_raw.neuralModelId : QString(), asShotWhiteBalance()});
    emit copiedAdjustmentsChanged();
    setStatusMessage(tr("Paramètres copiés. Ouvrez une autre image pour les coller."));
}

void ImageEditor::pasteAdjustments()
{
    if (!m_edit.hasCopy() || !hasImage() || busy() || embeddedPreview()) return;
    // Transfer edits, not the target's camera development, optics or metadata.
    m_edit.settings() = m_edit.pasted(static_cast<int>(std::lround(m_original.referenceWhiteBalanceKelvin.value_or(5200.0))),
                                      m_neuralApplied, m_denoiseBeforeProfile);
    emit toneCurvesReset();
    emit adjustmentsReset(static_cast<int>(std::lround(
        m_original.referenceWhiteBalanceKelvin.value_or(5200.0))), 0);
    emit pointColorsChanged();
    emit m_geometryControls->changed();
    emit m_maskControls->changed();
    emit m_retouchControls->changed();
    const EditSession::Copied &copied = m_edit.copied();
    if ((copied.neuralStrength != m_raw.neuralStrength || copied.neuralModelId != m_raw.neuralModelId) && rawImage() &&
        (copied.neuralStrength == 0 || neuralDenoiseUnavailableReason().isEmpty())) {
        m_raw.neuralStrength = copied.neuralStrength;
        m_raw.neuralModelId = copied.neuralModelId;
        adoptInstalledNeuralModel();
        m_neuralReload = true;
        reloadRawDevelopment();
    } else scheduleRender();
}

void ImageEditor::saveCurrentAdjustments()
{
    if (!hasImage() || busy() || embeddedPreview()) return;
    m_sidecarDebounce.stop();
    if (saveCurrentSidecar())
        setStatusMessage(tr("Réglages enregistrés : %1.ipr").arg(m_currentFile.toLocalFile()));
}

void ImageEditor::duplicateCurrentImage()
{
    if (!hasImage() || embeddedPreview() || !historyEditable() || !m_currentFile.isLocalFile()) {
        reportError(tr("Ouvrez une photo et attendez son développement pour la dupliquer."));
        return;
    }
    if (m_edit.readOnly()) {
        reportError(tr("Réglages enregistrés par une version plus récente d'IPR : ils ne peuvent pas être recopiés."));
        return;
    }
    if (m_duplicateWatcher.isRunning()) {
        reportError(tr("Attendez la fin de la duplication en cours."));
        return;
    }
    // The recipe as shown now: a later edit does not reach the copy.
    const Sidecar::Document recipe = m_edit.document(m_userImageMetadata.value(currentFileKey()), rawDevelopmentRecipe());
    const QString source = m_currentFile.toLocalFile();
    setStatusMessage(tr("Duplication de « %1 »…").arg(QFileInfo(source).fileName()));
    m_duplicateWatcher.setFuture(m_tasks.submit<FileDuplication::Result>(
        QStringLiteral("duplicate"), Tasks::Priority::Foreground, [source, recipe](Tasks::Context &context) {
            return FileDuplication::duplicate(source, recipe, [&context] { return context.cancelled(); });
        }).future);
}

void ImageEditor::duplicated()
{
    FileDuplication::Result result;
    try { result = Tasks::takeResult(m_duplicateWatcher.future()); }
    catch (...) { result.error = tr("traitement interrompu."); }
    if (result.path.isEmpty())
        reportError(tr("Duplication impossible : %1").arg(result.error.isEmpty() ? tr("traitement interrompu.") : result.error));
    else
        setStatusMessage(tr("Copie créée : %1").arg(QFileInfo(result.path).fileName()));
}

bool ImageEditor::historyEditable() const
{
    return !m_original.isNull() && !m_loadWatcher.isRunning();
}

// Every recipe change reaches scheduleSidecarSave(): outside a gesture or a
// restoration, the recipe it leaves becomes a step.
void ImageEditor::recordHistory()
{
    // A development under way: the step comes with its result, which may refuse it. A photo
    // shown by its preview has no settings of its own yet.
    if (!photoDeveloped() || m_loadWatcher.isRunning())
        return;
    if (m_edit.record(rawDevelopmentRecipe()))
        emit historyChanged();
}

QCborMap ImageEditor::currentRecipe() const
{
    return m_edit.recipe(rawDevelopmentRecipe());
}

void ImageEditor::setRawDevelopment(const RawDevelopment &raw)
{
    m_raw = RawSelection::fromRecipe(raw);
    adoptInstalledNeuralModel();
    m_neuralReload = true;
}

void ImageEditor::beginAdjustmentGesture()
{
    m_edit.beginGesture();
    m_gestureStart = m_edit.settings();
}

// Whether the gesture moves only what a smaller image shows as well: tones and colour. Fine detail
// does not survive the reduction, and its sliders keep the full preview.
bool ImageEditor::gestureSparesDetail() const
{
    if (!m_edit.inGesture() || !m_gestureStart)
        return false;
    Settings sameDetail = m_edit.settings();
    const Settings &start = *m_gestureStart;
    sameDetail.denoiseLuminance = start.denoiseLuminance;
    sameDetail.denoiseChrominance = start.denoiseChrominance;
    sameDetail.sharpeningAmount = start.sharpeningAmount;
    sameDetail.sharpeningRadius = start.sharpeningRadius;
    sameDetail.sharpeningMasking = start.sharpeningMasking;
    sameDetail.texture = start.texture;
    sameDetail.clarity = start.clarity;
    sameDetail.grain = start.grain;
    sameDetail.blur = start.blur;
    return RecipeCodec::encodeSettings(sameDetail) == RecipeCodec::encodeSettings(m_edit.settings());
}

// The render of what just changed. A hand that keeps moving must not put it off: within a gesture
// the first starts at once, and each next one when the running one ends (m_renderPending).
void ImageEditor::scheduleSoon()
{
    constexpr int groupingMs = 80;
    if (!m_edit.inGesture())
        m_renderDebounce.start(groupingMs);
    else if (!m_renderDebounce.isActive())
        m_renderDebounce.start(0);
}

void ImageEditor::leaveLightPreview()
{
    const bool light = lightPreview();
    m_geometryGesture = false;
    m_toneGesture = false;
    if (light) emit lightPreviewChanged();
}

void ImageEditor::endAdjustmentGesture()
{
    const bool hadLightPreview = lightPreview();
    m_geometryProxy = {};
    m_edit.endGesture();
    m_gestureStart.reset();
    leaveLightPreview();
    recordHistory();
    if (!m_original.isNull() && (hadLightPreview || originalFramingStale())) {
        ++m_requestedRevision;
        setBusy(true);
        scheduleSoon();
    }
}

bool ImageEditor::originalFramingStale() const
{
    return m_originalGeometry != m_edit.settings().geometry || m_originalWholeCanvas != m_cropEditing;
}

// A recipe carries the names of its object masks, not their pixels: they are read from
// the photo's .ipr-data. A lost one is ignored by the render and reported.
void ImageEditor::attachMaskAssets()
{
    if (LocalAdjustments::objectAssets(m_edit.settings().localMasks).empty() && Retouch::objectAssets(m_edit.settings().retouches).empty())
        return;
    const QString photo = m_currentFile.toLocalFile();
    const bool masks = MaskAssets::attach(photo, m_edit.settings().localMasks);
    if (!(MaskAssets::attach(photo, m_edit.settings().retouches) && masks))
        setStatusMessage(tr("Un masque d'objet est introuvable dans %1 : il est ignoré.")
                             .arg(QDir::toNativeSeparators(MaskAssets::folder(m_currentFile.toLocalFile()))));
}

void ImageEditor::restoreRecipe(const std::optional<QCborMap> &recipe)
{
    Settings restored;
    RawDevelopment development = rawDevelopmentRecipe();
    const QCborMap before = RecipeCodec::encodeRaw(development);
    if (!recipe || !RecipeCodec::decodeRecipe(*recipe, restored, development))
        return;
    // The development mode follows the format, whatever the step recorded (P6).
    if (!development.developmentMode.isEmpty())
        development.developmentMode = m_denoiseBeforeProfile ? EditRecipe::SignedDevelopment
                                                             : EditRecipe::StandardDevelopment;
    RawSelection::takeLaterLensProfile(development);   // and the lens profile its latest version
    RawSelection::useCurrentCalibration(development);
    cancelLocalMaskRefinement();
    cancelObjectSelection();
    // The development choices are applied by the decoder.
    const bool redevelop = RecipeCodec::encodeRaw(development) != before;
    if (RecipeCodec::encodeRaw(development) != before)
        setRawDevelopment(development);
    restored.denoiseBeforeProfile = m_denoiseBeforeProfile;
    restored.neuralDenoiseApplied = m_neuralApplied;
    const auto restoring = m_edit.restoring();
    m_edit.settings() = std::move(restored);
    attachMaskAssets();
    emit toneCurvesReset();
    emit adjustmentsReset(static_cast<int>(std::lround(
        m_original.referenceWhiteBalanceKelvin.value_or(5200.0))), m_edit.settings().tint);
    emit pointColorsChanged();
    emit m_geometryControls->changed();
    emit m_maskControls->changed();
    emit m_retouchControls->changed();
    emit rawDevelopmentChanged();
    emit historyChanged();
    const QString fileName = m_currentFile.toLocalFile();
    const QString extension = QFileInfo(fileName).suffix().toLower();
    if (redevelop && m_currentFile.isLocalFile() && RawDecoder::supportedExtensions().contains(extension))
        beginLoad(fileName, extension, false);
    else
        scheduleRender();
}

void ImageEditor::undo()
{
    if (!historyEditable()) return;
    endAdjustmentGesture();
    restoreRecipe(m_edit.history().undo());
}

void ImageEditor::redo()
{
    if (!historyEditable()) return;
    endAdjustmentGesture();
    restoreRecipe(m_edit.history().redo());
}

void ImageEditor::goToHistoryStep(int step)
{
    if (!historyEditable()) return;
    endAdjustmentGesture();
    restoreRecipe(m_edit.history().moveTo(step));
}

void ImageEditor::removeHistoryStep(int step)
{
    if (!historyEditable()) return;
    endAdjustmentGesture();
    if (!m_edit.history().removeStep(step)) return;
    const std::optional<QCborMap> recipe = m_edit.history().moveTo(m_edit.history().position());
    if (recipe && *recipe != currentRecipe())
        restoreRecipe(recipe);
    emit historyChanged();
    scheduleSidecarSave();
}

void ImageEditor::addSnapshot(const QString &name)
{
    if (!historyEditable()) return;
    endAdjustmentGesture();
    const QString trimmed = name.trimmed();
    m_edit.history().addSnapshot(trimmed.isEmpty() ? tr("Instantané %1").arg(m_edit.history().snapshots().size() + 1) : trimmed,
                          QDateTime::currentMSecsSinceEpoch());
    emit historyChanged();
    scheduleSidecarSave();
}

void ImageEditor::removeSnapshot(int index)
{
    if (!historyEditable() || !m_edit.history().removeSnapshot(index)) return;
    emit historyChanged();
    scheduleSidecarSave();
}

void ImageEditor::restoreSnapshot(int index)
{
    if (!historyEditable()) return;
    endAdjustmentGesture();
    restoreRecipe(m_edit.history().snapshot(index));
    recordHistory();
}



ipr::Size ImageEditor::sourceSize() const
{
    return m_original.isNull() ? ipr::Size() : m_original.linearRgba.size();
}

void ImageEditor::overlayChanged()
{
    if (!m_original.isNull())
        scheduleRender();
}

bool ImageEditor::cropEditing() const
{
    return m_cropEditing;
}

void ImageEditor::setCropEditing(bool editing)
{
    if (m_cropEditing == editing)
        return;
    m_cropEditing = editing;
    emit cropEditingChanged();
    // The framing of the view, not of the recipe: no history step, no save.
    if (!m_original.isNull()) {
        ++m_requestedRevision;
        setBusy(true);
        scheduleSoon();
    }
}

void ImageEditor::commitGeometry(Geometry::Settings next)
{
    if (m_original.isNull() || !Geometry::bound(next))
        return;
    Geometry::applyConstraint(next, m_original.linearRgba.size());
    if (next == m_edit.settings().geometry)
        return;
    if (m_edit.inGesture() && !m_geometryGesture) {
        m_geometryGesture = true;
        emit lightPreviewChanged();
    }
    m_edit.settings().geometry = next;
    emit m_geometryControls->changed();
    emit m_maskControls->changed(); // frame-to-canvas handles move with the photo
    emit m_retouchControls->changed();
    scheduleRender();
}

bool ImageEditor::commitLocalMasks(LocalAdjustments::Masks next)
{
    if (m_original.isNull() || !LocalAdjustments::bound(next))
        return false;
    if (next == m_edit.settings().localMasks)
        return true;
    cancelLocalMaskRefinement();
    cancelObjectSelection();
    m_edit.settings().localMasks = std::move(next);
    emit m_maskControls->changed();
    scheduleRender();
    return true;
}

void ImageEditor::toolStarting(const QObject *tool)
{
    m_prefetch->cancel();
    if (tool == m_objectPicker.get())
        m_maskRefiner->cancel();
}

void ImageEditor::proposalChanged()
{
    if (m_original.isNull())
        return;
    ++m_requestedRevision;
    scheduleSoon();
    setBusy(true);
    m_detail->refresh();
}

bool ImageEditor::commitRetouches(Retouch::Operations next)
{
    if (m_original.isNull() || !Retouch::bound(next))
        return false;
    if (next == m_edit.settings().retouches)
        return true;
    m_edit.settings().retouches = std::move(next);
    emit m_retouchControls->changed();
    scheduleRender();
    return true;
}

void ImageEditor::resetAdjustments()
{
    if (m_original.isNull())
        return;
    cancelLocalMaskRefinement();
    cancelObjectSelection();
    const PhotoSignature::Mark signature = m_edit.settings().signature;   // not an adjustment
    m_edit.settings() = neutralAdjustments();
    m_edit.settings().signature = signature;
    m_edit.settings().denoiseBeforeProfile = m_denoiseBeforeProfile;
    emit toneCurvesReset();
    emit adjustmentsReset(m_edit.settings().temperature, m_edit.settings().tint);
    emit pointColorsChanged();
    emit m_geometryControls->changed();
    emit m_maskControls->changed();
    emit m_retouchControls->changed();
    emit rawDevelopmentChanged();
    if (m_neuralApplied) {
        m_raw.neuralStrength = 0;
        m_raw.neuralModelId.clear();
        m_neuralReload = true;
        reloadRawDevelopment();
    } else scheduleRender();
}

void ImageEditor::exportImage(const QUrl &target, const QString &format, int quality)
{
    startPhotoExport(target, format, quality);
}

bool ImageEditor::exportPhotoForDestination(const QString &target, int quality,
                                            const std::shared_ptr<QTemporaryDir> &directory)
{
    return directory && directory->isValid()
        && startPhotoExport(QUrl::fromLocalFile(target), QStringLiteral("JPEG"), quality, directory);
}

bool ImageEditor::startPhotoExport(const QUrl &target, const QString &format, int quality,
                                   std::shared_ptr<QTemporaryDir> directory)
{
    if (m_loadWatcher.isRunning()) {
        reportError(tr("Attendez la fin du développement RAW avant l'export."));
        return false;
    }
    if (m_original.isNull()) {
        reportError(tr("Ouvrez une image avant de l'exporter."));
        return false;
    }
    const QString targetPath = ImageExporter::localPath(target);
    if (targetPath.isEmpty()) {
        reportError(tr("Choisissez une destination accessible sur cet ordinateur."));
        return false;
    }
    if (m_exportWatcher.isRunning() || batchExporting()) {
        reportError(tr("Attendez la fin de l’export en cours."));
        return false;
    }
    m_destinationPhotoExport = bool(directory);

    // Shared with the task, read only: std::function copies what it captures.
    const auto source = std::make_shared<const ColorPipeline::WorkingImage>(ColorPipeline::sharedCopy(m_original));
    const Settings settings = m_edit.settings();
    const QString fileName = targetPath;
    // Never export a restored proxy: rebuild the full master with this recipe.
    const bool rebuild = m_masterIsProxy;
    const QString sourceFile = m_currentFile.toLocalFile();
    const RawDecoder::Options options = developmentOptions();
    setBusy(true);
    setStatusMessage(rebuild ? tr("Export en cours : reconstruction pleine résolution…") : tr("Export en cours…"));
    m_prefetch->cancel();
    // The full master again, decoded with the current development options (not cancellable).
    ExportService::Decoder decodeMaster;
    m_exportNeural = rebuild && bool(options.cfaStageFactory);
    if (rebuild)
        decodeMaster = [options](const QString &file, const ImageCacheController::CancelToken &) {
            LoadResult loaded = ImageLoading::fromDisk(file, options);
            return ExportService::Decoded{std::move(loaded.image), loaded.error, loaded.neuralApplied,
                                          loaded.neuralReason};
        };
    m_exportWatcher.setFuture(m_tasks.submit<ExportResult>(
        QStringLiteral("export"), Tasks::Priority::Foreground,
        [source, settings, fileName, format, quality, resources = m_taskResources, rebuild, sourceFile,
         decodeMaster, automatic = m_automaticSignature, directory = std::move(directory)](Tasks::Context &) {
            Q_UNUSED(directory);
            const quint64 peak = rebuild ? SystemMemory::estimateDecodePeak(sourceFile)
                                         : SystemMemory::estimateProcessingPeak(
                                               quint64(source->linearRgba.width()) * quint64(source->linearRgba.height()));
            return ExportService::exportImage(*source, settings, fileName, format, quality, &resources->cache, peak,
                                              decodeMaster, sourceFile, automatic);
        }).future);
    return true;
}

double ImageEditor::detailRatio() const
{
    if (cameraDetailShown()) {
        const int previewWidth = m_provider->image().width();
        return previewWidth > 0 ? std::max(1.0, double(m_cameraDetailSize.width()) / previewWidth) : 1.0;
    }
    // A restored proxy has no full resolution in memory; a small image is its own preview.
    if (m_masterIsProxy || m_original.isNull() || m_editProxy.isNull() || m_editProxy.linearRgba.width() <= 0)
        return 1.0;
    return std::max(1.0, double(m_original.linearRgba.width()) / double(m_editProxy.linearRgba.width()));
}

QByteArray ImageEditor::sourceIdentity() const
{
    return m_currentCacheKey.toUtf8() + '|' + QByteArray::number(m_sourceGeneration);
}

bool ImageEditor::photoSettled() const
{
    return !m_original.isNull() && !m_loadWatcher.isRunning() && m_currentFile == m_displayedFile;
}

// The overlays and the crop tool draw on the preview: the detail hides while they show.
bool ImageEditor::detailVisible() const
{
    return !lightPreview() && detailRatio() > 1.0 && !m_cropEditing && m_pointColorOverlay < 0 &&
        m_maskControls->overlay() < 0 && maskRefinementPreview() < 0 && m_retouchControls->overlay() < 0 && !m_objectPicker->hasProposal() &&
        !m_embeddedPreview && !m_loadWatcher.isRunning();
}

const ColorPipeline::WorkingImage &ImageEditor::previewSource() const
{
    return m_editProxy.isNull() ? m_original : m_editProxy;
}

double ImageEditor::previewPixelScale() const
{
    const ColorPipeline::WorkingImage &source = previewSource();
    const int fullExtent = std::max(m_fullSize.width(), m_fullSize.height());
    const int sourceExtent = std::max(source.linearRgba.width(), source.linearRgba.height());
    return fullExtent > 0 && sourceExtent > 0 ? std::min(1.0, double(sourceExtent) / double(fullExtent)) : 1.0;
}

// Current recipe, without per-call cancellation or retained camera signal.
RawDecoder::Options ImageEditor::developmentOptions() const
{
    RawDecoder::Options options = RawSelection::options(m_raw, m_denoiseBeforeProfile);
    if (m_neuralAllowed && m_raw.neuralStrength > 0) {
        auto service = neuralService();
        QString error = m_neuralError;
        if (m_raw.neuralModelId != m_neuralServiceId) {
            service.reset();
            error = tr("Cette photo utilise une autre version du modèle. Installez cette version ou désactivez le débruitage IA.");
        }
        options.cfaStageFactory = NeuralDevelopment::Factory{service, m_raw.neuralStrength/100.0f, error, {}};
    }
    return options;
}

DecodedImageCache::Entry ImageEditor::retainedCurrentEntry() const
{
    return ImageLoading::retainedEntry(m_original, m_editProxy, m_sourceMetadata, m_dcpSource, m_fullSize, m_masterIsProxy);
}


ImageEditor::RawDevelopment ImageEditor::rawDevelopmentRecipe() const
{
    return RawSelection::recipe(m_raw,
                                rawImage() ? (m_denoiseBeforeProfile ? EditRecipe::SignedDevelopment
                                                                     : EditRecipe::StandardDevelopment)
                                           : QString(),
                                m_neuralApplied);
}

QString ImageEditor::developmentKey(const QString &fileName) const
{
    return RawSelection::cacheKey(fileName, m_raw.cameraProfile,
        m_raw.normalizationEnabled ? rawNormalizationManifest() : QString(),
        m_raw.lensProfile, m_raw.lensProfileResolved, m_raw.lensCorrectionEnabled, m_raw.chromaticAberrationEnabled,
        m_denoiseBeforeProfile, m_neuralAllowed ? m_raw.neuralStrength : 0, m_raw.neuralModelId);
}

QString ImageEditor::currentFileKey() const
{
    const QFileInfo fileInfo(m_currentFile.toLocalFile());
    const QString canonicalPath = fileInfo.canonicalFilePath();
    return canonicalPath.isEmpty() ? fileInfo.absoluteFilePath() : canonicalPath;
}

void ImageEditor::beginLoad(const QString &fileName, const QString &extension, bool freshOpen)
{
    std::optional<UserImageMetadata> savedMetadata;   // a fresh opening's, empty without sidecar
    cancelLocalMaskRefinement();
    cancelObjectSelection();
    if (freshOpen) flushPendingAnnotations();
    // A fresh opening of the photo being prefetched takes its development over.
    Prefetcher::Handover prefetched{m_prefetch->future(), nullptr};
    if (freshOpen) prefetched = m_prefetch->handOver(fileName);
    else m_prefetch->cancel();
    // Keep only a shallow reference in the LRU cache, then drop the editor's
    // references before a potentially large new decode starts. A rendering or
    // export already in flight owns its own shallow reference until completion.
    if (freshOpen && m_sidecarDebounce.isActive())
        saveCurrentSidecar();
    m_sidecarDebounce.stop();
    m_renderDebounce.stop();
    ++m_requestedRevision;
    m_renderPending = false;
    if (freshOpen) {
        m_before->drop();
    } else if (!m_neuralApplied && !m_original.isNull()) {
        // The development the network may replace is the comparison's "before".
        m_before->keep(ColorPipeline::sharedCopy(previewSource()), m_displayedCacheKey);
    }
    if (freshOpen) {
        m_neuralReason.clear();
        // Retain the displayed image until its replacement is ready. Cache
        // eviction can release only the cache reference, never these pixels.
        if (!m_displayedCacheKey.isEmpty() && !m_original.isNull())
            m_decodedImageCache.insert(m_displayedCacheKey, retainedCurrentEntry());
        m_raw = {};
        // The development follows the format (P6): signed for a Canon CR2 or CR3 RAW.
        m_denoiseBeforeProfile = RawSelection::signedDevelopment(fileName);
        savedMetadata.emplace();
        if (const std::optional<Sidecar::Document> saved = Sidecar::read(fileName)) {
            savedMetadata = saved->metadata;
            const RawDevelopment &raw = saved->raw;
            m_raw = RawSelection::fromSaved(raw);
            adoptInstalledNeuralModel();
            RawSelection::warnOtherMode(m_raw, raw.developmentMode, m_denoiseBeforeProfile);
        }
    } else if (!m_displayedCacheKey.isEmpty() && !m_original.isNull()) {
        m_decodedImageCache.insert(m_displayedCacheKey, retainedCurrentEntry());
        emit decodedImageCacheChanged();
    }

    // The calibration follows its updates; DCP and LCP fingerprints remain pinned.
    RawSelection::followCalibration(m_raw);
    m_currentFile = QUrl::fromLocalFile(fileName);
    m_provider->setUrl(m_currentFile);
    // The stars of the photo opening, shown and changed before its development ends.
    if (savedMetadata) m_userImageMetadata.insert(currentFileKey(), *savedMetadata);
    m_pendingLoadIsFreshOpen = freshOpen;
    m_currentCacheKey = developmentKey(fileName);

    setBusy(true);
    setStatusMessage(m_neuralAllowed && m_raw.neuralStrength > 0 ? tr("Débruitage IA en cours…")
                              : freshOpen ? tr("Ouverture de %1…").arg(QFileInfo(fileName).fileName())
                              : tr("Mise à jour du développement RAW…"));
    ++m_requestedLoadRevision;
    m_activeLoadRevision = m_requestedLoadRevision;
    if (freshOpen && RawDecoder::supportedExtensions().contains(extension))
        startEmbeddedPreview(fileName);

    setBusy(true);
    RawDecoder::Options options = developmentOptions();
    const bool fast = !m_neuralApplied && !m_neuralReload && !freshOpen && m_dcpSource &&
        RawSelection::reusesCameraSignal(*m_dcpSource, options, m_raw, m_denoiseBeforeProfile);
    m_neuralReload = false;
    const auto source = fast ? m_dcpSource : nullptr;
    m_loadCancel = std::make_shared<std::atomic_bool>(false);
    const auto cancel = m_loadCancel;
    options.cancellationRequested = [cancel] { return cancel->load(); };
    options.retainedDcpSource = std::make_shared<RawDecoder::DcpSource>();
    const auto key = m_currentCacheKey;
    m_loadNeural = bool(options.cfaStageFactory);
    ImageLoading::Request request{fileName, options, source, key, cancel,
                                  prefetched.future, prefetched.transfer};
    m_loadWatcher.setFuture(m_tasks.submit<LoadResult>(
        QStringLiteral("load"), Tasks::Priority::Interactive,
        [request = std::move(request), resources = m_taskResources](Tasks::Context &) mutable {
            return ImageLoading::load(std::move(request), resources->cache);
        }).future);
}

void ImageEditor::applyLoadedImage(LoadResult loaded)
{
    m_embeddedFile.clear();   // a late preview no longer replaces what follows
    dropCameraDetail();
    if (loaded.image.isNull()) {
        m_neuralModelUpdated = false;
        const auto failedName = QFileInfo(m_currentFile.toLocalFile()).fileName();
        if (!m_original.isNull()) {
            m_currentFile = m_displayedFile;
            m_provider->setUrl(m_currentFile);
            m_raw = RawSelection::fromRecipe(m_appliedRawDevelopment);
            m_currentCacheKey = m_displayedCacheKey;
            m_raw.warning = tr("Le rendu précédent est toujours affiché. IPR n’a pas pu appliquer le réglage RAW (%1). ").arg(loaded.error);
            restoreBeforeEmbeddedPreview();
            emit rawDevelopmentChanged();
            emit adjustmentsReset(m_edit.settings().temperature, m_edit.settings().tint);
            emit pointColorsChanged();
            emit m_geometryControls->changed();
            emit m_maskControls->changed();
    emit m_retouchControls->changed();
            if (!m_pendingLoadIsFreshOpen) scheduleRender();
        }
        reportError(tr("Échec du développement de « %1 » : %2")
                             .arg(failedName,
                                  loaded.error));
        emit hasImageChanged();
        refreshBusyState();
        return;
    }

    m_neuralApplied = loaded.neuralApplied;
    m_neuralReason = loaded.neuralReason;
    if (m_neuralApplied && m_neuralModelUpdated)
        m_raw.warning += tr("Débruitage IA mis à jour : la photo utilise le modèle installé. ");
    m_neuralModelUpdated = false;
    if (!m_neuralApplied) {
        if (m_raw.neuralStrength > 0 && !loaded.neuralReason.isEmpty())
            m_raw.warning += loaded.neuralReason + QLatin1Char(' ');
        m_raw.neuralStrength = 0;
        m_raw.neuralModelId.clear();
    }
    m_sourceMetadata = std::move(loaded.metadata);
    m_importProvenance = std::move(loaded.provenance);
    m_importCapabilities = loaded.capabilities;
    m_importWarnings = std::move(loaded.warnings);
    RawSelection::keepResolvedProfiles(m_raw, m_sourceMetadata, RawDecoder::supportedExtensions().contains(
        QFileInfo(m_currentFile.toLocalFile()).suffix().toLower()));
    m_dcpSource = std::move(loaded.dcpSource);
    m_embeddedPreview = false;
    m_restorePreview = m_restoreOriginal = QImage();
    m_masterIsProxy = loaded.proxyOnly;
    ++m_sourceGeneration;
    m_fullSize = loaded.proxyOnly ? loaded.fullSize
        : QSize(loaded.image.linearRgba.width(), loaded.image.linearRgba.height());
    m_original = std::move(loaded.image);
    m_editProxy = std::move(loaded.editProxy);
    m_geometryProxy = {};
    m_renderStageCache.clear();
    m_displayedFile = m_currentFile;
    // Refresh comparison without blanking the displayed pair while rendering.
    m_originalImageSource.clear();
    emit imageInfoChanged();
    if (m_pendingLoadIsFreshOpen) {
        m_histogram.clear();
        emit histogramChanged();
        leaveLightPreview();
        m_suspendedAdjustments.clear();
        // Stars given while it opened win over the sidecar's; scheduleRender() saves them with its settings.
        const bool annotatedMeanwhile = m_unsavedAnnotations.remove(currentFileKey());
        if (std::optional<UserImageMetadata> metadata = m_edit.open(Sidecar::read(m_currentFile.toLocalFile()),
                static_cast<int>(std::lround(m_original.referenceWhiteBalanceKelvin.value_or(5200.0))))) {
            attachMaskAssets();
            if (!annotatedMeanwhile) m_userImageMetadata.insert(currentFileKey(), std::move(*metadata));
        }
        m_edit.settings().denoiseBeforeProfile = m_denoiseBeforeProfile;
        // The opening state, or a recipe saved outside the history (batch application).
        m_edit.settle(rawDevelopmentRecipe());
        emit historyChanged();
        emit adjustmentsReset(m_edit.settings().temperature, m_edit.settings().tint);
        emit pointColorsChanged();
        emit m_geometryControls->changed();
        emit m_maskControls->changed();
    emit m_retouchControls->changed();
    }
    if (m_pendingLoadIsFreshOpen) emit hasImageChanged();
    m_edit.settings().neuralDenoiseApplied = m_neuralApplied;
    // Freeze only after restoring the incoming image's settings (not old WB).
    m_currentCacheKey = developmentKey(m_currentFile.toLocalFile());
    m_displayedCacheKey = m_currentCacheKey;
    if (m_neuralApplied)
        m_before->want(plainCacheKey());
    else
        m_before->drop();
    emit rawDevelopmentChanged();
    m_appliedRawDevelopment = rawDevelopmentRecipe();
    const QString readyName = QFileInfo(m_currentFile.toLocalFile()).fileName();
    setStatusMessage(loaded.memoryPressure
        ? tr("Image prête : %1 — ouverte sous pression mémoire : RAM occupée par d'autres applications, "
             "Windows peut ralentir en utilisant le fichier d'échange.").arg(readyName)
        : m_edit.readOnly()
        ? tr("Image prête : %1 — réglages enregistrés par une version plus récente d'IPR, "
             "ouverts en lecture seule.").arg(readyName)
        : LocalAdjustments::objectMissing(m_edit.settings().localMasks) || Retouch::objectMissing(m_edit.settings().retouches)
        ? tr("Image prête : %1 — un masque d'objet est introuvable dans %2 : il est ignoré.")
              .arg(readyName, QDir::toNativeSeparators(MaskAssets::folder(m_currentFile.toLocalFile())))
        : tr("Image prête : %1").arg(readyName));
    scheduleRender();
}

void ImageEditor::scheduleRender()
{
    if (m_original.isNull())
        return;
    requestPreview();
    scheduleSidecarSave();
}

void ImageEditor::requestPreview()
{
    // While another photo opens or waits, the image left must not cover its preview.
    if (m_original.isNull() || !photoDeveloped())
        return;
    m_prefetch->cancel();
    ++m_requestedRevision;
    scheduleSoon();
    // Pending work is busy too: otherwise a completed RAW worker briefly
    // reported "ready" while the old preview was still displayed (80 ms gap).
    setBusy(true);
}

void ImageEditor::scheduleSidecarSave()
{
    recordHistory();
    if (!m_original.isNull() && m_currentFile.isLocalFile())
        m_sidecarDebounce.start();
}

bool ImageEditor::saveCurrentSidecar()
{
    if (m_original.isNull() || !m_currentFile.isLocalFile())
        return false;
    if (m_currentFile != m_displayedFile) return false;
    if (m_loadWatcher.isRunning()) return false;
    if (m_edit.readOnly()) {
        reportNewError(tr("Réglages enregistrés par une version plus récente d'IPR : "
                            "ouverts en lecture seule, non sauvegardés."));
        return false;
    }
    // A photo gone from its folder cannot keep settings: said as such, whether the
    // folder watcher has reported it yet or not, never as a permissions error.
    if (!QFileInfo(m_currentFile.toLocalFile()).isFile()) {
        setStatusMessage(removedOutsideIpr(m_currentFile.toLocalFile()));
        return false;
    }
    if (!Sidecar::write(m_currentFile.toLocalFile(),
                        m_edit.document(m_userImageMetadata.value(currentFileKey()), rawDevelopmentRecipe())))
    {
        reportNewError(tr("Échec de sauvegarde des réglages .ipr : vérifiez les permissions du dossier."));
        return false;
    }
    return true;
}

void ImageEditor::startRender()
{
    if (m_original.isNull())
        return;
    if (m_renderWatcher.isRunning()) {
        m_renderPending = true;
        return;
    }

    // Use the capped-resolution edit proxy for the interactive preview (see
    // RenderChain::editProxy()); m_original is reserved for exportImage()/writeImage()
    // so exports are never affected by this optimization.
    if (!lightPreview() && gestureSparesDetail()) {
        m_toneGesture = true;
        emit lightPreviewChanged();
    }
    const bool fastGeometry = lightPreview() && m_edit.inGesture();
    const auto &normal = previewSource();
    if (fastGeometry && m_geometryProxy.isNull()) m_geometryProxy = RenderChain::editProxy(normal, 1024);
    const auto &input = fastGeometry ? m_geometryProxy : normal;
    const auto sourceCopy = std::make_shared<const ColorPipeline::WorkingImage>(ColorPipeline::sharedCopy(input));
    const double pixelScale = previewPixelScale() * double(input.linearRgba.width()) / normal.linearRgba.width();
    const auto canvas = Geometry::canvasSize(m_edit.settings().geometry, normal.linearRgba.size());
    const auto rectangle = Geometry::cropRect(m_edit.settings().geometry, canvas);
    const ipr::Size displaySize = m_cropEditing ? canvas : ipr::Size(rectangle.width, rectangle.height);
    const int refinement = maskRefinementPreview();
    const RenderJobs::Composed composed = RenderJobs::withTransientShapes(
        shownRecipe(), refinement, m_maskRefiner->correction(), m_objectPicker->proposal());
    Settings settings = composed.settings;
    if (fastGeometry) {
        // Four times smaller each way than the photo, these do not show, and cost the most.
        settings.denoiseLuminance = 0;
        settings.sharpeningAmount = 0;
        settings.grain = 0;
    }
    // A point removed or replaced since the overlay was asked shows nothing.
    const int overlay = m_pointColorOverlay < int(std::min(settings.pointColor.count, PointColor::MaxPoints))
        ? m_pointColorOverlay : -1;
    const bool wholeCanvas = m_cropEditing;
    // Within a gesture the original can wait for the release (endAdjustmentGesture).
    // With the network applied, the original is the development without it, once ready
    // (BeforeDevelopment::ready renders again then); never the denoised source.
    const bool beforeReady = !m_neuralApplied || !m_before->proxy().isNull();
    const bool includeOriginal = beforeReady && (m_originalImageSource.isEmpty() ||
                                 (!m_edit.inGesture() && originalFramingStale()));
    const auto originalCopy = m_neuralApplied && includeOriginal
        ? std::make_shared<const ColorPipeline::WorkingImage>(ColorPipeline::sharedCopy(m_before->proxy())) : nullptr;
    m_activeRevision = m_requestedRevision;
    m_renderGeneration = m_sourceGeneration;
    setBusy(true);
    RenderJobs::PreviewRequest request{
        sourceCopy, originalCopy, settings, includeOriginal, pixelScale, overlay,
        refinement >= 0 ? refinement : composed.maskOverlay >= 0 ? composed.maskOverlay : m_maskControls->overlay(),
        composed.retouchOverlay >= 0 ? composed.retouchOverlay : m_retouchControls->overlay(),
        wholeCanvas, fastGeometry, displaySize, m_display};
    m_renderWatcher.setFuture(m_tasks.submit<RenderChain::Preview>(
        QStringLiteral("render"), Tasks::Priority::Interactive,
        [request = std::move(request), resources = m_taskResources](Tasks::Context &) {
            return RenderJobs::preview(request, resources->cache, resources->stages);
        }).future);
}

void ImageEditor::startEmbeddedPreview(const QString &fileName)
{
    if (fileName != m_cameraDetailFile) dropCameraDetail();
    m_cameraDetailDelay.start();
    // Already on screen or on its way: a photo reached again while it opens.
    if (fileName == m_embeddedFile && (m_embeddedPreview || m_embeddedWatcher.isRunning()))
        return;
    m_embeddedFile = fileName;
    // Decoded ahead while the user moved this way: shown without waiting.
    if (const QImage ahead = m_previewAhead->preview(fileName); !ahead.isNull()) {
        showEmbeddedPreview(ahead);
        return;
    }
    // About 13 ms on the CR3 corpus versus about 4 s for the development.
    m_embeddedWatcher.setFuture(m_tasks.submit<EmbeddedPreview>(
        QStringLiteral("embeddedPreview"), Tasks::Priority::Interactive, [fileName](Tasks::Context &) {
            return EmbeddedPreview{fileName, ImageLoading::quickPreview(fileName, QSize(2048, 2048))};
        }).future);
}

QString ImageEditor::detailImageSource() const
{
    return cameraDetailShown() ? QStringLiteral("image://editor/camera?serial=%1").arg(m_cameraDetailSerial)
                               : m_detail->imageSource();
}

bool ImageEditor::cameraDetailShown() const
{
    return m_embeddedPreview && !m_cameraDetailFile.isEmpty() && m_cameraDetailFile == m_currentFile.toLocalFile();
}

void ImageEditor::startCameraDetail()
{
    const QString file = m_currentFile.toLocalFile();
    if (photoDeveloped() || file.isEmpty() || file == m_cameraDetailFile)
        return;
    // About 200 ms for the 6000 x 4000 JPEG of a CR3, without the development's memory.
    m_cameraDetailWatcher.setFuture(m_tasks.submit<EmbeddedPreview>(
        QStringLiteral("cameraDetail"), Tasks::Priority::Background, [file](Tasks::Context &) {
            return EmbeddedPreview{file, ImageLoading::quickPreview(file, QSize())};
        }).future);
}

void ImageEditor::cameraDetailReady()
{
    EmbeddedPreview full;
    try { full = Tasks::takeResult(m_cameraDetailWatcher.future()); } catch (...) { /* the zoom keeps the preview */ }
    if (full.image.isNull() || full.file != m_currentFile.toLocalFile() || photoDeveloped())
        return;
    m_cameraDetailSize = full.image.size();
    m_provider->setCameraDetailImage(full.image);
    m_cameraDetailFile = full.file;
    ++m_cameraDetailSerial;
    emit detailChanged();
    emit previewChanged();
}

void ImageEditor::dropCameraDetail()
{
    m_cameraDetailDelay.stop();
    if (m_cameraDetailFile.isEmpty())
        return;
    m_cameraDetailFile.clear();
    m_cameraDetailSize = {};
    m_provider->setCameraDetailImage({});
    emit detailChanged();
    emit previewChanged();
}

void ImageEditor::planPreviewsAhead(const QUrl &target)
{
    const QStringList files = m_imageFilter.localFiles(0, m_imageFilter.count() - 1);
    const QString to = target.toLocalFile();
    const qsizetype from = files.indexOf(m_currentFile.toLocalFile()), at = files.indexOf(to);
    if (at < 0) return;
    if (from >= 0 && from != at) m_travel = from > at ? -1 : 1;
    m_previewAhead->plan(files, to, m_travel);
}

void ImageEditor::restoreBeforeEmbeddedPreview()
{
    if (!m_embeddedPreview) return;
    m_embeddedPreview = false;
    m_provider->setImages(m_restorePreview, m_restoreOriginal);
    m_imageSource = m_restoreImageSource;
    m_originalImageSource = m_restoreOriginalSource;
    m_restorePreview = m_restoreOriginal = QImage();
    emit previewChanged();
}

QString ImageEditor::plainCacheKey() const
{
    return RawSelection::cacheKey(m_currentFile.toLocalFile(), m_raw.cameraProfile,
        m_raw.normalizationEnabled ? rawNormalizationManifest() : QString(), m_raw.lensProfile, m_raw.lensProfileResolved,
        m_raw.lensCorrectionEnabled, m_raw.chromaticAberrationEnabled, m_denoiseBeforeProfile);
}

void ImageEditor::schedulePrefetch()
{
    if (m_neuralAllowed) { m_prefetch->cancel(); return; }
    if (busy() || !hasImage() || !m_currentFile.isLocalFile()) return;
    m_prefetch->plan(m_imageFilter.localFiles(0, m_imageFilter.count() - 1), m_currentFile.toLocalFile(), m_travel);
}

QVariantList ImageEditor::maskRefinementClicks() const
{
    QVariantList clicks;
    for (const auto &click : m_maskRefiner->clicks())
        clicks.append(QVariant(QVariantList{double(click.point.x), double(click.point.y), click.positive}));
    return clicks;
}

void ImageEditor::refreshAiActivity()
{
    QString activity;
    if (m_loadWatcher.isRunning() && m_loadNeural)
        activity = tr("Débruitage IA en cours…");
    else if (m_exportWatcher.isRunning() && m_exportNeural)
        activity = tr("Export : développement pleine résolution avec le débruitage IA…");
    else if (m_objectPicker->analysing())
        activity = tr("Analyse de l'image par le modèle de détection…");
    else if (m_maskRefiner->computing() && m_maskRefiner->usesModel())
        activity = tr("Affinage du masque par le modèle de détection…");
    if (activity == m_aiActivity)
        return;
    m_aiActivity = activity;
    emit aiActivityChanged();
}

void ImageEditor::setBusy(bool busy)
{
    if (m_busy == busy)
        return;
    m_busy = busy;
    emit busyChanged();
}

void ImageEditor::refreshBusyState()
{
    setBusy(m_renderDebounce.isActive() || m_loadWatcher.isRunning() || m_renderWatcher.isRunning() ||
            m_exportWatcher.isRunning() || !m_pendingFile.isEmpty());
}

void ImageEditor::setStatusMessage(const QString &message)
{
    if (m_statusMessage == message)
        return;
    m_statusMessage = message;
    emit statusMessageChanged();
}

void ImageEditor::reportError(const QString &message)
{
    // What the user read, at the time they read it, beside the technical detail logged before it.
    qWarning().noquote() << "IPR | shown:" << message;
    setStatusMessage(message);
    emit errorReported(message);
}

void ImageEditor::reportNewError(const QString &message)
{
    if (m_statusMessage != message)
        reportError(message);
}
