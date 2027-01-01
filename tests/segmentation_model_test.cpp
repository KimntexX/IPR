// Optional object segmentation model (B5): manifest, model location, SHA-256
// check, thread budget, the service behind the preference, and the choice of an
// object by clicks (B6).
#include "SegmentationModel.h"
#include "Geometry.h"
#include "MaskAssets.h"
#include "MaskRefinement.h"
#include "ObjectSelection.h"
#include "Pixels.h"

#include <QColor>
#include <QImage>

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QTemporaryDir>

#include <algorithm>
#include <cmath>
#include <iostream>
#include <optional>
#include <limits>

namespace {
int failures = 0;
void check(bool condition, const char *label)
{
    if (!condition) {
        ++failures;
        std::cerr << "FAIL " << label << '\n';
    }
}

const char *contract = R"("contract": {
    "input_side": 1024, "mask_side": 256, "candidates": 4,
    "encoder_inputs": ["image"], "encoder_outputs": ["image_embed", "high_res_0", "high_res_1"],
    "decoder_inputs": ["image_embed", "high_res_0", "high_res_1", "point_coords", "point_labels", "mask_input", "has_mask_input"],
    "decoder_outputs": ["masks", "iou", "object_score"]})";

QByteArray manifest(const QString &id, const QString &encoder, const QString &decoder)
{
    const auto quoted = [](const QString &s) { return s.isEmpty() ? QStringLiteral("null") : '"' + s + '"'; };
    return QStringLiteral(R"({"schema_version": 1, "model_id": %1, "encoder_sha256": %2, "decoder_sha256": %3, %4})")
        .arg(quoted(id), quoted(encoder), quoted(decoder), QString::fromLatin1(contract))
        .toUtf8();
}

bool write(const QString &path, const QByteArray &bytes)
{
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size();
}

QString sha256(const QByteArray &bytes)
{
    return QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex());
}
} // namespace

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    qunsetenv("IPR_SEGMENTATION_MODEL_DIR");
    using namespace SegmentationModel;
    QString why;

    // Manifest.
    const auto pending = parseManifest(manifest({}, {}, {}), &why);
    check(pending && !pending->shipped(), "a manifest without model is valid and announces nothing shipped");
    check(!parseManifest("{", &why), "broken JSON refused");
    check(!parseManifest(manifest({}, {}, {}).replace("\"iou\"", "\"scores\""), &why), "other decoder contract refused");
    check(!parseManifest(manifest("sam", "abc", QString(64, 'a')), &why), "a model id needs both SHA-256");
    check(!parseManifest(manifest("../sam", QString(64, 'a'), QString(64, 'b')), &why), "unsafe identifier refused");

    // The shipped resource stays valid while it waits for a model.
    QFile resource(QStringLiteral(SEGMENTATION_MANIFEST));
    check(resource.open(QIODevice::ReadOnly) && parseManifest(resource.readAll(), &why).has_value(),
          "packaging/segmentation-model.json is valid");

    // Location: development folder first, else the shipped model.
    QTemporaryDir app1, dev;
    check(app1.isValid() && dev.isValid(), "temporary folders");
    check(!locate(*pending, {}, app1.path(), &why) && why.contains(QStringLiteral("Aucun modèle")),
          "no shipped model: explained");
    check(!locate(*pending, dev.path(), app1.path(), &why) && why.contains(QStringLiteral("encoder.onnx")),
          "incomplete development folder explained");
    check(write(dev.filePath("encoder.onnx"), "enc") && write(dev.filePath("decoder.onnx"), "dec"), "development files");
    const auto development = locate(*pending, dev.path(), app1.path(), &why);
    check(development && development->development && verify(*pending, *development, &why),
          "development folder used as is");

    const QByteArray encoder("encoder bytes"), decoder("decoder bytes");
    const auto shipped = parseManifest(manifest("ipr-seg-test", sha256(encoder), sha256(decoder)), &why);
    check(shipped && shipped->shipped(), "shipped manifest");
    check(!locate(*shipped, {}, app1.path(), &why) && why.contains(QStringLiteral("ipr-seg-test")),
          "missing installed model explained");
    QDir(app1.path()).mkdir(QStringLiteral("models"));
    const QString models = QDir(app1.path()).filePath(QStringLiteral("models"));
    check(write(models + "/ipr-seg-test-encoder.onnx", encoder) && write(models + "/ipr-seg-test-decoder.onnx", "other"),
          "installed files");
    const auto installed = locate(*shipped, {}, app1.path(), &why);
    check(installed && !installed->development, "installed model found");
    check(!verify(*shipped, *installed, &why) && why.contains(QStringLiteral("manifeste")), "damaged decoder refused");
    check(write(models + "/ipr-seg-test-decoder.onnx", decoder) && verify(*shipped, *installed, &why),
          "matching model accepted");

    // Threads: the 8-thread baseline, one left to the interface.
    check(inferenceThreads(20) == 8 && inferenceThreads(4) == 3 && inferenceThreads(1) == 1 && inferenceThreads(0) == 1,
          "thread budget");

    // Service.
    SegmentationService service(manifest("ipr-seg-test", sha256(encoder), sha256(decoder)), app1.path());
    int changed = 0;
    QObject::connect(&service, &SegmentationService::changed, [&] { ++changed; });
    check(!service.enabled() && !service.available() && !service.segmenter(&why) && !why.isEmpty(),
          "off by default: no segmenter");
    service.configure(true, {});
    check(service.enabled() && service.available() && !service.development() && changed == 1,
          "authorised with the installed model");
    const auto first = service.segmenter(&why);
    check(first && service.segmenter() == first, "segmenter created once");
    check(service.engine().isEmpty(), "engine unknown before the first analysis");
    service.refreshEngine();
    check(service.engine().isEmpty(), "still unknown without an analysis");
    service.configure(true, dev.path());
    check(service.development() && service.reason().contains(QStringLiteral("non vérifié")) && service.segmenter() != first,
          "a development folder replaces the model and is announced");
    service.configure(false, {});
    check(!service.available() && !service.segmenter(), "withdrawn authorisation drops the segmenter");

    // A damaged installed model is reported once it is checked.
    SegmentationService damaged(manifest("ipr-seg-test", sha256(encoder), sha256("expected")), app1.path());
    damaged.configure(true, {});
    check(damaged.available() && !damaged.segmenter(&why) && !damaged.available() && why.contains(QStringLiteral("manifeste")),
          "damaged model refused at first use");

    // Refinement of a gesture: a light rectangle on a dark ground, the gesture a bigger box around it.
    QImage photo(320, 240, QImage::Format_RGB888);
    photo.fill(QColor(25, 30, 35));
    for (int y = 70; y < 170; ++y)
        for (int x = 100; x < 220; ++x) photo.setPixelColor(x, y, QColor(210, 190, 160));
    const auto source = ColorPipeline::fromSourceImage(photo);
    LocalAdjustments::Mask gesture;
    LocalAdjustments::Shape box;
    box.kind = LocalAdjustments::Kind::Polygon;
    box.polygon = {{80 / 320.f, 50 / 240.f}, {240 / 320.f, 50 / 240.f}, {240 / 320.f, 190 / 240.f}, {80 / 320.f, 190 / 240.f}};
    gesture.shapes = {box};
    const auto overlap = [](const MaskRaster::Correction &correction) {
        // Intersection over union of the corrected gesture with the rectangle.
        std::vector<std::uint8_t> guide(320 * 240, 0), truth(320 * 240, 0);
        for (int y = 0; y < 240; ++y)
            for (int x = 0; x < 320; ++x) {
                guide[size_t(y) * 320 + x] = x >= 80 && x < 240 && y >= 50 && y < 190;
                truth[size_t(y) * 320 + x] = x >= 100 && x < 220 && y >= 70 && y < 170;
            }
        ipr::Image coverage = ipr::filled({320, 240}, ipr::Depth::F32, 1, 0.0);
        for (int y = 0; y < 240; ++y)
            for (int x = 0; x < 320; ++x) coverage.mutableRow<float>(y)[x] = guide[size_t(y) * 320 + x];
        MaskRaster::apply(correction, ipr::Matrix33d::identity(), coverage);
        std::size_t both = 0, either = 0;
        for (int y = 0; y < 240; ++y)
            for (int x = 0; x < 320; ++x) {
                const bool in = coverage.row<float>(y)[x] >= .5f, t = truth[size_t(y) * 320 + x];
                both += in && t;
                either += in || t;
            }
        return either ? double(both) / double(either) : 0.0;
    };
    // A model that does not load leaves the edge refinement.
    auto broken = std::make_shared<ipr::neural::ObjectSegmenter>(ipr::neural::SegmenterOptions{"missing.onnx", "missing.onnx"});
    const auto fallback = MaskRefinement::propose(source, gesture, {}, [&] { return broken; });
    check(!fallback.model && !fallback.session, "an unloadable model falls back to the edge refinement");
    check(MaskRefinement::answer(nullptr, {{{0.5f, 0.5f}, true}}).correction.runs.isEmpty(), "no analysis, no answer");

    // With the shipped model (sidecar argument: its folder), SAM recovers the rectangle.
    if (argc > 1) {
        const QDir folder(QString::fromLocal8Bit(argv[1]));
        auto model = std::make_shared<ipr::neural::ObjectSegmenter>(ipr::neural::SegmenterOptions{
            QDir::toNativeSeparators(folder.filePath("encoder.onnx")).toStdString(),
            QDir::toNativeSeparators(folder.filePath("decoder.onnx")).toStdString()});
        const auto proposal = MaskRefinement::propose(source, gesture, {}, [&] { return model; });
        const double iou = overlap(proposal.correction);
        std::cout << "model refinement: model " << proposal.model << ", IoU " << iou << " (gesture 0.536), "
                  << proposal.error.toStdString() << '\n';
        // The wiring, not the quality: measured on the development gestures (study_gesture_prompt_choice.py).
        check(proposal.model && MaskRaster::valid(proposal.correction) && iou > 0.5,
              "the detection model answers the gesture through the editor's refinement");

        // Clicks guide the same analysis, and answer as a new one given them at once.
        check(proposal.session && MaskRefinement::covers(*proposal.session, {{{0.5f, 0.5f}, true}}),
              "the analysis is kept for the clicks");
        const MaskRefinement::Clicks clicks{{{0.5f, 0.5f}, true}, {{0.27f, 0.25f}, false}};
        const auto answered = MaskRefinement::answer(proposal.session, clicks);
        const auto direct = MaskRefinement::propose(source, gesture, {}, [&] { return model; }, clicks);
        const double guided = overlap(answered.correction);
        std::cout << "with clicks: IoU " << guided << '\n';
        // The wiring again: their gain is measured on real gestures (detection-objets.md).
        check(answered.model && answered.session == proposal.session && guided > iou &&
              !(answered.correction == proposal.correction), "clicks reach the model and bring the gesture closer to the object");
        check(direct.model && direct.correction == answered.correction, "the same answer as a new analysis");
        const auto back = MaskRefinement::answer(proposal.session, {});
        check(back.correction == proposal.correction, "without clicks, the first proposal again");

        // On a turned mask, the clicks follow its canvas.
        auto turned = gesture;
        turned.frame.quarterTurns = 1;
        const ipr::Size photoSize(320, 240);
        const auto toCanvas = Geometry::homography(turned.frame, photoSize);
        const auto place = [&](double x, double y) {
            return ipr::Point2f(float(toCanvas(0, 0) * x + toCanvas(0, 1) * y + toCanvas(0, 2)),
                                float(toCanvas(1, 0) * x + toCanvas(1, 1) * y + toCanvas(1, 2)));
        };
        for (auto &point : turned.shapes[0].polygon)
            point = place(point.x, point.y);
        const auto onTurned = MaskRefinement::propose(source, turned, {}, [&] { return model; },
                                                      {{place(0.5, 0.5), true}, {place(0.27, 0.25), false}});
        check(onTurned.model && onTurned.correction == answered.correction, "clicks of a turned mask fall on the same photo points");
    }

    // Choosing an object by clicks (B6): the view the model analyses is the selection's canvas.
    {
        const auto view = ObjectSelection::canvasView(source, {}, ObjectSelection::ViewLongSide);
        check(view.width == 320 && view.height == 240 && view.values.size() == 320u * 240u * 3u,
              "the view of an unchanged canvas has the photo's size");
        const std::size_t light = (std::size_t(120) * 320 + 160) * 3, dark = (std::size_t(10) * 320 + 10) * 3;
        check(std::abs(view.values[light] - 210 / 255.0f) < 0.02f && std::abs(view.values[dark] - 25 / 255.0f) < 0.02f,
              "with the photo's colours, display-referred");
        Geometry::Settings turned;
        turned.quarterTurns = 1;
        const auto quarter = ObjectSelection::canvasView(source, turned, ObjectSelection::ViewLongSide);
        check(quarter.width == 240 && quarter.height == 320, "a turned canvas is analysed turned");
        const auto reduced = ObjectSelection::canvasView(source, {}, 100);
        check(std::max(reduced.width, reduced.height) <= 100 && reduced.width > reduced.height,
              "a large canvas is reduced to the view's long side");
        check(ObjectSelection::canvasView({}, {}, 100).values.empty() &&
              ObjectSelection::canvasView(source, {}, 100, [] { return true; }).values.empty(),
              "no view without a photo, nor once cancelled");
        const auto none = ObjectSelection::analyse(source, {}, nullptr);
        check(!none.embedding && !none.error.isEmpty(), "without the model, the reason is given");
    }

    // Which answer is kept for the clicks: the engine's when it agrees with them, otherwise the
    // agreeing answer of best predicted IoU, none when no answer agrees.
    {
        using ObjectSelection::agrees;
        using LocalAdjustments::ObjectClick;
        std::vector<std::uint8_t> left(4 * 2, 0);
        left[0] = left[1] = left[4] = left[5] = 255;   // the left half of a 4 x 2 mask
        check(agrees(left, 4, 2, {{{0.1f, 0.5f}, true}}) && agrees(left, 4, 2, {{{0.1f, 0.5f}, true}, {{0.9f, 0.5f}, false}}),
              "a mask agrees with a click inside it and a negative one outside");
        check(!agrees(left, 4, 2, {{{0.9f, 0.5f}, true}}) && !agrees(left, 4, 2, {{{0.1f, 0.2f}, false}}),
              "nor with a click outside, nor a negative one inside");
        check(agrees(left, 4, 2, {{{0.0f, 0.0f}, true}, {{1.0f, 1.0f}, false}}), "the edges of the canvas are its pixels");
        check(!agrees(std::vector<std::uint8_t>(8, 0), 4, 2, {}) && !agrees(left, 3, 2, {}) &&
              !agrees(left, 4, 2, {{{std::numeric_limits<float>::quiet_NaN(), 0.5f}, true}}),
              "an empty mask, a wrong size or a click that is not a number never agree");

        const std::vector<float> scores{0.9f, 0.4f, 0.8f, 0.7f};
        int looked = 0;
        const auto only = [&](std::vector<std::size_t> agreeing) {
            return [&looked, agreeing](std::size_t i) {
                ++looked;
                return std::find(agreeing.begin(), agreeing.end(), i) != agreeing.end();
            };
        };
        check(ObjectSelection::admissibleChoice(1, scores, only({1, 2})) == std::optional<std::size_t>(1) && looked == 1,
              "the engine's choice is kept when it agrees, without looking further");
        check(ObjectSelection::admissibleChoice(0, scores, only({1, 3})) == std::optional<std::size_t>(3),
              "otherwise the agreeing answer of best score");
        check(!ObjectSelection::admissibleChoice(0, scores, only({})) &&
              !ObjectSelection::admissibleChoice(0, scores, {}), "no agreeing answer: none is kept");
        check(ObjectSelection::admissibleChoice(9, scores, only({2})) == std::optional<std::size_t>(2),
              "a choice outside the answers is not kept");
    }

    // The object of a retouch is kept beside the photo, as the object masks are.
    {
        QTemporaryDir folder;
        const QString photo = folder.filePath(QStringLiteral("photo.cr3"));
        ipr::Image object = ipr::Image::zeros({8, 6}, ipr::Depth::U8, 1);
        object.mutableRow<std::uint8_t>(3)[4] = 255;
        QString error;
        const QString name = MaskAssets::store(photo, object, &error);
        Retouch::Operations retouches(2);
        retouches[0].objectAsset = name;
        retouches[1].objectAsset = QString(64, QLatin1Char('e'));
        check(!name.isEmpty() && !MaskAssets::attach(photo, retouches) && retouches[0].objectPixels &&
              retouches[0].objectPixels->row<std::uint8_t>(3)[4] == 255 && !retouches[1].objectPixels,
              "a retouch's object is attached from .ipr-data, a lost one reported");
    }

    // With the shipped model, a click on the rectangle chooses it.
    if (argc > 1) {
        const QDir folder(QString::fromLocal8Bit(argv[1]));
        auto model = std::make_shared<ipr::neural::ObjectSegmenter>(ipr::neural::SegmenterOptions{
            QDir::toNativeSeparators(folder.filePath("encoder.onnx")).toStdString(),
            QDir::toNativeSeparators(folder.filePath("decoder.onnx")).toStdString()});
        const auto analysis = ObjectSelection::analyse(source, {}, model);
        check(analysis.embedding && analysis.error.isEmpty(), "the model analyses the canvas");
        if (analysis.embedding) {
            QString error;
            const auto chosen = ObjectSelection::select(*model, *analysis.embedding, {{{0.5f, 0.5f}, true}}, &error);
            std::size_t both = 0, either = 0;
            if (chosen && chosen->width() == 320 && chosen->height() == 240) {
                for (int y = 0; y < 240; ++y)
                    for (int x = 0; x < 320; ++x) {
                        const bool in = chosen->row<std::uint8_t>(y)[x] != 0;
                        const bool truth = x >= 100 && x < 220 && y >= 70 && y < 170;
                        both += in && truth;
                        either += in || truth;
                    }
            }
            const double iou = either ? double(both) / double(either) : 0.0;
            std::cout << "click selection: IoU " << iou << ' ' << error.toStdString() << '\n';
            check(chosen && iou > 0.8, "a click on the object chooses it");
            const auto excluded = ObjectSelection::select(*model, *analysis.embedding,
                                                          {{{0.5f, 0.5f}, true}, {{0.5f, 0.5f}, false}}, &error);
            check(!excluded && !error.isEmpty(), "contradictory clicks: no answer agrees, and the user is told why");
            const auto kept = ObjectSelection::select(*model, *analysis.embedding,
                                                      {{{0.5f, 0.5f}, true}, {{0.05f, 0.05f}, false}}, &error);
            check(kept && kept->row<std::uint8_t>(120)[160] != 0 && kept->row<std::uint8_t>(12)[16] == 0,
                  "the kept answer agrees with a positive and a negative click");
            const auto empty = ObjectSelection::select(*model, *analysis.embedding, {}, &error);
            check(!empty && !error.isEmpty(), "without a click nothing is chosen, and the user is told why");
        }
    }

    std::cout << (failures ? "FAILED" : "passed") << " (" << failures << " failure(s))\n";
    return failures ? 1 : 0;
}
