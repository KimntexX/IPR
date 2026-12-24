// Choosing an object by clicks in the editor (B6): refused without the model; with it, a retouch
// or a mask from a click, nothing changed before it is applied, the object kept beside the photo.
// Argument: the folder of the detection model (encoder.onnx, decoder.onnx); without it, only
// the refusal is checked.
#include "imageeditor.h"
#include "MaskAssets.h"
#include "SegmentationModel.h"
#include "Sidecar.h"
#include "controlled_memory.h"
#include "imageprovider.h"

#include <QCoreApplication>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QTimer>
#include <QUrl>
#include <QVariantMap>

#include <cmath>
#include <functional>
#include <iostream>
#include <random>

namespace {

bool passed = true;

void check(bool condition, const char *message)
{
    if (!condition) {
        std::cerr << "FAILED: " << message << '\n';
        passed = false;
    }
}

bool waitFor(const std::function<bool()> &done, int milliseconds = 120000)
{
    QEventLoop loop;
    QTimer poll;
    QObject::connect(&poll, &QTimer::timeout, &loop, [&] { if (done()) loop.quit(); });
    QTimer::singleShot(milliseconds, &loop, &QEventLoop::quit);
    poll.start(10);
    if (!done())
        loop.exec();
    return done();
}

// A grainy dark ground with a light object in the middle.
QString writePhoto(const QDir &folder, const QString &name, bool object)
{
    QImage image(320, 240, QImage::Format_RGB32);
    std::mt19937 random(5);
    for (int y = 0; y < image.height(); ++y)
        for (int x = 0; x < image.width(); ++x) {
            const int grain = int(random() % 9) - 4;
            image.setPixel(x, y, qRgb(40 + grain + x / 20, 50 + grain, 45 + grain + y / 20));
        }
    if (object)
        for (int y = 100; y < 140; ++y)
            for (int x = 135; x < 185; ++x)
                image.setPixel(x, y, qRgb(235, 225, 200));
    const QString path = folder.filePath(name);
    image.save(path);
    return path;
}

QJsonObject changes(const QImage &before, const QImage &after, const QImage &truth)
{
    if (before.isNull() || after.size() != before.size() || truth.size() != before.size())
        return {};
    int inside = 0, outside = 0;
    for (int y = 0; y < before.height(); ++y) {
        for (int x = 0; x < before.width(); ++x) {
            if (before.pixel(x, y) == after.pixel(x, y))
                continue;
            if (qGray(truth.pixel(x, y)) > 127) ++inside;
            else ++outside;
        }
    }
    return {{QStringLiteral("changedInsideTruth"), inside}, {QStringLiteral("changedOutsideTruth"), outside}};
}

int auditGrid(ImageEditor &editor, ImageProvider &provider, const QDir &scratch,
              const QString &other, const QString &manifestPath, const QString &outputPath,
              const std::function<bool(const QString &)> &load, const std::function<bool()> &settled)
{
    QFile manifest(manifestPath);
    if (!manifest.open(QIODevice::ReadOnly) || !QDir().mkpath(outputPath))
        return 2;
    const auto inputs = QJsonDocument::fromJson(manifest.readAll()).array();
    if (inputs.isEmpty())
        return 2;
    const QDir outputs(outputPath);
    QJsonArray results;
    for (const auto &input : inputs) {
        const auto spec = input.toObject();
        const QString id = spec.value(QStringLiteral("case")).toString();
        const auto cannot = [&](const char *stage) {
            std::cerr << id.toStdString() << " at " << stage << ": "
                      << editor.statusMessage().toStdString() << ' '
                      << editor.objectSelectionMessage().toStdString() << '\n';
            return 2;
        };
        std::cout << "grid " << id.toStdString() << std::endl;
        const QString source = spec.value(QStringLiteral("image")).toString();
        const QString photo = scratch.filePath(id + QStringLiteral(".png"));
        const QImage truth(spec.value(QStringLiteral("truth")).toString());
        const QString kind = spec.value(QStringLiteral("kind")).toString();
        const auto clicks = spec.value(QStringLiteral("clicks")).toArray();
        if (!QFile::copy(source, photo) || truth.isNull() || clicks.isEmpty() || !load(photo) || !settled())
            return cannot("input");

        QJsonObject row{{QStringLiteral("case"), id}, {QStringLiteral("kind"), kind}};
        const auto before = provider.image();
        const auto first = clicks.first().toArray();
        const int manual = editor.retouchControls()->add(kind);
        if (manual < 0)
            return cannot("manual operation");
        editor.retouchControls()->addStroke(manual, {first.at(0).toDouble(), first.at(1).toDouble()},
                                spec.value(QStringLiteral("brush")).toDouble(), 0.15);
        if (!settled())
            return cannot("manual preview");
        row.insert(QStringLiteral("manual"), changes(before, provider.image(), truth));
        editor.retouchControls()->remove(manual);
        if (!settled() || !editor.beginObjectRetouch(kind) ||
            !waitFor([&] { return editor.objectSelectionReady(); }, 30000))
            return cannot("start selection to cancel");
        editor.addObjectSelectionClick(first.at(0).toDouble(), first.at(1).toDouble(), true);
        if (!settled())
            return cannot("click before cancellation");
        editor.cancelObjectSelection();
        if (!settled())
            return cannot("cancel selection");
        row.insert(QStringLiteral("cancelUnchanged"), editor.retouchControls()->items().isEmpty() && provider.image() == before);
        if (!editor.beginObjectRetouch(kind) ||
            !waitFor([&] { return editor.objectSelectionReady(); }, 30000))
            return cannot("start selection");
        for (const auto &click : clicks) {
            const auto point = click.toArray();
            editor.addObjectSelectionClick(point.at(0).toDouble(), point.at(1).toDouble(), point.at(2).toInt() == 1);
            if (!settled())
                return cannot("selection clicks");
        }
        row.insert(QStringLiteral("previewRecipeUntouched"), editor.retouchControls()->items().isEmpty());
        if (!editor.objectSelectionHasProposal()) {
            row.insert(QStringLiteral("status"), QStringLiteral("no-proposal"));
            row.insert(QStringLiteral("message"), editor.objectSelectionMessage());
            editor.cancelObjectSelection();
            results.append(row);
            continue;
        }
        const int applied = editor.applyObjectSelection();
        if (applied < 0 || !settled())
            return cannot("apply selection");
        editor.retouchControls()->setObjectMargin(applied, 0.003);
        if (!settled())
            return cannot("apply margin");
        const auto after = provider.image();
        row.insert(QStringLiteral("assisted"), changes(before, after, truth));
        editor.saveCurrentAdjustments();
        const auto saved = Sidecar::read(photo);
        if (!saved || saved->settings.retouches.size() != 1)
            return cannot("read saved recipe");
        const auto &edit = saved->settings.retouches.front();
        const QString maskPath = QDir(MaskAssets::folder(photo)).filePath(edit.objectAsset + QStringLiteral(".png"));
        const QImage mask(maskPath);
        if (mask.size() != truth.size())
            return cannot("saved mask dimensions");
        int intersection = 0, unionArea = 0;
        for (int y = 0; y < mask.height(); ++y) {
            for (int x = 0; x < mask.width(); ++x) {
                const bool selected = qGray(mask.pixel(x, y)) > 127;
                const bool target = qGray(truth.pixel(x, y)) > 127;
                intersection += selected && target;
                unionArea += selected || target;
            }
        }
        row.insert(QStringLiteral("maskIou"), unionArea ? double(intersection) / unionArea : 0.0);
        if (!load(other) || !settled() || !load(photo) || !settled())
            return cannot("reopen");
        row.insert(QStringLiteral("reopenIdentical"), provider.image() == after);
        editor.geometryControls()->setValue(QStringLiteral("rotation"), 15.0);
        if (!settled())
            return cannot("rotate");
        editor.saveCurrentAdjustments();
        const auto rotated = Sidecar::read(photo);
        row.insert(QStringLiteral("rotatedAssetUnchanged"), rotated && !rotated->settings.retouches.empty() &&
                   rotated->settings.retouches.front().objectAsset == edit.objectAsset);
        editor.undo();
        if (!settled())
            return cannot("undo rotation");
        row.insert(QStringLiteral("rotationUndoIdentical"), provider.image() == after);
        editor.saveCurrentAdjustments();
        const QString exported = outputs.filePath(id + QStringLiteral("-export.png"));
        editor.exportImage(QUrl::fromLocalFile(exported), QStringLiteral("PNG"), 100);
        if (!settled())
            return cannot("export");
        const QImage rendered(exported);
        row.insert(QStringLiteral("export"), changes(before, rendered, truth));
        row.insert(QStringLiteral("exportVsPreview"), changes(after, rendered, truth));
        if (!load(other) || !settled() || !QFile::rename(maskPath, maskPath + QStringLiteral(".missing")) ||
            !load(photo) || !settled())
            return cannot("reopen with missing asset");
        row.insert(QStringLiteral("missingAssetReported"),
                   editor.retouchControls()->items().value(0).toMap().value(QStringLiteral("missing")).toBool());
        row.insert(QStringLiteral("missingAssetUnchanged"), provider.image() == before);
        row.insert(QStringLiteral("status"), QStringLiteral("rendered"));
        results.append(row);
    }
    QFile report(outputs.filePath(QStringLiteral("grid-result.json")));
    return report.open(QIODevice::WriteOnly | QIODevice::NewOnly) &&
           report.write(QJsonDocument(results).toJson()) > 0 ? 0 : 2;
}

} // namespace

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    QTemporaryDir folder;
    check(folder.isValid(), "a temporary folder");
    const QDir dir(folder.path());
    const QString photo = writePhoto(dir, QStringLiteral("photo.png"), true);
    const QString other = writePhoto(dir, QStringLiteral("other.png"), false);

    ImageProvider provider;
    ImageEditor editor(&provider, nullptr, nullptr, controlledMemory);
    const auto settled = [&] { return waitFor([&] { return !editor.busy() && !editor.objectSelectionBusy(); }); };
    const auto load = [&](const QString &path) {
        editor.loadImage(QUrl::fromLocalFile(path));
        return waitFor([&] {
            return editor.hasImage() && !editor.busy() && editor.imageSource().size() > 0 &&
                   editor.imageDetails().value(QStringLiteral("name")).toString() == QFileInfo(path).fileName();
        });
    };
    const auto centre = [&] {
        const QImage shown = provider.image();
        return shown.isNull() ? 0 : qRed(shown.pixel(shown.width() / 2, shown.height() / 2));
    };
    check(load(photo) && settled(), "the photo opens");

    // Without the model, a selection is refused and the user is told why.
    check(!editor.beginObjectRetouch(QStringLiteral("remove")) && editor.objectSelectionTarget().isEmpty() &&
          editor.objectSelectionMessage().contains(QStringLiteral("préférences")),
          "without the detection model, choosing an object is refused with the reason");
    editor.cancelObjectSelection();
    check(editor.objectSelectionMessage().isEmpty(), "the message can be dismissed");
    if (argc < 2) {
        std::cout << "editor object selection: no model given, the selection itself is not checked\n";
        return passed ? 0 : 1;
    }

    QFile manifest(QStringLiteral(SEGMENTATION_MANIFEST));
    check(manifest.open(QIODevice::ReadOnly), "the shipped manifest");
    SegmentationService service(manifest.readAll(), QCoreApplication::applicationDirPath());
    service.configure(true, QString::fromLocal8Bit(argv[1]));
    editor.setSegmentationService(&service);
    if (argc == 4)
        return auditGrid(editor, provider, dir, other, QString::fromLocal8Bit(argv[2]),
                         QString::fromLocal8Bit(argv[3]), load, settled);

    // A removal from a click: the object shows as the zone, nothing is filled before Valider.
    check(!editor.beginObjectRetouch(QStringLiteral("hologram")), "an unknown kind is refused");
    check(editor.beginObjectRetouch(QStringLiteral("remove")) && editor.objectSelectionTarget() == QStringLiteral("retouch"),
          "a removal from an object starts");
    check(waitFor([&] { return editor.objectSelectionReady(); }), "the model analyses the canvas");
    check(editor.applyObjectSelection() == -1, "nothing to apply before a click");
    editor.addObjectSelectionClick(0.5, 0.5, true);
    check(waitFor([&] { return editor.objectSelectionHasProposal() && !editor.objectSelectionBusy(); }) && settled(),
          "a click gives a proposal");
    check(editor.retouchControls()->items().isEmpty() && centre() > 200, "nothing changes before the choice is applied");
    const int retouch = editor.applyObjectSelection();
    check(retouch == 0 && editor.retouchControls()->items().size() == 1 && editor.objectSelectionTarget().isEmpty(),
          "the choice makes a retouch and ends");
    const QVariantMap made = editor.retouchControls()->items().value(0).toMap();
    check(made.value(QStringLiteral("object")).toBool() && !made.value(QStringLiteral("missing")).toBool() &&
          made.value(QStringLiteral("kind")).toString() == QStringLiteral("remove"), "whose zone is the object");
    check(settled() && centre() < 150, "and the object is removed");

    // The object is kept beside the photo: the retouch comes back with it.
    editor.retouchControls()->setObjectMargin(0, 0.01);
    check(std::abs(editor.retouchControls()->items().value(0).toMap().value(QStringLiteral("objectMargin")).toDouble() - 0.01) < 1e-6,
          "the margin can be changed");
    check(settled(), "the wider zone renders");
    editor.saveCurrentAdjustments();
    const auto saved = Sidecar::read(photo);
    check(saved && saved->settings.retouches.size() == 1 && !saved->settings.retouches[0].objectAsset.isEmpty() &&
          QFile::exists(QDir(MaskAssets::folder(photo)).filePath(saved->settings.retouches[0].objectAsset + QStringLiteral(".png"))),
          "the recipe names the object, stored in .ipr-data");
    check(load(other) && settled() && load(photo) && settled(), "the photo opens again");
    check(editor.retouchControls()->items().size() == 1 && !editor.retouchControls()->items().value(0).toMap().value(QStringLiteral("missing")).toBool() &&
          centre() < 150, "the retouch comes back with its object");

    // A click can be taken back, and a choice cancelled without a trace.
    check(editor.beginObjectRetouch(QStringLiteral("heal")) && waitFor([&] { return editor.objectSelectionReady(); }),
          "a heal from an object starts");
    editor.addObjectSelectionClick(0.5, 0.5, true);
    check(waitFor([&] { return editor.objectSelectionHasProposal() && !editor.objectSelectionBusy(); }), "a proposal");
    editor.addObjectSelectionClick(0.55, 0.5, true);
    check(waitFor([&] { return editor.objectSelectionClicks() == 2 && !editor.objectSelectionBusy(); }), "a second click");
    editor.removeObjectSelectionClick(0);
    check(waitFor([&] { return !editor.objectSelectionBusy(); }) && editor.objectSelectionClicks() == 1 &&
          editor.objectSelectionHasProposal(), "the first click is taken back, the other still answered");
    editor.removeObjectSelectionClick(4);
    check(editor.objectSelectionClicks() == 1, "a click that does not exist changes nothing");
    editor.removeObjectSelectionClick(0);
    check(!editor.objectSelectionHasProposal() && editor.objectSelectionClicks() == 0, "the last click is taken back");
    editor.cancelObjectSelection();
    check(editor.objectSelectionTarget().isEmpty() && editor.retouchControls()->items().size() == 1 && settled(),
          "a cancelled choice changes nothing");

    // A new mask from a click, then an object taken away from it.
    check(editor.beginObjectSelection(-1) && editor.objectSelectionTarget() == QStringLiteral("mask") &&
          waitFor([&] { return editor.objectSelectionReady(); }), "a new mask from an object starts");
    editor.addObjectSelectionClick(0.5, 0.5, true);
    check(waitFor([&] { return editor.objectSelectionHasProposal() && !editor.objectSelectionBusy(); }) &&
          editor.maskControls()->items().isEmpty(), "its proposal adds no mask yet");
    check(editor.applyObjectSelection() == 0 && editor.maskControls()->items().size() == 1, "the choice makes the mask");
    const QVariantList shapes = editor.maskControls()->items().value(0).toMap().value(QStringLiteral("shapes")).toList();
    check(shapes.size() == 1 && shapes.value(0).toMap().value(QStringLiteral("kind")).toString() == QStringLiteral("object"),
          "its zone is the object");
    check(editor.beginObjectSelection(0) && waitFor([&] { return editor.objectSelectionReady(); }), "an object for that mask");
    editor.addObjectSelectionClick(0.5, 0.5, true);
    check(waitFor([&] { return editor.objectSelectionHasProposal() && !editor.objectSelectionBusy(); }), "a proposal for it");
    check(editor.applyObjectSelection(QStringLiteral("subtract")) == 0, "taken away from the mask");
    const QVariantList both = editor.maskControls()->items().value(0).toMap().value(QStringLiteral("shapes")).toList();
    check(both.size() == 2 && both.value(1).toMap().value(QStringLiteral("combine")).toString() == QStringLiteral("subtract"),
          "as a second shape that subtracts");
    check(editor.maskControls()->addShape(0, QStringLiteral("object"), QStringLiteral("add")) == -1 &&
          editor.maskControls()->add(QStringLiteral("object")) == -1, "an object shape only comes from a choice");

    // An edit of the mask during the choice ends it: the proposal was made for the mask before.
    check(editor.beginObjectSelection(0) && waitFor([&] { return editor.objectSelectionReady(); }), "another choice");
    editor.addObjectSelectionClick(0.5, 0.5, true);
    check(waitFor([&] { return editor.objectSelectionHasProposal() && !editor.objectSelectionBusy(); }), "its proposal");
    editor.maskControls()->setOpacity(0, 0.5);
    check(editor.objectSelectionTarget().isEmpty() && !editor.objectSelectionHasProposal(), "an edit of the mask ends the choice");
    check(settled(), "the preview settles at the end");

    // A traced zone refined by the model, then guided by clicks (B5): nothing changes before Appliquer.
    const auto refined = [&] { return waitFor([&] { return !editor.busy() && !editor.maskRefinementBusy(); }); };
    const int traced = editor.maskControls()->add(QStringLiteral("polygon"));
    editor.maskControls()->setContour(traced, 0, {0.36, 0.34, 0.64, 0.34, 0.64, 0.66, 0.36, 0.66});
    check(refined() && editor.canRefineLocalMask(traced), "a traced zone can be refined");
    editor.refineLocalMask(traced);
    check(refined() && editor.maskRefinementPreview() == traced && editor.maskRefinementByModel(),
          "the detection model proposes its outline");
    const auto undone = editor.maskControls()->items();
    editor.addMaskRefinementClick(0.5, 0.5, true);
    editor.addMaskRefinementClick(0.38, 0.37, false);   // placed while the first is answered
    check(editor.maskRefinementClicks().size() == 2 && !editor.applyLocalMaskRefinement(),
          "clicks wait for their answer, which is applied only once shown");
    check(refined() && editor.maskRefinementPreview() == traced && editor.maskRefinementClicks().size() == 2,
          "both clicks are answered");
    editor.removeMaskRefinementClick(2);
    editor.removeMaskRefinementClick(-1);
    check(editor.maskRefinementClicks().size() == 2, "a click outside the list is ignored");
    editor.removeMaskRefinementClick(0);
    const QVariantList kept = editor.maskRefinementClicks();
    check(refined() && kept.size() == 1 && kept[0].toList().value(2).toBool() == false &&
          editor.maskControls()->items() == undone,
          "any click can be taken back, the others stay, and the recipe has not changed");
    check(editor.applyLocalMaskRefinement() && refined() && editor.maskRefinementPreview() < 0 &&
          editor.maskRefinementClicks().isEmpty(), "the guided proposal is applied");
    check(editor.maskControls()->items().value(traced).toMap().value(QStringLiteral("shapes")).toList().size() == 2,
          "as one correction of the traced zone");
    editor.maskControls()->duplicate(traced);
    check(refined(), "the mask can be duplicated");
    editor.refineLocalMask(traced);
    editor.addMaskRefinementClick(0.5, 0.5, true);
    editor.cancelLocalMaskRefinement();
    check(refined() && editor.maskRefinementPreview() < 0 && editor.maskRefinementClicks().isEmpty(),
          "a cancelled refinement keeps no click");

    std::cout << (passed ? "editor object selection: ok\n" : "editor object selection: FAILED\n");
    return passed ? 0 : 1;
}
