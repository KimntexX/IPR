#include "ObjectPicker.h"

#include "Geometry.h"
#include "MaskAssets.h"
#include "MaskControls.h"
#include "Pixels.h"
#include "RenderChain.h"
#include "SegmentationModel.h"
#include "SystemMemory.h"

#include <QCoreApplication>
#include <QScopeGuard>

#include <cmath>
#include <utility>

ObjectPicker::ObjectPicker(ImageToolHost &host, Tasks::TaskRunner &tasks, std::shared_ptr<ImageCacheController> cache,
                           QObject *parent)
    : QObject(parent), m_host(host), m_tasks(tasks), m_cache(std::move(cache))
{
    connect(&m_analysis, &QFutureWatcher<ObjectSelection::Analysis>::finished, this, &ObjectPicker::analysed);
    connect(&m_answer, &QFutureWatcher<Answer>::finished, this, &ObjectPicker::answered);
    connect(&m_analysis, &QFutureWatcherBase::started, this, &ObjectPicker::activityChanged);
    connect(&m_analysis, &QFutureWatcherBase::finished, this, &ObjectPicker::activityChanged);
}

QString ObjectPicker::target() const
{
    switch (m_target) {
    case Target::Mask: return QStringLiteral("mask");
    case Target::Retouch: return QStringLiteral("retouch");
    case Target::None: break;
    }
    return {};
}

RenderJobs::ObjectProposal ObjectPicker::proposal() const
{
    return {m_target, m_proposal, m_proposalSerial, m_mask, m_frame, m_retouchKind};
}

bool ObjectPicker::beginForMask(int mask)
{
    cancel();
    const LocalAdjustments::Masks &masks = m_host.recipe().localMasks;
    if (mask < -1 || mask >= int(masks.size()))
        return false;
    m_mask = mask;
    if (mask < 0)   // a new mask, on the current canvas
        return start(Target::Mask, m_host.recipe().geometry);
    m_maskBase = masks[size_t(mask)];
    return start(Target::Mask, m_maskBase.frame);
}

bool ObjectPicker::beginForRetouch(const QString &kind)
{
    cancel();
    if (!Retouch::kindNamed(kind, m_retouchKind))
        return false;
    return start(Target::Retouch, m_host.recipe().geometry);
}

// The model analyses the canvas once, in a task; clicks placed meanwhile wait for it.
bool ObjectPicker::start(Target target, const Geometry::Settings &frame)
{
    if (!m_host.photoSettled() || m_host.previewSource().isNull()) {
        clear();
        return false;
    }
    if (!m_service || !m_service->enabled()) {
        clear();
        m_message = tr("Autorisez la détection d'objets (IA) dans les préférences pour choisir un objet d'un clic.");
        emit changed();
        return false;
    }
    m_host.toolStarting(this);
    m_target = target;
    m_frame = frame;
    m_generation = m_host.sourceGeneration();
    m_message.clear();
    const auto source = std::make_shared<const ColorPipeline::WorkingImage>(ColorPipeline::sharedCopy(m_host.previewSource()));
    m_analysis.setFuture(m_tasks.submit<ObjectSelection::Analysis>(
        QStringLiteral("object-analysis"), Tasks::Priority::Interactive,
        [source, frame, service = m_service, cache = m_cache](Tasks::Context &context) {
            QString reason;
            auto segmenter = service->segmenter(&reason);
            if (!segmenter)
                return ObjectSelection::Analysis{nullptr, nullptr, reason.isEmpty()
                    ? QCoreApplication::translate("ObjectSelection", "Le modèle de détection n'est pas disponible.") : reason};
            const auto size = source->linearRgba.size();
            const auto admission = cache->acquire({}, SystemMemory::estimateProcessingPeak(
                quint64(size.width) * quint64(size.height)), false).takeResult();
            if (!admission.reservation)
                return ObjectSelection::Analysis{nullptr, nullptr, admission.error};
            const auto release = qScopeGuard([&] { cache->release(admission.reservation); });
            return ObjectSelection::analyse(*source, frame, segmenter, [&] { return context.cancelled(); });
        }).future);
    emit changed();
    return true;
}

void ObjectPicker::analysed()
{
    if (m_target == Target::None)
        return;
    ObjectSelection::Analysis result;
    try {
        result = Tasks::takeResult(m_analysis.future());
    } catch (...) {
        result.error = tr("IPR n’a pas pu analyser cette photo pour créer le masque. Vous pouvez tracer la zone au pinceau.");
    }
    if (m_generation != m_host.sourceGeneration()) {
        clear();
        emit changed();
        return;
    }
    if (!result.embedding || !result.segmenter) {
        const QString reason = result.error;
        clear();
        m_message = reason;
        emit changed();
        return;
    }
    m_segmenter = std::move(result.segmenter);
    m_embedding = std::move(result.embedding);
    if (m_service)
        m_service->refreshEngine();   // the preferences show the engine used
    if (!m_clicks.empty())
        answerClicks();
    emit changed();
}

void ObjectPicker::addClick(double x, double y, bool positive)
{
    if (m_target == Target::None || !std::isfinite(x) || !std::isfinite(y))
        return;
    m_clicks.push_back({ipr::Point2f(float(x), float(y)), positive});
    if (m_embedding && !m_answer.isRunning())
        answerClicks();
    emit changed();
}

void ObjectPicker::removeClick(int index)
{
    if (m_target == Target::None || index < 0 || index >= int(m_clicks.size()))
        return;
    m_clicks.erase(m_clicks.begin() + index);
    if (m_clicks.empty()) {
        const bool wasVisible = bool(m_proposal);
        m_proposal.reset();
        m_answeredClicks.clear();
        m_message.clear();
        if (wasVisible)
            m_host.proposalChanged();
    } else if (m_embedding && !m_answer.isRunning()) {
        answerClicks();
    }
    emit changed();
}

// The decoder answers in a few tens of milliseconds; clicks placed meanwhile are answered next.
void ObjectPicker::answerClicks()
{
    if (!m_embedding || !m_segmenter || m_clicks.empty())
        return;
    m_answeredClicks = m_clicks;
    m_answer.setFuture(m_tasks.submit<Answer>(
        QStringLiteral("object-click"), Tasks::Priority::Interactive,
        [segmenter = m_segmenter, embedding = m_embedding, clicks = m_clicks](Tasks::Context &) {
            Answer answer;
            answer.mask = ObjectSelection::select(*segmenter, *embedding, clicks, &answer.error);
            return answer;
        }).future);
}

void ObjectPicker::answered()
{
    if (m_target == Target::None)
        return;
    Answer answer;
    try {
        answer = Tasks::takeResult(m_answer.future());
    } catch (...) {
        answer.error = tr("Le modèle de détection n’a proposé aucun masque. Essayez un autre clic ou utilisez le pinceau.");
    }
    if (m_clicks.empty()) {
        emit changed();
        return;
    }
    if (!(m_answeredClicks == m_clicks)) {
        answerClicks();
        emit changed();
        return;
    }
    m_proposal = std::move(answer.mask);
    m_message = answer.error;
    ++m_proposalSerial;
    m_host.proposalChanged();
    emit changed();
}

int ObjectPicker::apply(const QString &combine)
{
    if (m_target == Target::None || !m_proposal || busy() || !(m_answeredClicks == m_clicks) ||
        m_host.fullResolution().isNull())
        return -1;
    QString error;
    const QString name = MaskAssets::store(m_host.photoPath(), *m_proposal, &error);
    if (name.isEmpty()) {
        m_message = tr("Impossible d'enregistrer l'objet : %1").arg(error);
        emit changed();
        return -1;
    }
    const Target target = m_target;
    const auto pixels = m_proposal;
    const auto clicks = m_clicks;
    const int mask = m_mask;
    const LocalAdjustments::Mask base = m_maskBase;
    const Geometry::Settings frame = m_frame;
    const Retouch::Kind kind = m_retouchKind;
    clear();
    const EditRecipe::Settings &recipe = m_host.recipe();
    int result = -1;
    if (target == Target::Mask) {
        if (mask >= int(recipe.localMasks.size()) || (mask >= 0 && !(recipe.localMasks[size_t(mask)] == base))) {
            m_message = tr("Le masque a changé pendant la sélection : choisissez l'objet de nouveau.");
            m_host.proposalChanged();
            emit changed();
            return -1;
        }
        LocalAdjustments::Shape shape;
        shape.kind = LocalAdjustments::Kind::Object;
        if (!LocalAdjustments::combineNamed(combine, shape.combine))
            shape.combine = LocalAdjustments::Combine::Add;
        shape.objectAsset = name;
        shape.objectClicks = clicks;
        shape.objectPixels = pixels;
        auto next = recipe.localMasks;
        const int index = mask >= 0 ? mask : int(next.size());
        if (mask < 0) {
            LocalAdjustments::Mask created;
            created.frame = frame;
            created.name = MaskControls::freshName(next);
            shape.combine = LocalAdjustments::Combine::Add;
            created.shapes.push_back(std::move(shape));
            next.push_back(std::move(created));
        } else {
            next[size_t(mask)].shapes.push_back(std::move(shape));
        }
        if (m_host.commitLocalMasks(std::move(next)))
            result = index;
    } else {
        Retouch::Operation operation;
        operation.frame = frame;
        operation.kind = kind;
        operation.objectAsset = name;
        operation.objectPixels = pixels;
        // A heal or a clone comes with a source, as after a first stroke; the user can move it.
        if (kind != Retouch::Kind::Remove) {
            const ColorPipeline::WorkingImage &source = m_host.previewSource();
            if (!source.isNull()) {
                const ipr::Image rgb = Geometry::warpRgb(ipr::withoutAlpha(source.linearRgba), recipe.geometry,
                                                         RenderChain::geometryQuality(m_host.previewPixelScale()));
                operation.source = Retouch::suggestSourceOnCanvas(
                    rgb, operation, recipe.geometry, source.linearRgba.size(),
                    RenderChain::photoPresence(source, recipe.geometry, m_host.previewPixelScale()));
            }
        }
        auto next = recipe.retouches;
        next.push_back(std::move(operation));
        if (m_host.commitRetouches(std::move(next)))
            result = int(m_host.recipe().retouches.size()) - 1;
    }
    if (result < 0)
        m_message = tr("Cet objet dépasse la capacité de la recette.");
    m_host.proposalChanged();
    emit changed();
    return result;
}

void ObjectPicker::cancel()
{
    if (m_target == Target::None && m_message.isEmpty())
        return;
    m_tasks.cancel(QStringLiteral("object-analysis"));
    m_tasks.cancel(QStringLiteral("object-click"));
    const bool wasVisible = bool(m_proposal);
    clear();
    if (wasVisible)
        m_host.proposalChanged();
    emit changed();
}

void ObjectPicker::clear()
{
    m_target = Target::None;
    m_mask = -1;
    m_maskBase = {};
    m_segmenter.reset();
    m_embedding.reset();
    m_clicks.clear();
    m_answeredClicks.clear();
    m_proposal.reset();
    m_message.clear();
}
