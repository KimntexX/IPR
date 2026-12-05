#include "ExportService.h"

#include "ImageImporter.h"
#include "Sidecar.h"
#include "controlled_memory.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QTemporaryDir>

#include <atomic>
#include <iostream>
#include <memory>

namespace {

bool check(bool condition, const char *message)
{
    if (condition)
        return true;
    std::cerr << "FAILED: " << message << '\n';
    return false;
}

QString writePng(const QString &directory, const QString &name, int shade)
{
    QImage image(48, 32, QImage::Format_RGBA8888);
    image.fill(QColor(shade, 120, 255 - shade, 255));
    const QString path = QDir(directory).filePath(name);
    return image.save(path, "PNG") ? QFileInfo(path).canonicalFilePath() : QString();
}

// A batch decoder that reads PNGs, fails on a name and can cancel after a count of images.
struct FakeDecoder
{
    QString failing;
    int cancelAfter = -1;
    std::shared_ptr<int> calls = std::make_shared<int>(0);

    ExportService::Decoder decoder() const
    {
        return [*this](const QString &file, const ImageCacheController::CancelToken &cancel) {
            ExportService::Decoded decoded;
            ++*calls;
            if (cancelAfter >= 0 && *calls > cancelAfter && cancel) cancel->store(true);
            if (QFileInfo(file).fileName() == failing) {
                decoded.error = QStringLiteral("profil enregistré modifié");
                return decoded;
            }
            auto loaded = ImageImport::load(file);
            decoded.image = std::move(loaded.image);
            decoded.error = loaded.error;
            return decoded;
        };
    }
};

Tasks::Context context(int *progress)
{
    return Tasks::Context([] { return false; }, [progress](int done, int) { *progress = done; });
}

} // namespace

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    QTemporaryDir directory;
    if (!check(directory.isValid(), "temporary directory")) return 1;
    const QString a = writePng(directory.path(), QStringLiteral("a.png"), 40);
    const QString b = writePng(directory.path(), QStringLiteral("b.png"), 120);
    const QString c = writePng(directory.path(), QStringLiteral("c.png"), 200);
    const QString out = QDir(directory.path()).filePath(QStringLiteral("out"));
    if (!check(!a.isEmpty() && !b.isEmpty() && !c.isEmpty() && QDir().mkpath(out), "inputs written")) return 1;
    ImageCacheController controller(nullptr, controlledMemory);

    {
        // Each file is written once as <name>-IPR.<suffix>; an existing file is never replaced.
        QFile existing(QDir(out).filePath(QStringLiteral("a-IPR.png")));
        if (!check(existing.open(QIODevice::WriteOnly) && existing.write("keep") == 4, "existing export")) return 1;
        existing.close();
        int progress = -1;
        auto ctx = context(&progress);
        FakeDecoder fake{QStringLiteral("b.png")};
        const auto result = ExportService::exportFiles(ctx, {a, b, c}, out, QStringLiteral("PNG"), 92, &controller,
                                                       std::make_shared<std::atomic_bool>(false), fake.decoder());
        QFile kept(QDir(out).filePath(QStringLiteral("a-IPR.png")));
        if (!check(result.written == 2 && !result.cancelled && progress == 3, "two of three images exported")) return 1;
        if (!check(result.failed == QStringList{QStringLiteral("b.png (profil enregistré modifié)")},
                   "a failure names the file and its reason")) return 1;
        if (!check(kept.open(QIODevice::ReadOnly) && kept.readAll() == "keep" &&
                       !QImage(QDir(out).filePath(QStringLiteral("a-IPR-2.png"))).isNull() &&
                       !QImage(QDir(out).filePath(QStringLiteral("c-IPR.png"))).isNull(),
                   "an existing file is kept and the export takes the next free name")) return 1;
    }
    {
        // Cancelled during the second image: it is not written, the batch stops.
        int progress = -1;
        auto ctx = context(&progress);
        const QString cancelled = QDir(directory.path()).filePath(QStringLiteral("cancelled"));
        QDir().mkpath(cancelled);
        FakeDecoder fake{{}, 1};
        const auto result = ExportService::exportFiles(ctx, {a, b, c}, cancelled, QStringLiteral("PNG"), 92, &controller,
                                                       std::make_shared<std::atomic_bool>(false), fake.decoder());
        if (!check(result.cancelled && result.written == 1 && *fake.calls == 2 &&
                       QDir(cancelled).entryList(QDir::Files).size() == 1,
                   "a cancelled batch stops at once")) return 1;
    }
    {
        // Without a controller, a token or a decoder, nothing is written and every file fails.
        int progress = -1;
        auto ctx = context(&progress);
        const auto result = ExportService::exportFiles(ctx, {a, b}, out, QStringLiteral("PNG"), 92, nullptr,
                                                       std::make_shared<std::atomic_bool>(false), FakeDecoder{}.decoder());
        if (!check(result.written == 0 && result.failed.size() == 2, "missing resources fail every file")) return 1;
    }
    {
        // The open image: written directly, or rebuilt; a failed rebuild says why.
        const auto source = ImageImport::load(a).image;
        ExportService::Settings settings;
        const QString target = QDir(out).filePath(QStringLiteral("single.png"));
        const auto written = ExportService::exportImage(source, settings, target, QStringLiteral("PNG"), 92, &controller, 1024);
        if (!check(written.success && !QImage(target).isNull(), "the open image is exported")) return 1;
        const ExportService::Decoder failing = [](const QString &, const ImageCacheController::CancelToken &) {
            return ExportService::Decoded{{}, QStringLiteral("fichier illisible"), false, {}};
        };
        const auto rebuilt = ExportService::exportImage(source, settings, target, QStringLiteral("PNG"), 92, &controller,
                                                        1024, failing, a);
        if (!check(!rebuilt.success && rebuilt.message.endsWith(QStringLiteral(": fichier illisible")),
                   "a failed rebuild is reported")) return 1;
        settings.neuralDenoiseApplied = true;
        const ExportService::Decoder withoutNetwork = [](const QString &file, const ImageCacheController::CancelToken &) {
            return ExportService::Decoded{ImageImport::load(file).image, {}, false, QStringLiteral("modèle absent")};
        };
        const auto neural = ExportService::exportImage(source, settings, target, QStringLiteral("PNG"), 92, &controller,
                                                       1024, withoutNetwork, a);
        if (!check(!neural.success && neural.message == QStringLiteral("modèle absent"),
                   "an export never drops the neural denoising the preview had")) return 1;
        if (!check(!ExportService::exportImage(source, {}, target, QStringLiteral("PNG"), 92, nullptr, 1024).success,
                   "no export without a memory controller")) return 1;
        if (!check(!ExportService::writeImage(source, {}, target, QStringLiteral("BMP"), 92).success,
                   "an unsupported format is refused")) return 1;
        QString error;
        if (!check(ExportService::renderSrgb16({}, {}, &error).isNull() && !error.isEmpty(),
                   "an empty source gives no pixels and an error")) return 1;
    }
    {
        // Applying settings keeps each photo's framing, masks and automatic white balance.
        Sidecar::Document own;
        own.settings.geometry.rotation = 7.0f;
        own.settings.automaticWhiteBalance = true;
        own.settings.temperature = 6100;
        if (!check(Sidecar::write(b, own), "target sidecar written")) return 1;
        ExportService::Settings copied;
        copied.brightness = 0.75f;
        copied.temperature = 3000;
        copied.geometry.rotation = -3.0f;
        ExportService::UserImageMetadata annotation;
        annotation.rating = 3;
        const auto result = ExportService::applyToFiles({b, c}, copied, true, {{c, annotation}});
        const auto first = Sidecar::read(b), second = Sidecar::read(c);
        if (!check(result.written == 2 && result.failed.isEmpty() && first && second, "both sidecars written")) return 1;
        if (!check(first->settings.brightness == 0.75f && first->settings.geometry.rotation == 7.0 &&
                       first->settings.automaticWhiteBalance && first->settings.temperature == 6100,
                   "the framing and the automatic white balance stay the photo's")) return 1;
        if (!check(second->settings.brightness == 0.75f && second->settings.geometry.rotation == 0.0 &&
                       second->settings.temperature == 5200 && second->metadata.rating == 3,
                   "an as-shot temperature and the annotations go to a photo without sidecar")) return 1;
    }
    {
        const auto ok = ExportService::summary({3, {}, false}, QStringLiteral("Fait."));
        const auto failed = ExportService::summary({1, {QStringLiteral("1"), QStringLiteral("2"), QStringLiteral("3"),
                                                        QStringLiteral("4")}, false}, QStringLiteral("Fait."));
        if (!check(!ok.error && ok.message == QStringLiteral("Fait.") && failed.error &&
                       failed.message.contains(QStringLiteral("4 image(s)")) &&
                       failed.message.endsWith(QStringLiteral("1, 2, 3, …")),
                   "a batch summary names at most three failures")) return 1;
    }
    std::cout << "export service tests passed\n";
    return 0;
}
