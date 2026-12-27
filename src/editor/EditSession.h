#ifndef IPR_EDITOR_EDITSESSION_H
#define IPR_EDITOR_EDITSESSION_H

#include "EditHistory.h"
#include "EditRecipe.h"
#include "Sidecar.h"

#include <QCborMap>
#include <QScopeGuard>
#include <QString>
#include <QVariantList>

#include <optional>

// What a copied recipe leaves to each photo it reaches: the framing, the zones drawn on the
// photo (masks, retouches), its white balance mode and its signature. Shared by pasting and by applying a
// recipe to a selection.
namespace RecipeTransfer {
EditRecipe::Settings ontoPhoto(EditRecipe::Settings copied, const EditRecipe::Settings &photo);
} // namespace RecipeTransfer

// The edit of the open photo (palier E6 of plan-imageeditor-orchestrateur): its recipe, its
// history and the rules that record a step, the state of its companion file, and the copied
// recipe. The editor keeps the signals, the rendering and the development these changes start.
class EditSession
{
public:
    using Settings = EditRecipe::Settings;
    using RawDevelopment = EditRecipe::RawDevelopment;
    using UserImageMetadata = EditRecipe::UserImageMetadata;

    // The recipe of the open photo; the editor's commands change it, then record the step.
    const Settings &settings() const { return m_settings; }
    Settings &settings() { return m_settings; }
    // The recipe with its development, as the history and the companion file keep it.
    QCborMap recipe(const RawDevelopment &raw) const;

    // A photo opens with a new recipe at its as-shot temperature, or with its saved recipe and
    // history; the saved annotations are returned. A gesture under way ends.
    std::optional<UserImageMetadata> open(std::optional<Sidecar::Document> saved, int asShotKelvin);
    // Once the development is known: an unchanged saved recipe is the current step again, a
    // recipe saved outside the history (a batch application) becomes a new step.
    void settle(const RawDevelopment &raw);
    // The companion file came from a newer IPR: it is read, never written.
    bool readOnly() const { return m_readOnly; }
    Sidecar::Document document(const UserImageMetadata &metadata, const RawDevelopment &raw) const;

    // A slider or a drag is one step, whatever its moves.
    void beginGesture() { m_gesture = true; }
    void endGesture() { m_gesture = false; }
    bool inGesture() const { return m_gesture; }
    // While a step is restored, its changes record nothing.
    [[nodiscard]] auto restoring()
    {
        m_restoring = true;
        return qScopeGuard([this] { m_restoring = false; });
    }
    // Records the recipe as a step, outside a gesture or a restoration; true when one was added.
    bool record(const RawDevelopment &raw);
    EditHistory &history() { return m_history; }
    const EditHistory &history() const { return m_history; }
    // For QML: each step's changes, and each snapshot's name and date.
    QVariantList steps() const;
    QVariantList snapshots() const;

    struct Copied
    {
        Settings settings;
        int neuralStrength = 0;   // the network's, when it was applied
        QString neuralModelId;
        bool asShot = false;      // the copied white balance was the photo's as-shot one
    };
    void copy(Copied copied);
    bool hasCopy() const { return m_hasCopy; }
    const Copied &copied() const { return m_copied; }
    // The copied recipe onto the open photo, which keeps what RecipeTransfer leaves to it; an
    // as-shot white balance becomes this photo's own.
    Settings pasted(int asShotKelvin, bool neuralApplied, bool denoiseBeforeProfile) const;

private:
    Settings m_settings;
    EditHistory m_history;
    bool m_readOnly = false;
    bool m_gesture = false;
    bool m_restoring = false;
    Copied m_copied;
    bool m_hasCopy = false;
};

#endif // IPR_EDITOR_EDITSESSION_H
