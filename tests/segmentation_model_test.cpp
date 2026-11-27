// Optional object segmentation model (B5): manifest, model location, SHA-256
// check, thread budget and the service behind the preference.
#include "SegmentationModel.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QTemporaryDir>

#include <iostream>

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

    std::cout << (failures ? "FAILED" : "passed") << " (" << failures << " failure(s))\n";
    return failures ? 1 : 0;
}
