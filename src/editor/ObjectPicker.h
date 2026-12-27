#ifndef IPR_EDITOR_OBJECTPICKER_H
#define IPR_EDITOR_OBJECTPICKER_H

#include "ImageCacheController.h"
#include "ImageToolHost.h"
#include "ObjectSelection.h"
#include "RenderJobs.h"
#include "TaskRunner.h"

#include <QFutureWatcher>
#include <QObject>
#include <QString>

#include <memory>
#include <vector>

class SegmentationService;

// An object chosen by clicks (B6), as a new mask, a shape added to a mask, or a retouch zone
// (palier E8 of plan-imageeditor-orchestrateur). The model analyses the canvas once in a task;
// each click is answered in a few tens of milliseconds, and clicks placed meanwhile wait. Nothing
// changes in the recipe before apply; the proposal shows on the preview until then.
class ObjectPicker final : public QObject
{
    Q_OBJECT

public:
    using Target = RenderJobs::ObjectProposal::Target;

    ObjectPicker(ImageToolHost &host, Tasks::TaskRunner &tasks, std::shared_ptr<ImageCacheController> cache,
                 QObject *parent = nullptr);

    // The segmentation model's service, owned elsewhere; null: the selection is refused.
    void setService(SegmentationService *service) { m_service = service; }

    // A new mask (-1), or a shape added to mask `mask`, on the canvas that mask was drawn on.
    bool beginForMask(int mask);
    // A retouch of `kind` ("remove", "heal" or "clone") whose zone is the object.
    bool beginForRetouch(const QString &kind);
    void addClick(double x, double y, bool positive);
    // Takes back one click, by its place among the clicks; the others keep their order.
    void removeClick(int index);
    // The index of the mask or retouch made, or -1 with a message.
    int apply(const QString &combine);
    void cancel();

    // "mask", "retouch", or empty when no selection runs.
    QString target() const;
    bool busy() const { return m_analysis.isRunning() || m_answer.isRunning(); }
    bool analysing() const { return m_analysis.isRunning(); }
    bool ready() const { return bool(m_embedding); }
    bool hasProposal() const { return bool(m_proposal); }
    int clicks() const { return int(m_clicks.size()); }
    QString message() const { return m_message; }
    // What the preview shows of the selection under way.
    RenderJobs::ObjectProposal proposal() const;

signals:
    void changed();
    // The model's analysis started or ended.
    void activityChanged();

private:
    struct Answer
    {
        std::shared_ptr<const ipr::Image> mask;
        QString error;
    };

    bool start(Target target, const Geometry::Settings &frame);
    void analysed();
    void answerClicks();
    void answered();
    void clear();

    ImageToolHost &m_host;
    Tasks::TaskRunner &m_tasks;
    std::shared_ptr<ImageCacheController> m_cache;
    SegmentationService *m_service = nullptr;

    Target m_target = Target::None;
    int m_mask = -1;
    Retouch::Kind m_retouchKind = Retouch::Kind::Remove;
    Geometry::Settings m_frame;
    quint64 m_generation = 0;
    LocalAdjustments::Mask m_maskBase;   // the target mask when the selection began
    std::shared_ptr<ipr::neural::ObjectSegmenter> m_segmenter;
    std::shared_ptr<const ipr::neural::ImageEmbedding> m_embedding;
    std::vector<LocalAdjustments::ObjectClick> m_clicks;
    std::vector<LocalAdjustments::ObjectClick> m_answeredClicks;   // what the proposal answers
    std::shared_ptr<const ipr::Image> m_proposal;
    quint64 m_proposalSerial = 0;   // tells the render's caches one proposal from the next
    QString m_message;
    QFutureWatcher<ObjectSelection::Analysis> m_analysis;
    QFutureWatcher<Answer> m_answer;
};

#endif // IPR_EDITOR_OBJECTPICKER_H
