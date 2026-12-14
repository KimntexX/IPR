#include "EditSession.h"

#include "RecipeCodec.h"

#include <QDateTime>
#include <QVariantMap>

namespace RecipeTransfer {

EditRecipe::Settings ontoPhoto(EditRecipe::Settings copied, const EditRecipe::Settings &photo)
{
    copied.geometry = photo.geometry;           // the framing belongs to each photo
    copied.localMasks = photo.localMasks;       // and so do zones drawn on it
    copied.retouches = photo.retouches;
    copied.automaticWhiteBalance = photo.automaticWhiteBalance;
    copied.signature = photo.signature;         // signed through its own command only
    return copied;
}

} // namespace RecipeTransfer

QCborMap EditSession::recipe(const RawDevelopment &raw) const
{
    return RecipeCodec::encodeRecipe(m_settings, raw);
}

std::optional<EditSession::UserImageMetadata> EditSession::open(std::optional<Sidecar::Document> saved,
                                                                int asShotKelvin)
{
    m_settings = {};
    m_settings.temperature = asShotKelvin;
    m_readOnly = false;
    m_history = {};
    m_gesture = false;
    if (!saved)
        return std::nullopt;
    m_settings = std::move(saved->settings);
    m_history = std::move(saved->history);
    m_readOnly = saved->format == Sidecar::Format::Newer;
    return std::move(saved->metadata);
}

void EditSession::settle(const RawDevelopment &raw)
{
    // A development resolved otherwise (a moved resource, a new target) is no edit.
    if (RecipeCodec::settingsOf(m_history.current()) == RecipeCodec::encodeSettings(m_settings))
        m_history.replaceCurrent(recipe(raw));
    else
        m_history.record(recipe(raw));
}

Sidecar::Document EditSession::document(const UserImageMetadata &metadata, const RawDevelopment &raw) const
{
    return {m_settings, metadata, raw, m_history};
}

bool EditSession::record(const RawDevelopment &raw)
{
    if (m_gesture || m_restoring)
        return false;
    return m_history.record(recipe(raw));
}

QVariantList EditSession::steps() const
{
    QVariantList steps;
    for (int step = 0; step < m_history.size(); ++step)
        steps.append(QVariantMap{{QStringLiteral("changes"), m_history.changes(step)}});
    return steps;
}

QVariantList EditSession::snapshots() const
{
    QVariantList snapshots;
    for (const EditHistory::Snapshot &snapshot : m_history.snapshots())
        snapshots.append(QVariantMap{{QStringLiteral("name"), snapshot.name},
                                     {QStringLiteral("created"), QDateTime::fromMSecsSinceEpoch(snapshot.createdMs)}});
    return snapshots;
}

void EditSession::copy(Copied copied)
{
    m_copied = std::move(copied);
    m_hasCopy = true;
}

EditSession::Settings EditSession::pasted(int asShotKelvin, bool neuralApplied, bool denoiseBeforeProfile) const
{
    Settings next = RecipeTransfer::ontoPhoto(m_copied.settings, m_settings);
    next.neuralDenoiseApplied = neuralApplied;
    next.denoiseBeforeProfile = denoiseBeforeProfile;
    if (m_copied.asShot) {   // the target's own as-shot white balance
        next.temperature = asShotKelvin;
        next.tint = 0;
    }
    return next;
}
