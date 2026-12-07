#ifndef IPR_EDITOR_MASKREFINER_H
#define IPR_EDITOR_MASKREFINER_H

#include "ImageCacheController.h"
#include "ImageToolHost.h"
#include "MaskRefinement.h"
#include "TaskRunner.h"

#include <QFutureWatcher>
#include <QObject>
#include <QString>

#include <memory>

class SegmentationService;

// The refinement of a mask's edges (palier E8 of plan-imageeditor-orchestrateur): computed in a task
// on the photo at full resolution, by the segmentation model when it is allowed, else by the
// image's own edges. The correction shows on the preview until it is applied or cancelled; a
// result for a former photo or a mask changed meanwhile is dropped.
class MaskRefiner final : public QObject
{
    Q_OBJECT

public:
    MaskRefiner(ImageToolHost &host, Tasks::TaskRunner &tasks, std::shared_ptr<ImageCacheController> cache,
                QObject *parent = nullptr);

    // The segmentation model's service, owned elsewhere; null: the image's edges only.
    void setService(SegmentationService *service) { m_service = service; }

    bool canRefine(int mask) const;
    void refine(int mask);
    bool apply();
    void cancel();

    bool busy() const { return m_active; }
    bool computing() const { return m_watcher.isRunning(); }
    // The mask whose correction shows, or -1.
    int preview() const { return m_correction.runs.isEmpty() ? -1 : m_target; }
    const MaskRaster::Correction &correction() const { return m_correction; }
    QString message() const { return m_message; }
    bool byModel() const { return m_byModel; }
    bool usesModel() const { return m_service != nullptr; }

signals:
    void changed();
    // The computation started or ended.
    void activityChanged();

private:
    void finished();

    ImageToolHost &m_host;
    Tasks::TaskRunner &m_tasks;
    std::shared_ptr<ImageCacheController> m_cache;
    SegmentationService *m_service = nullptr;

    int m_target = -1;
    bool m_active = false;
    quint64 m_generation = 0;
    LocalAdjustments::Mask m_base;
    MaskRaster::Correction m_correction;
    QString m_message;
    bool m_byModel = false;
    QFutureWatcher<MaskRefinement::Proposal> m_watcher;
};

#endif // IPR_EDITOR_MASKREFINER_H
