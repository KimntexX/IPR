#include "MaskRefiner.h"

#include "SegmentationModel.h"
#include "SystemMemory.h"

#include <QScopeGuard>

#include <cmath>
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
    m_byModel = false;
    m_clicks.clear();
    m_session.reset();
    compute();
}

void MaskRefiner::addClick(double x, double y, bool positive)
{
    if (preview() < 0 || !m_byModel || !std::isfinite(x) || !std::isfinite(y) || x < 0.0 || x > 1.0 || y < 0.0 || y > 1.0)
        return;
    m_clicks.push_back({ipr::Point2f(float(x), float(y)), positive});
    if (!m_active)
        compute();
    else
        emit changed();
}

void MaskRefiner::removeClick(int index)
{
    if (preview() < 0 || index < 0 || index >= int(m_clicks.size()))
        return;
    m_clicks.erase(m_clicks.begin() + index);
    if (!m_active)
        compute();
    else
        emit changed();
}

// The gesture and the clicks placed so far: from the analysis already made when it shows them all.
void MaskRefiner::compute()
{
    m_message.clear();
    m_active = true;
    m_answeredClicks = m_clicks;
    m_analysing = !m_session || !MaskRefinement::covers(*m_session, m_clicks);
    emit changed();
    if (!m_analysing) {
        m_watcher.setFuture(m_tasks.submit<MaskRefinement::Proposal>(
            QStringLiteral("mask-refinement"), Tasks::Priority::Interactive,
            [session = m_session, clicks = m_clicks](Tasks::Context &) {
                return MaskRefinement::answer(session, clicks);
            }).future);
        return;
    }
    const auto source = std::make_shared<const ColorPipeline::WorkingImage>(ColorPipeline::sharedCopy(m_host.fullResolution()));
    // The model is loaded (and its files checked) in the task, not on the interface thread.
    MaskRefinement::SegmenterProvider segmenter;
    if (m_service)
        segmenter = [service = m_service] { return service->segmenter(); };
    m_watcher.setFuture(m_tasks.submit<MaskRefinement::Proposal>(
        QStringLiteral("mask-refinement"), Tasks::Priority::Interactive,
        [source, base = m_base, cache = m_cache, segmenter, clicks = m_clicks](Tasks::Context &context) {
            const auto size = source->linearRgba.size();
            const auto bytes = SystemMemory::estimateProcessingPeak(quint64(size.width) * size.height);
            const auto admission = cache->acquire({}, bytes, false).takeResult();
            if (!admission.reservation)
                return MaskRefinement::Proposal{{}, admission.error, false, {}};
            const auto release = qScopeGuard([&] { cache->release(admission.reservation); });
            return MaskRefinement::propose(*source, base, [&] { return context.cancelled(); }, segmenter, clicks);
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
            // A click the model cannot answer is withdrawn: the correction shown stays.
            if (preview() >= 0 && !result.model) {
                if (m_clicks == m_answeredClicks && !m_clicks.empty())
                    m_clicks.pop_back();
            } else {
                m_correction = std::move(result.correction);
                m_byModel = result.model;
                m_session = std::move(result.session);
            }
            if (result.model && m_service)
                m_service->refreshEngine();   // the preferences show the engine used
        } catch (...) {
            m_message = tr("Impossible de calculer l’affinage.");
        }
        if (preview() >= 0) {
            m_host.proposalChanged();
            // Clicks placed or withdrawn while the answer was under way.
            if (m_message.isEmpty() && !(m_clicks == m_answeredClicks)) {
                compute();
                return;
            }
        } else {
            m_target = -1;
            m_base = {};
            m_session.reset();
        }
    }
    emit changed();
}

bool MaskRefiner::apply()
{
    const int mask = preview();
    if (mask < 0 || m_active || !canRefine(mask) || !(m_host.recipe().localMasks[size_t(mask)] == m_base))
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
    m_clicks.clear();
    m_session.reset();
    m_message.clear();
    if (wasVisible)
        m_host.proposalChanged();
    emit changed();
}
