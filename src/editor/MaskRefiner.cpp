#include "MaskRefiner.h"

#include "SegmentationModel.h"
#include "SystemMemory.h"

#include <QScopeGuard>

#include <utility>

MaskRefiner::MaskRefiner(ImageToolHost &host, Tasks::TaskRunner &tasks, std::shared_ptr<ImageCacheController> cache,
                         QObject *parent)
    : QObject(parent), m_host(host), m_tasks(tasks), m_cache(std::move(cache))
{
    connect(&m_watcher, &QFutureWatcher<MaskRefinement::Proposal>::finished, this, &MaskRefiner::finished);
    connect(&m_watcher, &QFutureWatcherBase::started, this, &MaskRefiner::activityChanged);
    connect(&m_watcher, &QFutureWatcherBase::finished, this, &MaskRefiner::activityChanged);
}

bool MaskRefiner::canRefine(int mask) const
{
    const LocalAdjustments::Masks &masks = m_host.recipe().localMasks;
    return mask >= 0 && mask < int(masks.size()) && !m_host.fullResolution().isNull() && !m_host.fullResolutionIsProxy() &&
           m_host.photoSettled() && MaskRefinement::eligible(masks[size_t(mask)]);
}

void MaskRefiner::refine(int mask)
{
    if (m_active || preview() >= 0 || !canRefine(mask))
        return;
    m_host.toolStarting(this);
    m_target = mask;
    m_generation = m_host.sourceGeneration();
    m_base = m_host.recipe().localMasks[size_t(mask)];
    m_message.clear();
    m_byModel = false;
    m_active = true;
    emit changed();
    const auto source = std::make_shared<const ColorPipeline::WorkingImage>(ColorPipeline::sharedCopy(m_host.fullResolution()));
    // The model is loaded (and its files checked) in the task, not on the interface thread.
    MaskRefinement::SegmenterProvider segmenter;
    if (m_service)
        segmenter = [service = m_service] { return service->segmenter(); };
    m_watcher.setFuture(m_tasks.submit<MaskRefinement::Proposal>(
        QStringLiteral("mask-refinement"), Tasks::Priority::Interactive,
        [source, base = m_base, cache = m_cache, segmenter](Tasks::Context &context) {
            const auto size = source->linearRgba.size();
            const auto bytes = SystemMemory::estimateProcessingPeak(quint64(size.width) * size.height);
            const auto admission = cache->acquire({}, bytes, false).takeResult();
            if (!admission.reservation)
                return MaskRefinement::Proposal{{}, admission.error};
            const auto release = qScopeGuard([&] { cache->release(admission.reservation); });
            return MaskRefinement::propose(*source, base, [&] { return context.cancelled(); }, segmenter);
        }).future);
}

void MaskRefiner::finished()
{
    m_active = false;
    const int mask = m_target;
    if (m_generation == m_host.sourceGeneration() && canRefine(mask) &&
        m_host.recipe().localMasks[size_t(mask)] == m_base) {
        try {
            auto result = Tasks::takeResult(m_watcher.future());
            m_message = std::move(result.error);
            m_correction = std::move(result.correction);
            m_byModel = result.model;
            if (result.model && m_service)
                m_service->refreshEngine();   // the preferences show the engine used
        } catch (...) {
            m_message = tr("Impossible de calculer l’affinage.");
        }
        if (preview() >= 0) {
            m_host.proposalChanged();
        } else {
            m_target = -1;
            m_base = {};
        }
    }
    emit changed();
}

bool MaskRefiner::apply()
{
    const int mask = preview();
    if (mask < 0 || !canRefine(mask) || !(m_host.recipe().localMasks[size_t(mask)] == m_base))
        return false;
    auto next = m_host.recipe().localMasks;
    LocalAdjustments::Shape shape;
    shape.kind = LocalAdjustments::Kind::RasterCorrection;
    shape.raster = m_correction;
    next[size_t(mask)].shapes.push_back(std::move(shape));
    if (m_host.commitLocalMasks(std::move(next)))
        return true;
    m_message = tr("Cette correction dépasse la capacité de la recette.");
    emit changed();
    return false;
}

void MaskRefiner::cancel()
{
    if (m_target < 0 && m_message.isEmpty())
        return;
    const bool wasVisible = preview() >= 0;
    if (m_active)
        m_tasks.cancel(QStringLiteral("mask-refinement"));
    m_target = -1;
    m_base = {};
    m_correction = {};
    m_message.clear();
    if (wasVisible)
        m_host.proposalChanged();
    emit changed();
}
