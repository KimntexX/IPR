#include "EditSession.h"

#include "RecipeCodec.h"

#include <QCoreApplication>
#include <QVariantMap>

#include <iostream>

namespace {

bool check(bool condition, const char *message)
{
    if (condition)
        return true;
    std::cerr << "FAILED: " << message << '\n';
    return false;
}

EditRecipe::Settings framed(float rotation, bool automatic)
{
    EditRecipe::Settings settings;
    settings.geometry.rotation = rotation;
    settings.localMasks.resize(1);
    settings.retouches.resize(2);
    settings.automaticWhiteBalance = automatic;
    return settings;
}

} // namespace

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    const EditRecipe::RawDevelopment raw;

    {
        // A copied recipe leaves each photo its framing, zones and white balance mode.
        EditRecipe::Settings copied = framed(-3.0f, false);
        copied.brightness = 0.6f;
        copied.temperature = 3100;
        const EditRecipe::Settings photo = framed(8.0f, true);
        const auto result = RecipeTransfer::ontoPhoto(copied, photo);
        if (!check(result.brightness == 0.6f && result.temperature == 3100 && result.geometry.rotation == 8.0f &&
                       result.localMasks.size() == 1 && result.retouches.size() == 2 && result.automaticWhiteBalance,
                   "the transfer keeps the photo's own framing, zones and white balance mode")) return 1;
    }
    {
        // A photo without companion opens at its as-shot temperature, with an opening step.
        EditSession session;
        session.beginGesture();
        if (!check(!session.open(std::nullopt, 5100) && session.settings().temperature == 5100 &&
                       session.history().isEmpty() && !session.readOnly() && !session.inGesture(),
                   "a photo without companion opens fresh, a gesture ended")) return 1;
        session.settle(raw);
        if (!check(session.history().size() == 1 && session.history().position() == 0, "the opening is the first step"))
            return 1;
    }
    {
        // A saved recipe and history come back; an unchanged recipe stays the current step.
        EditSession saving;
        saving.open(std::nullopt, 5000);
        saving.settle(raw);
        saving.settings().brightness = 0.3f;
        if (!check(saving.record(raw), "an edit becomes a step")) return 1;
        Sidecar::Document document = saving.document({}, raw);
        document.metadata.rating = 4;
        document.format = Sidecar::Format::Newer;

        EditSession opened;
        const auto metadata = opened.open(document, 6000);
        if (!check(metadata && metadata->rating == 4 && opened.readOnly() && opened.settings().brightness == 0.3f &&
                       opened.history().size() == 2,
                   "the saved recipe, history and annotations come back; a newer file is read only")) return 1;
        opened.settle(raw);
        if (!check(opened.history().size() == 2 && opened.history().position() == 1, "an unchanged recipe is no edit"))
            return 1;
        // A recipe saved outside the history (a batch application) becomes a step.
        EditSession batch;
        Sidecar::Document applied = document;
        applied.settings.brightness = 0.9f;
        batch.open(applied, 6000);
        batch.settle(raw);
        if (!check(batch.history().size() == 3 && batch.history().position() == 2, "a batch recipe becomes a step"))
            return 1;
    }
    {
        // Gestures and restorations record nothing; an unchanged recipe adds no step.
        EditSession session;
        session.open(std::nullopt, 5000);
        session.settle(raw);
        session.beginGesture();
        session.settings().brightness = 0.1f;
        const bool duringGesture = session.record(raw);
        session.endGesture();
        const bool afterGesture = session.record(raw);
        bool duringRestoration = true;
        {
            const auto restoring = session.restoring();
            session.settings().brightness = 0.2f;
            duringRestoration = session.record(raw);
        }
        const bool afterRestoration = session.record(raw);
        if (!check(!duringGesture && afterGesture && !duringRestoration && afterRestoration && !session.record(raw) &&
                       session.history().size() == 3,
                   "a gesture is one step, a restoration none, an unchanged recipe none")) return 1;
        session.history().addSnapshot(QStringLiteral("Avant"), 1700000000000);
        const QVariantList steps = session.steps(), snapshots = session.snapshots();
        if (!check(steps.size() == 3 && snapshots.size() == 1 &&
                       snapshots.at(0).toMap().value(QStringLiteral("name")).toString() == QStringLiteral("Avant") &&
                       snapshots.at(0).toMap().value(QStringLiteral("created")).toDateTime().isValid(),
                   "steps and snapshots are listed for QML")) return 1;
        if (!check(session.recipe(raw) == RecipeCodec::encodeRecipe(session.settings(), raw),
                   "the recipe is the settings with their development")) return 1;
    }
    {
        // Pasting: the copied edits, the photo's framing and zones, an as-shot balance its own.
        EditSession session;
        session.open(std::nullopt, 5600);
        session.settings() = framed(5.0f, false);
        if (!check(!session.hasCopy(), "nothing copied at first")) return 1;
        EditRecipe::Settings copied = framed(-2.0f, true);
        copied.brightness = 0.4f;
        copied.temperature = 3000;
        copied.tint = 12;
        session.copy({copied, 30, QStringLiteral("model"), true});
        const auto asShot = session.pasted(5600, true, true);
        session.copy({copied, 0, {}, false});
        const auto fixed = session.pasted(5600, false, false);
        if (!check(session.hasCopy() && session.copied().neuralStrength == 0 && asShot.brightness == 0.4f &&
                       asShot.geometry.rotation == 5.0f && !asShot.automaticWhiteBalance &&
                       asShot.temperature == 5600 && asShot.tint == 0 && asShot.neuralDenoiseApplied &&
                       asShot.denoiseBeforeProfile && fixed.temperature == 3000 && fixed.tint == 12 &&
                       !fixed.neuralDenoiseApplied,
                   "a paste takes the edits and leaves the photo its own")) return 1;
    }
    std::cout << "edit session tests passed\n";
    return 0;
}
