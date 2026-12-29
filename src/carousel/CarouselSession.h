#ifndef IPR_CAROUSEL_CAROUSELSESSION_H
#define IPR_CAROUSEL_CAROUSELSESSION_H

#include "CarouselProject.h"
#include "ExportService.h"
#include "TaskRunner.h"

#include <QColor>
#include <QDateTime>
#include <QFutureWatcher>
#include <QHash>
#include <QObject>
#include <QPointF>
#include <QRectF>
#include <QStringList>
#include <QTemporaryDir>
#include <QUrl>
#include <QVariantList>

#include <memory>
#include <vector>

class ImageCacheController;

// The carousel being composed (issue #95), for its window: the project with undo, previews
// of the photos rendered with their recipe, saving, and the export of the pages to a folder
// or for drive-photo. Photos are referred to, never modified.
class CarouselSession final : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QVariantList formats READ formats CONSTANT)
    Q_PROPERTY(QString format READ format NOTIFY projectChanged)
    Q_PROPERTY(int pages READ pages NOTIFY projectChanged)
    Q_PROPERTY(int pageWidth READ pageWidth NOTIFY projectChanged)
    Q_PROPERTY(int pageHeight READ pageHeight NOTIFY projectChanged)
    Q_PROPERTY(QVariantList frames READ frames NOTIFY framesChanged)
    Q_PROPERTY(QColor backgroundColour READ backgroundColour NOTIFY projectChanged)
    Q_PROPERTY(QString backgroundName READ backgroundName NOTIFY projectChanged)
    Q_PROPERTY(QUrl backgroundPreview READ backgroundPreview NOTIFY framesChanged)
    Q_PROPERTY(double backgroundBlur READ backgroundBlur NOTIFY projectChanged)
    Q_PROPERTY(double backgroundDim READ backgroundDim NOTIFY projectChanged)
    // The pages one copy of the background photo covers; it repeats along the strip.
    Q_PROPERTY(int backgroundSpan READ backgroundSpan NOTIFY framesChanged)
    // Photos the user took out of the window's ribbon (file URLs), until the next carousel.
    Q_PROPERTY(QStringList hiddenPhotos READ hiddenPhotos NOTIFY hiddenPhotosChanged)
    // Guides in page pixels: Instagram's 3:4 grid crop, the zone free of TikTok's buttons.
    Q_PROPERTY(QRectF gridCrop READ gridCrop NOTIFY projectChanged)
    Q_PROPERTY(QRectF safeArea READ safeArea NOTIFY projectChanged)
    Q_PROPERTY(int instagramMaxPages READ instagramMaxPages CONSTANT)
    Q_PROPERTY(int maxPages READ maxPages CONSTANT)
    Q_PROPERTY(QUrl file READ file NOTIFY fileChanged)
    Q_PROPERTY(QString title READ title NOTIFY fileChanged)
    Q_PROPERTY(bool modified READ modified NOTIFY fileChanged)
    Q_PROPERTY(bool canUndo READ canUndo NOTIFY projectChanged)
    Q_PROPERTY(bool canRedo READ canRedo NOTIFY projectChanged)
    Q_PROPERTY(bool exporting READ exporting NOTIFY exportChanged)
    Q_PROPERTY(double exportProgress READ exportProgress NOTIFY exportChanged)
    Q_PROPERTY(QString message READ message NOTIFY messageChanged)
    Q_PROPERTY(bool messageIsError READ messageIsError NOTIFY messageChanged)
    // The photos being rendered since the queue was last empty: shown while they load.
    Q_PROPERTY(bool loading READ loading NOTIFY loadingChanged)
    Q_PROPERTY(int loadedPhotos READ loadedPhotos NOTIFY loadingChanged)
    Q_PROPERTY(int photosToLoad READ photosToLoad NOTIFY loadingChanged)

public:
    // The margin of the first draft and the snapping reach, in page heights.
    static constexpr double draftMargin = 0.04;
    static constexpr double snapTolerance = 0.012;
    static constexpr int previewExtent = 1600;
    static constexpr int undoDepth = 100;

    // Gives the decoder for the next renders, on the GUI thread: the editor saves the open
    // photo's recipe first, so the carousel shows the latest edits.
    using DecoderSource = std::function<ExportService::Decoder()>;

    CarouselSession(DecoderSource decoders, std::shared_ptr<ImageCacheController> memory, QObject *parent = nullptr);
    ~CarouselSession() override;

    QVariantList formats() const;
    QString format() const;
    int pages() const { return m_project.pages; }
    int pageWidth() const;
    int pageHeight() const;
    QVariantList frames() const;
    QColor backgroundColour() const { return m_project.background.colour; }
    QString backgroundName() const;
    QUrl backgroundPreview() const;
    double backgroundBlur() const { return m_project.background.blur; }
    double backgroundDim() const { return m_project.background.dim; }
    int backgroundSpan() const;
    QStringList hiddenPhotos() const { return m_hiddenPhotos; }
    QRectF gridCrop() const;
    QRectF safeArea() const;
    int instagramMaxPages() const { return CarouselProject::instagramMaxPages; }
    int maxPages() const { return CarouselProject::maxPages; }
    QUrl file() const { return m_file.isEmpty() ? QUrl() : QUrl::fromLocalFile(m_file); }
    QString title() const;
    bool modified() const { return m_modified; }
    bool canUndo() const { return !m_undo.empty(); }
    bool canRedo() const { return !m_redo.empty(); }
    bool exporting() const { return m_exporting; }
    double exportProgress() const { return m_exportProgress; }
    QString message() const { return m_message; }
    bool messageIsError() const { return m_messageIsError; }
    bool loading() const { return m_loadTotal > 0; }
    int loadedPhotos() const { return m_loadDone; }
    int photosToLoad() const { return m_loadTotal; }
    const CarouselProject::Project &project() const { return m_project; }

    // A new carousel from photos (file URLs, in the ribbon order), one per page; empty for a
    // blank carousel.
    Q_INVOKABLE void newCarousel(const QStringList &urls);
    Q_INVOKABLE bool open(const QUrl &file);
    Q_INVOKABLE bool save();
    Q_INVOKABLE bool saveAs(const QUrl &file);
    Q_INVOKABLE void setFormat(const QString &key);
    Q_INVOKABLE void addPhotos(const QStringList &urls);
    // A photo dropped on a page, fitted inside it; past the last page, appended as a new draft.
    Q_INVOKABLE void addPhotoAt(const QString &url, int page);
    // Takes a photo out of the ribbon's choices, or brings them all back; the files stay.
    Q_INVOKABLE void hidePhoto(const QString &url);
    Q_INVOKABLE void showAllPhotos();
    Q_INVOKABLE void insertPage(int at);
    Q_INVOKABLE void removePage(int page);
    Q_INVOKABLE void movePage(int from, int to);
    // The frame's rectangle (page units) after snapping, without changing anything: for the
    // drag in progress.
    Q_INVOKABLE QRectF snapped(int frame, const QRectF &rect) const;
    Q_INVOKABLE void setFrameRect(int frame, const QRectF &rect);
    // Drags the photo inside its frame by a share of the frame's size.
    Q_INVOKABLE void panFrame(int frame, double dx, double dy);
    Q_INVOKABLE void setFrameZoom(int frame, double zoom);
    Q_INVOKABLE void turnFrame(int frame);
    // Makes the frame cover its page (fill) or fit whole inside it.
    Q_INVOKABLE void fitFrame(int frame, bool fill);
    Q_INVOKABLE void arrangeFrame(int frame, bool toFront);
    Q_INVOKABLE void removeFrame(int frame);
    Q_INVOKABLE void setBackgroundColour(const QColor &colour);
    Q_INVOKABLE void setBackgroundImage(const QUrl &photo);
    Q_INVOKABLE void setBackgroundBlur(double blur);
    Q_INVOKABLE void setBackgroundDim(double dim);
    Q_INVOKABLE void undo();
    Q_INVOKABLE void redo();
    // Renders the previews again for photos whose recipe changed since.
    Q_INVOKABLE void refreshPhotos();
    Q_INVOKABLE QString suggestedName() const;
    // Exports the pages into the folder as <name>_01.jpg... Never replaces a file.
    Q_INVOKABLE void exportPages(const QUrl &folder, const QString &name, int quality);
    // Exports the pages into a temporary folder, then emits readyToSend with their paths.
    Q_INVOKABLE void preparePagesForSending(int quality);
    Q_INVOKABLE void cancelExport();
    Q_INVOKABLE void clearMessage();

signals:
    void projectChanged();
    void framesChanged();
    void fileChanged();
    void exportChanged();
    void messageChanged();
    void loadingChanged();
    void hiddenPhotosChanged();
    void readyToSend(const QStringList &paths);

private:
    struct Preview {
        QString file;        // JPEG in the scratch folder, empty while rendering
        QSize size;          // rendered size, before the frame's turns
        QDateTime recipe;    // sidecar time when rendered
        bool failed = false;
        QHash<int, QString> turned; // quarter turns -> JPEG
    };
    struct DraftRecord {
        QRectF rect;
        int firstPage = 0;
        int span = 1;
    };
    struct PreviewResult {
        QString photo;
        QImage image;
        QString error;
    };
    struct ExportResult {
        QStringList written;
        QStringList missing;
        QString error;
        bool cancelled = false;
        bool forSending = false;
        QString folder;
    };

    void change(const std::function<void(CarouselProject::Project &)> &edit);
    void replaceProject(CarouselProject::Project project, const QString &file);
    bool validFrame(int frame) const;
    void setMessage(const QString &message, bool error);
    void requestPreview(const QString &photo);
    void startNextPreview();
    void previewFinished();
    QString previewFor(const QString &photo, int quarterTurns) const;
    QSizeF photoSize(const QString &photo, int quarterTurns) const;
    void refitDrafts(const QString &photo);
    // Appends the photos as a first draft, one per page, and remembers the draft rectangles.
    void appendPhotos(CarouselProject::Project &project, const QStringList &paths);
    void startExport(const QString &folder, const QString &base, int quality, bool forSending);
    void exportFinished();

    DecoderSource m_decoders;
    std::shared_ptr<ImageCacheController> m_memory;
    Tasks::TaskRunner m_tasks{2, 30000};
    CarouselProject::Project m_project;
    std::vector<CarouselProject::Project> m_undo;
    std::vector<CarouselProject::Project> m_redo;
    QString m_file;
    bool m_modified = false;
    QTemporaryDir m_scratch;
    std::shared_ptr<QTemporaryDir> m_sending;
    mutable QHash<QString, Preview> m_previews;
    QHash<QString, DraftRecord> m_drafts;
    QStringList m_previewQueue;
    QString m_previewing;
    ImageCacheController::CancelToken m_previewCancel;
    QFutureWatcher<PreviewResult> m_previewWatcher;
    ImageCacheController::CancelToken m_exportCancel;
    QFutureWatcher<ExportResult> m_exportWatcher;
    bool m_exporting = false;
    double m_exportProgress = 0;
    QString m_message;
    bool m_messageIsError = false;
    int m_loadTotal = 0;
    QStringList m_hiddenPhotos;
    double m_backgroundRatio = 0; // estimated before its preview
    int m_loadDone = 0;
};

#endif // IPR_CAROUSEL_CAROUSELSESSION_H
