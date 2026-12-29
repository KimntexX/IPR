#include "ColorLabel.h"
#include "RecipeCodec.h"
#include "Sidecar.h"

#include <QCborArray>
#include <QCborMap>
#include <QCborValue>
#include <QCoreApplication>
#include <QDataStream>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>

#include <cmath>
#include <iostream>
#include <limits>

namespace {
bool check(bool condition, const char *message)
{
    if (!condition)
        std::cerr << "FAILED: " << message << '\n';
    return condition;
}

QByteArray readBytes(const QString &path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

bool writeBytes(const QString &path, const QByteArray &bytes)
{
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size();
}

// The sidecar as a CBOR map, to alter it as another IPR version or a damaged file would.
QCborMap documentOf(const QString &source)
{
    const QCborValue value = QCborValue::fromCbor(readBytes(Sidecar::path(source)));
    return (value.isTag() ? value.taggedValue() : value).toMap();
}

bool writeDocument(const QString &source, const QCborMap &map)
{
    return writeBytes(Sidecar::path(source), QCborValue(QCborKnownTags::Signature, map).toCbor());
}

// A version 9 sidecar of the former binary format, as IPR alpha wrote it.
bool writeVersion9(const QString &source)
{
    QFile file(Sidecar::path(source));
    if (!file.open(QIODevice::WriteOnly)) return false;
    QDataStream stream(&file);
    stream.setVersion(QDataStream::Qt_6_4);
    const QFileInfo info(source);
    stream << quint32(0x49505231u) << quint16(9) << qint64(info.size())
           << qint64(info.lastModified().toMSecsSinceEpoch());
    stream << float(0.75f) << qint32(20) << qint32(0) << false;
    for (int index = 0; index < 12; ++index)   // shadows ... grain; temperature is the fifth
        stream << qint32(index == 4 ? 6100 : index == 0 ? -15 : 0);
    stream << qint32(12) << qint32(34) << qint32(56) << float(1.5f) << qint32(78);
    for (int band = 0; band < 8; ++band)
        stream << qint32(band) << qint32(-band) << qint32(2 * band);
    for (int zone = 0; zone < 3; ++zone)
        stream << qint32(200 + zone) << qint32(4 + zone);
    stream << true;
    stream << qint32(2) << float(0) << float(0.1f) << float(1) << float(0.9f);
    for (int curve = 1; curve < 4; ++curve)
        stream << qint32(0);
    stream << int(3) << QStringLiteral("green") << true << true << true;
    stream << QStringLiteral("profile.dcp") << QStringLiteral("p256") << QStringLiteral("manifest.json")
           << QStringLiteral("m256") << true << QStringLiteral("engine-7");
    stream << QStringLiteral("lens.lcp") << QStringLiteral("l256") << true << false << true;
    stream << qint32(80) << qint32(-30);
    stream << qint32(90) << qint32(10) << qint32(1) << qint32(2) << qint32(3) << qint32(4);
    stream << qint32(1) << 0.3 << 0.5 << 0.4 << qint32(-20) << qint32(10) << qint32(5) << qint32(0) << qint32(60);
    return stream.status() == QDataStream::Ok;
}

// Files written by the code of their time (5004e4c for version 7, 8081a25 for version 8), of a photo
// of 1000 bytes: what an alpha left on a disk, not what this test believes it left.
bool convertsHistoricalFile(const QDir &folder, int version)
{
    const QString source = folder.filePath(QStringLiteral("historical-%1.CR3").arg(version));
    QFile photo(source);
    if (!photo.open(QIODevice::WriteOnly) || !photo.resize(1000)) return false;
    photo.close();
    if (!photo.open(QIODevice::ReadWrite) ||
        !photo.setFileTime(QDateTime::fromMSecsSinceEpoch(1761480000000), QFileDevice::FileModificationTime)) return false;
    photo.close();
    if (!QFile::copy(QStringLiteral(IPR_FIXTURES "/sidecar-v%1.ipr").arg(version), Sidecar::path(source))) return false;
    QFile::setPermissions(Sidecar::path(source), QFile::ReadOwner | QFile::WriteOwner);

    const auto holds = [version](const Sidecar::Document &d) {
        const auto &s = d.settings;
        bool mixer = true;
        for (int i = 0; i < 8; ++i)
            mixer = mixer && s.mixerHue[size_t(i)] == i + 1 && s.mixerSaturation[size_t(i)] == -i - 2 && s.mixerLuminance[size_t(i)] == 3 * i;
        bool grading = s.gradingBlending == 62 && s.gradingBalance == -14;
        for (int i = 0; i < 4; ++i) {   // the global wheel and the luminances come with version 8
            grading = grading && s.gradingHue[size_t(i)] == (version == 8 || i < 3 ? 30 + 60 * i : 0) &&
                      s.gradingSaturation[size_t(i)] == (version == 8 || i < 3 ? 8 + i : 0) &&
                      s.gradingLuminance[size_t(i)] == (version == 8 ? 5 - 4 * i : 0);
        }
        return s.brightness == 0.35f && s.contrast == 18 && s.shadows == 42 && s.blacks == -7 && s.highlights == -63 && s.whites == 11 &&
               s.temperature == 5450 && s.tint == 6 && s.vibrance == 14 && s.saturation == -3 && s.texture == 21 && s.clarity == 9 &&
               s.dehaze == 5 && s.grain == 2 && s.denoiseLuminance == 25 && s.denoiseChrominance == 31 && s.sharpeningAmount == 48 &&
               s.sharpeningRadius == 1.25f && s.sharpeningMasking == 17 && mixer && grading &&
               s.toneCurves[ToneCurve::Luminance].size() == 3 && s.toneCurves[ToneCurve::Luminance][1].y == 0.55f &&
               s.pointColor.count == 0 && s.localMasks.empty() && s.retouches.empty() &&
               d.metadata.rating == 4 && d.metadata.colorLabel == QStringLiteral("blue") && d.metadata.flagged &&
               d.raw.profile == QStringLiteral("profiles/Camera Standard \u00e9.dcp") && d.raw.lensProfile == QStringLiteral("profiles/lens.lcp") &&
               d.raw.lensProfileResolved && d.raw.lensCorrectionEnabled && !d.raw.chromaticAberrationEnabled;
    };
    const auto older = Sidecar::read(source);
    if (!older || older->format != Sidecar::Format::Older || !holds(*older) || !Sidecar::write(source, *older)) return false;
    const auto current = Sidecar::read(source);
    return current && current->format == Sidecar::Format::Current && holds(*current);
}
}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    // sidecarTests PHOTO: summary of an existing sidecar (format, masks and their shapes), read only.
    if (argc > 1) {
        const auto in = Sidecar::read(QString::fromLocal8Bit(argv[1]));
        if (!in) {
            std::cerr << "no readable sidecar\n";
            return 1;
        }
        const char *formats[] = {"current", "older", "newer"};
        std::cout << "format " << formats[int(in->format)] << ", " << in->settings.localMasks.size() << " mask(s)\n";
        for (const auto &mask : in->settings.localMasks) {
            std::cout << "  " << mask.name.toStdString() << ':';
            for (const auto &shape : mask.shapes)
                std::cout << ' ' << LocalAdjustments::kindName(shape.kind).toStdString();
            std::cout << '\n';
        }
        return 0;
    }
    {
        // The packed history says itself how large it is: a damaged one that asks for 4 GB is dropped, and
        // the recipe still opens.
        QTemporaryDir folder;
        const QString photo = folder.filePath(QStringLiteral("photo.cr3"));
        QFile file(photo);
        Sidecar::Document document;
        document.settings.temperature = 4800;
        document.history.reset(RecipeCodec::encodeRecipe({}, {}));
        document.history.record(RecipeCodec::encodeRecipe(document.settings, {}));
        if (!check(file.open(QIODevice::WriteOnly) && file.write("photo") == 5 && file.flush() && Sidecar::write(photo, document), "a sidecar with a history")) return 1;
        QFile sidecar(Sidecar::path(photo));
        if (!check(sidecar.open(QIODevice::ReadOnly), "it is there")) return 1;
        const QByteArray bytes = sidecar.readAll();
        sidecar.close();
        QCborValue value = QCborValue::fromCbor(bytes);
        const QByteArray packed = (value.isTag() ? value.taggedValue() : value).toMap().value(QStringLiteral("history")).toByteArray();
        QByteArray swollen = packed, damaged = bytes;
        swollen.replace(0, 4, QByteArray(4, char(0xff)));
        damaged.replace(packed, swollen);
        const auto whole = Sidecar::read(photo);
        if (!check(packed.size() > 4 && damaged != bytes && whole && whole->history.size() == 2, "the whole one is read")) return 1;
        if (!check(sidecar.open(QIODevice::WriteOnly) && sidecar.write(damaged) == damaged.size() && sidecar.flush(), "damaged")) return 1;
        const auto kept = Sidecar::read(photo);
        if (!check(kept && kept->settings.temperature == 4800 && kept->history.isEmpty(), "the recipe opens without its history")) return 1;
    }
    {
        EditRecipe::Settings cones;
        LocalAdjustments::Mask mask;
        LocalAdjustments::Shape shape;
        shape.kind = LocalAdjustments::Kind::Trapezoid;
        shape.startWidth = .17f; shape.endWidth = .51f;
        shape.diffusion = .73f;
        mask.frame.rotation = 19;
        mask.shapes.push_back(shape); cones.localMasks.push_back(mask);
        EditRecipe::Settings restored;
        if (!check(RecipeCodec::decodeSettings(RecipeCodec::encodeSettings(cones), restored) &&
                   restored.localMasks == cones.localMasks, "cone widths and kind round trip")) return 1;
        {
            // A recipe saved with the former decode-time automatic white balance still opens,
            // its other settings intact: the photo reopens with the camera's white balance.
            QCborMap former = RecipeCodec::encodeSettings(cones);
            former.insert(QStringLiteral("automaticWhiteBalance"), true);
            EditRecipe::Settings migrated;
            if (!check(RecipeCodec::decodeSettings(former, migrated) && migrated.localMasks == cones.localMasks &&
                       !RecipeCodec::encodeSettings(migrated).contains(QStringLiteral("automaticWhiteBalance")),
                       "the former automatic white balance is read and no longer written")) return 1;
        }
        {
            EditRecipe::Settings objects;
            LocalAdjustments::Mask objectMask;
            LocalAdjustments::Shape object;
            object.kind = LocalAdjustments::Kind::Object;
            object.objectAsset = QString(64, QLatin1Char('a'));
            object.objectClicks = {{{.25f, .5f}, true}, {{.75f, .1f}, false}};
            object.objectPixels = std::make_shared<const ipr::Image>(ipr::Image::zeros({8, 4}, ipr::Depth::U8, 1));
            objectMask.shapes.push_back(object);
            objects.localMasks.push_back(objectMask);
            EditRecipe::Settings back;
            const auto encoded = RecipeCodec::encodeSettings(objects);
            if (!check(RecipeCodec::decodeSettings(encoded, back) && back.localMasks == objects.localMasks &&
                       !back.localMasks[0].shapes[0].objectPixels, "an object keeps its asset and clicks, not its pixels")) return 1;
            auto bad = encoded;
            auto badMasks = bad.value(QStringLiteral("localMasks")).toArray();
            auto badMask = badMasks[0].toMap();
            auto badShapes = badMask.value(QStringLiteral("shapes")).toArray();
            auto badShape = badShapes[0].toMap();
            badShape.insert(QStringLiteral("asset"), QStringLiteral("../outside"));
            badShapes[0] = badShape; badMask.insert(QStringLiteral("shapes"), badShapes);
            badMasks[0] = badMask; bad.insert(QStringLiteral("localMasks"), badMasks);
            if (!check(!RecipeCodec::decodeSettings(bad, back), "an object asset that is not a digest is refused")) return 1;
            badShape.insert(QStringLiteral("asset"), object.objectAsset);
            badShape.insert(QStringLiteral("clicks"), QCborArray{QCborArray{.5, .5}});
            badShapes[0] = badShape; badMask.insert(QStringLiteral("shapes"), badShapes);
            badMasks[0] = badMask; bad.insert(QStringLiteral("localMasks"), badMasks);
            if (!check(!RecipeCodec::decodeSettings(bad, back), "a malformed click is refused")) return 1;
        }
        auto old = RecipeCodec::encodeSettings(cones);
        auto masks = old.value(QStringLiteral("localMasks")).toArray();
        auto oldMask = masks[0].toMap();
        auto shapes = oldMask.value(QStringLiteral("shapes")).toArray();
        auto oldShape = shapes[0].toMap();
        oldShape.remove(QStringLiteral("diffusion"));
        shapes[0] = oldShape; oldMask.insert(QStringLiteral("shapes"), shapes);
        masks[0] = oldMask; old.insert(QStringLiteral("localMasks"), masks);
        if (!check(RecipeCodec::decodeSettings(old, restored) && restored.localMasks[0].shapes[0].diffusion == 0,
                   "missing diffusion migrates to no axial attenuation")) return 1;
        oldMask.remove(QStringLiteral("frame"));
        masks[0] = oldMask; old.insert(QStringLiteral("localMasks"), masks);
        old.insert(QStringLiteral("geometry"), QCborMap{{QStringLiteral("rotation"), 13.0}});
        if (!check(RecipeCodec::decodeSettings(old, restored) && restored.localMasks[0].frame.rotation == 13,
                   "older masks anchor to their saved geometry without moving on migration")) return 1;
        oldMask.insert(QStringLiteral("frame"), QStringLiteral("invalid"));
        masks[0] = oldMask; old.insert(QStringLiteral("localMasks"), masks);
        if (!check(!RecipeCodec::decodeSettings(old, restored), "invalid frame refused")) return 1;
    }
    {
        EditRecipe::RawDevelopment neural;
        neural.neuralStrength = 75;
        neural.neuralModelId = QStringLiteral("model-test");
        const auto encoded = RecipeCodec::encodeRaw(neural);
        EditRecipe::RawDevelopment restored;
        RecipeCodec::decodeRaw(encoded, restored);
        if (!check(restored.neuralStrength == 75 && restored.neuralModelId == neural.neuralModelId,
                   "neural recipe round trip")) return 1;
        RecipeCodec::decodeRaw(QCborMap{}, restored);
        if (!check(!RecipeCodec::encodeRaw(restored).contains(QStringLiteral("neuralStrength")),
                   "inactive recipe contains no neural strength")) return 1;
        if (!check(restored.neuralStrength == 0 && restored.neuralModelId.isEmpty(),
                   "old recipes disable neural processing even when reusing an object")) return 1;
        auto corrupt = encoded;
        corrupt.insert(QStringLiteral("neuralStrength"), 999);
        RecipeCodec::decodeRaw(corrupt, restored);
        if (!check(restored.neuralStrength == 100, "neural strength is bounded")) return 1;
    }
    QTemporaryDir directory;
    const QString source = QDir(directory.path()).filePath(QStringLiteral("photo.png"));
    if (!check(directory.isValid() && writeBytes(source, "x"), "source written"))
        return 1;

    // Every value round-trips through the current format.
    Sidecar::Document out;
    out.settings.brightness = 1.25f;
    out.settings.contrast = -12;
    out.settings.grayscale = true;
    out.settings.temperature = 4800;
    out.settings.sharpeningRadius = 1.7f;
    out.settings.mixerSaturation[7] = -40;
    out.settings.gradingLuminance[3] = 15;
    out.settings.gradingBlending = 70;
    out.settings.pointColor.count = 1;
    out.settings.pointColor.points[0].source = {3.908962, 0.586369, 0.432142};
    out.settings.pointColor.points[0].luminanceShift = 12;
    out.settings.toneCurves[ToneCurve::Blue] = {{0.0f, 0.1f}, {0.5f, 0.6f}, {1.0f, 0.95f}};
    out.metadata.rating = 4;
    out.metadata.colorLabel = QStringLiteral("red");
    out.metadata.ratingSet = true;
    out.raw.profile = QStringLiteral("Canon EOS R6m3 Camera Neutral.dcp");
    out.raw.lensProfileResolved = true;
    out.raw.chromaticAberrationEnabled = false;
    out.raw.developmentMode = EditRecipe::SignedDevelopment;
    if (!check(Sidecar::write(source, out), "sidecar written")) return 1;
    const QByteArray written = readBytes(Sidecar::path(source));
    if (!check(written.startsWith("\xd9\xd9\xf7"), "the sidecar is a self-described CBOR document")) return 1;
    {
        const auto in = Sidecar::read(source);
        if (!check(in && in->format == Sidecar::Format::Current, "the current format is read as current")) return 1;
        const auto &s = in->settings;
        if (!check(s.brightness == 1.25f && s.contrast == -12 && s.grayscale && s.temperature == 4800 &&
                   s.sharpeningRadius == 1.7f && s.mixerSaturation[7] == -40 && s.gradingLuminance[3] == 15 &&
                   s.gradingBlending == 70 && s.pointColor.count == 1 &&
                   s.pointColor.points[0].source == PointColor::Hsv(3.908962, 0.586369, 0.432142) &&
                   s.pointColor.points[0].luminanceShift == 12 && s.pointColor.points[0].range == 50 &&
                   s.toneCurves[ToneCurve::Blue].size() == 3 && s.toneCurves[ToneCurve::Blue][1].y == 0.6f &&
                   s.toneCurves[ToneCurve::Red].isEmpty(),
                   "settings round-trip")) return 1;
        if (!check(in->metadata.rating == 4 && in->metadata.colorLabel == QStringLiteral("red") &&
                   in->metadata.ratingSet && !in->metadata.colorLabelSet,
                   "user metadata round-trips")) return 1;
        if (!check(in->raw.profile == out.raw.profile && in->raw.lensProfileResolved &&
                   in->raw.lensCorrectionEnabled && !in->raw.chromaticAberrationEnabled &&
                   in->raw.developmentMode == EditRecipe::SignedDevelopment,
                   "the RAW development round-trips")) return 1;
    }

    // The edit history is saved with the recipe; a damaged history is dropped, the recipe still read.
    {
        Sidecar::Document edited = out;
        edited.history.reset(RecipeCodec::encodeSettings({}));
        edited.history.record(RecipeCodec::encodeSettings(out.settings));
        edited.history.addSnapshot(QStringLiteral("Warm"), 7);
        const auto in = Sidecar::write(source, edited) ? Sidecar::read(source) : std::nullopt;
        if (!check(in && in->history.size() == 2 && in->history.position() == 1 &&
                   in->history.snapshots().size() == 1 && in->history.snapshots()[0].name == QStringLiteral("Warm"),
                   "the history round-trips")) return 1;
        QCborMap map = documentOf(source);
        if (!check(map.value(QStringLiteral("history")).isByteArray(), "the history is stored compressed")) return 1;
        map.insert(QStringLiteral("history"), QByteArray("not a history"));
        if (!check(writeDocument(source, map), "damaged history written")) return 1;
        const auto damaged = Sidecar::read(source);
        if (!check(damaged && damaged->history.isEmpty() && damaged->settings.temperature == 4800,
                   "a damaged history is dropped and the recipe kept")) return 1;
        if (!check(Sidecar::write(source, out), "sidecar rewritten without history")) return 1;
    }

    // A section or field this IPR does not know is skipped; a missing field takes its default.
    {
        QCborMap map = documentOf(source);
        map.insert(QStringLiteral("masks"), QCborMap{{QStringLiteral("count"), 3}});
        QCborMap settings = map.value(QStringLiteral("settings")).toMap();
        settings.insert(QStringLiteral("futureSlider"), 42);
        settings.remove(QStringLiteral("contrast"));
        map.insert(QStringLiteral("settings"), settings);
        if (!check(writeDocument(source, map), "extended sidecar written")) return 1;
        const auto in = Sidecar::read(source);
        if (!check(in && in->format == Sidecar::Format::Current && in->settings.contrast == 0 &&
                   in->settings.temperature == 4800,
                   "unknown sections and fields are skipped, missing ones take their default")) return 1;
    }

    // Version 10 still reads and is rewritten in the sole current format.
    {
        QCborMap map = documentOf(source);
        QCborMap header = map.value(QStringLiteral("ipr")).toMap();
        header.insert(QStringLiteral("format"), 10);
        map.insert(QStringLiteral("ipr"), header);
        if (!check(writeDocument(source,map), "version 10 fixture written")) return 1;
        const auto in = Sidecar::read(source);
        if (!check(in && in->format == Sidecar::Format::Older && in->settings.temperature == 4800 &&
                   Sidecar::write(source,*in), "version 10 settings are retained")) return 1;
        const auto rewritten = Sidecar::read(source);
        if (!check(rewritten && rewritten->format == Sidecar::Format::Current,
                   "version 10 migrates to the current format")) return 1;
    }

    // Format 14 was written by two branches (retouch targets; polygon and raster correction
    // masks) and 15 added model masks: 16 read all three, fields by name, and wrote their union;
    // the current format still reads them.
    {
        auto withMasks = Sidecar::read(source);
        if (!check(withMasks.has_value(), "sidecar for the mask formats")) return 1;
        LocalAdjustments::Mask mask;
        LocalAdjustments::Shape polygon;
        polygon.kind = LocalAdjustments::Kind::Polygon;
        polygon.polygon = {{.2f, .2f}, {.8f, .25f}, {.5f, .9f}};
        LocalAdjustments::Shape correction;
        correction.kind = LocalAdjustments::Kind::RasterCorrection;
        correction.raster = MaskRaster::difference({4, 3}, std::vector<std::uint8_t>(12, 0),
                                                   {0, 255, 0, 0, 0, 255, 255, 0, 0, 0, 0, 0});
        LocalAdjustments::Shape object;
        object.kind = LocalAdjustments::Kind::Object;
        object.objectAsset = QString(64, QLatin1Char('b'));
        object.objectClicks = {{{.4f, .6f}, true}};
        mask.shapes = {polygon, correction, object};
        withMasks->settings.localMasks = {mask};
        if (!check(MaskRaster::valid(correction.raster) && Sidecar::write(source, *withMasks),
                   "polygon, raster correction and object masks written")) return 1;
        for (const int older : {14, 15}) {
            QCborMap map = documentOf(source);
            QCborMap header = map.value(QStringLiteral("ipr")).toMap();
            header.insert(QStringLiteral("format"), older);
            map.insert(QStringLiteral("ipr"), header);
            if (!check(writeDocument(source, map), "older mask format written")) return 1;
            const auto in = Sidecar::read(source);
            if (!check(in && in->format == Sidecar::Format::Older && in->settings.localMasks == withMasks->settings.localMasks,
                       "formats 14 and 15 keep every mask shape")) return 1;
            if (!check(Sidecar::write(source, *in) && Sidecar::read(source)->format == Sidecar::Format::Current &&
                       documentOf(source).value(QStringLiteral("ipr")).toMap().value(QStringLiteral("format")).toInteger() ==
                           Sidecar::FormatVersion,
                       "the first save writes the current format")) return 1;
        }
    }

    // Format 17: a retouch takes its zone from an object mask (B6). The recipe keeps the asset's
    // name and the margin; the pixels are attached from .ipr-data, not stored in the sidecar.
    {
        auto withRetouch = Sidecar::read(source);
        if (!check(withRetouch.has_value(), "sidecar for the retouch objects")) return 1;
        Retouch::Operation byObject;
        byObject.kind = Retouch::Kind::Remove;
        byObject.objectAsset = QString(64, QLatin1Char('d'));
        byObject.objectMargin = 0.006f;
        withRetouch->settings.retouches = {byObject};
        if (!check(Sidecar::write(source, *withRetouch), "a retouch from an object written")) return 1;
        const auto in = Sidecar::read(source);
        if (!check(in && in->format == Sidecar::Format::Current && in->settings.retouches.size() == 1 &&
                       in->settings.retouches[0] == byObject && !in->settings.retouches[0].objectPixels,
                   "its object and margin are read back, its pixels are not in the sidecar")) return 1;
        if (!check(documentOf(source).value(QStringLiteral("ipr")).toMap().value(QStringLiteral("format")).toInteger() == Sidecar::FormatVersion,
                   "it is written at the current format")) return 1;
        // A format 16 file has retouches without objects: they read as before.
        withRetouch->settings.retouches = {};
        Retouch::Operation stroked;
        LocalAdjustments::BrushStroke stroke;
        stroke.points = {{.3f, .3f}};
        stroked.strokes = {stroke};
        withRetouch->settings.retouches = {stroked};
        if (!check(Sidecar::write(source, *withRetouch), "a stroked retouch written")) return 1;
        QCborMap map = documentOf(source);
        QCborMap header = map.value(QStringLiteral("ipr")).toMap();
        header.insert(QStringLiteral("format"), 16);
        map.insert(QStringLiteral("ipr"), header);
        if (!check(writeDocument(source, map), "format 16 written")) return 1;
        const auto older = Sidecar::read(source);
        if (!check(older && older->format == Sidecar::Format::Older && older->settings.retouches.size() == 1 &&
                       older->settings.retouches[0].objectAsset.isEmpty() && older->settings.retouches[0].strokes.size() == 1,
                   "format 16 retouches read as before")) return 1;
    }

    // A file written by a newer IPR opens read-only: it is read, never overwritten.
    {
        QCborMap map = documentOf(source);
        QCborMap header = map.value(QStringLiteral("ipr")).toMap();
        header.insert(QStringLiteral("format"), Sidecar::FormatVersion + 1);
        map.insert(QStringLiteral("ipr"), header);
        if (!check(writeDocument(source, map), "newer sidecar written")) return 1;
        const QByteArray newer = readBytes(Sidecar::path(source));
        const auto in = Sidecar::read(source);
        if (!check(in && in->format == Sidecar::Format::Newer && in->settings.temperature == 4800,
                   "a newer sidecar is read and reported as newer")) return 1;
        if (!check(!Sidecar::write(source, out) && readBytes(Sidecar::path(source)) == newer,
                   "a newer sidecar is never overwritten")) return 1;
    }

    {
        QTemporaryDir historical;
        for (const int version : {7, 8})
            if (!check(historical.isValid() && convertsHistoricalFile(QDir(historical.path()), version),
                       version == 7 ? "a file written by version 7 is converted" : "a file written by version 8 is converted"))
                return 1;
    }

    // A former binary sidecar is converted in memory, then rewritten at the current format.
    {
        if (!check(writeVersion9(source), "version 9 sidecar written")) return 1;
        const auto in = Sidecar::read(source);
        if (!check(in && in->format == Sidecar::Format::Older, "a binary sidecar is read as older")) return 1;
        const auto &s = in->settings;
        if (!check(s.brightness == 0.75f && s.contrast == 20 && s.shadows == -15 && s.temperature == 6100 &&
                   s.denoiseLuminance == 12 && s.sharpeningRadius == 1.5f && s.mixerLuminance[7] == 14 &&
                   s.gradingHue[2] == 202 && s.gradingHue[3] == 90 && s.gradingLuminance[3] == 4 &&
                   s.gradingBlending == 80 && s.gradingBalance == -30 &&
                   s.toneCurves[ToneCurve::Luminance].size() == 2 && s.pointColor.count == 1 &&
                   s.pointColor.points[0].hueShift == -20 && s.pointColor.points[0].range == 60,
                   "version 9 settings are converted")) return 1;
        if (!check(in->metadata.rating == 3 && in->metadata.colorLabel == QStringLiteral("green") &&
                   in->raw.profile == QStringLiteral("profile.dcp") && in->raw.engineVersion == QStringLiteral("engine-7") &&
                   in->raw.lensProfileResolved && !in->raw.lensCorrectionEnabled,
                   "version 9 metadata and RAW development are converted")) return 1;
        Sidecar::Document upgraded = *in;
        if (!check(Sidecar::write(source, upgraded), "the converted sidecar is written")) return 1;
        const auto again = Sidecar::read(source);
        if (!check(again && again->format == Sidecar::Format::Current && again->settings.temperature == 6100 &&
                   again->raw.engineVersion == QStringLiteral("engine-7"),
                   "the first save upgrades the file to the current format")) return 1;
    }

    // A file holding values no control can reach, as a damaged or hand-edited one would.
    out = {};
    out.settings.brightness = 40.0f;
    out.settings.contrast = 900;
    out.settings.blur = -3;
    out.settings.temperature = 100;
    out.settings.tint = 400;
    out.settings.grain = 250;
    out.settings.denoiseLuminance = 300;
    out.settings.sharpeningRadius = 9.0f;
    out.settings.mixerHue[2] = -500;
    out.settings.gradingHue[1] = 720;
    out.settings.gradingSaturation[0] = -20;
    out.settings.gradingBlending = 140;
    out.settings.pointColor.count = 1;
    out.settings.pointColor.points[0].source = {0.3, 0.5, 0.4};
    out.settings.pointColor.points[0].hueShift = 180;
    out.settings.pointColor.points[0].range = -10;
    out.settings.toneCurves[ToneCurve::Red] = {{0.8f, 0.9f}, {1.4f, 1.0f}, {0.2f, -0.5f}, {0.2005f, 0.4f}, {0.5f, 2.0f}};
    out.metadata.rating = 12;
    if (!check(Sidecar::write(source, out), "out-of-range sidecar written")) return 1;
    {
        const auto in = Sidecar::read(source);
        if (!check(bool(in), "an out-of-range sidecar is still read")) return 1;
        const auto &s = in->settings;
        if (!check(s.brightness == 5.0f && s.contrast == 100 && s.blur == 0 && s.temperature == 2000 &&
                   s.tint == 150 && s.grain == 100 && s.denoiseLuminance == 100 && s.sharpeningRadius == 3.0f,
                   "global values are bounded as the controls bound them")) return 1;
        if (!check(s.mixerHue[2] == -100 && s.gradingHue[1] == 359 && s.gradingSaturation[0] == 0 &&
                   s.gradingBlending == 100 && s.pointColor.points[0].hueShift == 100 &&
                   s.pointColor.points[0].range == 0 && in->metadata.rating == 5,
                   "colour and annotation values are bounded")) return 1;
        const QVector<ToneCurve::Point> &curve = s.toneCurves[ToneCurve::Red];
        if (!check(curve.size() == 3 && curve[0].x == 0.2f && curve[0].y == 0.0f && curve[1].x == 0.5f &&
                   curve[1].y == 1.0f && curve[2].x == 0.8f,
                   "curve points are sorted, kept in [0, 1] and merged when too close")) return 1;
        if (!check(s.toneCurves[ToneCurve::Green].isEmpty(), "an empty curve stays the identity")) return 1;
    }

    // A value that is not a number, too many points or a damaged document make the file unusable.
    out = {};
    out.settings.brightness = std::numeric_limits<float>::quiet_NaN();
    if (!check(Sidecar::write(source, out), "non-finite sidecar written")) return 1;
    if (!check(!Sidecar::read(source), "a non-finite exposure rejects the file")) return 1;
    {
        out = {};
        if (!check(Sidecar::write(source, out), "plain sidecar written")) return 1;
        QCborMap map = documentOf(source);
        QCborMap settings = map.value(QStringLiteral("settings")).toMap();
        QCborArray points;
        for (size_t index = 0; index <= PointColor::MaxPoints; ++index)
            points.append(QCborMap{{QStringLiteral("source"), QCborArray{0.1, 0.5, 0.5}}});
        settings.insert(QStringLiteral("pointColor"), points);
        map.insert(QStringLiteral("settings"), settings);
        if (!check(writeDocument(source, map) && !Sidecar::read(source), "too many colour points are refused"))
            return 1;
    }
    if (!check(writeBytes(Sidecar::path(source), written.left(written.size() / 2)) && !Sidecar::read(source),
               "a truncated document is refused")) return 1;

    // A sidecar belongs to one state of its photo.
    if (!check(Sidecar::write(source, {}) && writeBytes(source, "changed") && !Sidecar::read(source),
               "a sidecar of another version of the photo is ignored")) return 1;
    // The date of the same photo may shift: a change of season on a memory card, a copy of a raw file.
    {
        const QDateTime taken = QDateTime::fromMSecsSinceEpoch(1761480000000);
        const auto dated = [](const QString &path, const QDateTime &date) {
            QFile file(path);
            return file.open(QIODevice::ReadWrite) && file.setFileTime(date, QFileDevice::FileModificationTime);
        };
        Sidecar::Document edited;
        edited.settings.contrast = 33;
        const QString raw = QDir(directory.path()).filePath(QStringLiteral("clock.CR3"));
        const QString tiff = QDir(directory.path()).filePath(QStringLiteral("clock.tif"));
        for (const QString &photo : {raw, tiff})
            if (!check(writeBytes(photo, "photo") && dated(photo, taken) && Sidecar::write(photo, edited), "dated photo written")) return 1;
        const auto keeps = [](const QString &photo) {
            const auto found = Sidecar::read(photo);
            return found && found->settings.contrast == 33;
        };
        const QString fixedSize = QDir(directory.path()).filePath(QStringLiteral("clock.ARW"));   // may be uncompressed
        if (!check(writeBytes(fixedSize, "photo") && dated(fixedSize, taken) && Sidecar::write(fixedSize, edited), "dated ARW written")) return 1;
        for (const qint64 seconds : {1, 2, 3600, -3600, 3601, 19800, -86400}) {   // roundings, an hour, India, a day
            if (!check(dated(fixedSize, taken.addSecs(seconds)) && keeps(fixedSize), "a shift of the clock keeps any raw file's edits")) return 1;
            if (!check(dated(raw, taken.addSecs(seconds)) && dated(tiff, taken.addSecs(seconds)) && keeps(raw) && keeps(tiff),
                       "a shift of the clock keeps the edits")) return 1;
        }
        for (const qint64 seconds : {10, 400, 1234567}) {
            if (!check(dated(raw, taken.addSecs(seconds)) && keeps(raw), "a raw file copied with another date keeps its edits")) return 1;
            if (!check(dated(tiff, taken.addSecs(seconds)) && !keeps(tiff), "a picture exported again does not take the former edits")) return 1;
            if (!check(dated(fixedSize, taken.addSecs(seconds)) && !keeps(fixedSize),
                       "another picture of a fixed-size raw format does not take the former edits")) return 1;
        }
        // Saved again, the recipe takes the new date.
        if (!check(dated(raw, taken.addSecs(3600)) && Sidecar::write(raw, *Sidecar::read(raw)) && keeps(raw), "shifted recipe saved again")) return 1;
        // A newer file stays protected through the shift too.
        QCborMap map = documentOf(tiff);
        QCborMap header = map.value(QStringLiteral("ipr")).toMap();
        header.insert(QStringLiteral("format"), Sidecar::FormatVersion + 1);
        map.insert(QStringLiteral("ipr"), header);
        if (!check(writeDocument(tiff, map) && dated(tiff, taken.addSecs(3600)) && !Sidecar::write(tiff, edited),
                   "a newer recipe is not overwritten after a shift of the clock")) return 1;
        if (!check(writeBytes(raw, "another photo") && !Sidecar::read(raw), "a raw file of another size does not take the edits")) return 1;
    }
    if (!check(!Sidecar::read(QDir(directory.path()).filePath(QStringLiteral("absent.png"))),
               "a photo without a sidecar has no document")) return 1;

    // Colour labels go by a stable key; the translated names earlier versions saved, and the names
    // Lightroom writes, are read as that key.
    if (!check(ColorLabel::keys() == QStringList({"red", "yellow", "green", "blue", "purple"}) &&
               ColorLabel::normalized(QStringLiteral("Rouge")) == QStringLiteral("red") &&
               ColorLabel::normalized(QStringLiteral(" violet ")) == QStringLiteral("purple") &&
               ColorLabel::normalized(QStringLiteral("Yellow")) == QStringLiteral("yellow") &&
               ColorLabel::normalized(QStringLiteral("GREEN")) == QStringLiteral("green") &&
               ColorLabel::normalized(QStringLiteral("blue")) == QStringLiteral("blue") &&
               ColorLabel::normalized(QString()).isEmpty() &&
               ColorLabel::normalized(QStringLiteral("To Print")) == QStringLiteral("To Print") &&
               ColorLabel::displayName(QStringLiteral("purple")) == QStringLiteral("Violet") &&
               ColorLabel::displayName(QStringLiteral("To Print")) == QStringLiteral("To Print"),
               "colour labels have stable keys and their former names")) return 1;
    {
        const QString labelled = QDir(directory.path()).filePath(QStringLiteral("labelled.png"));
        Sidecar::Document document;
        document.metadata.rating = 3;
        document.metadata.ratingSet = true;
        document.metadata.colorLabel = QStringLiteral("red");
        document.metadata.colorLabelSet = true;
        document.metadata.flagged = true;
        document.settings.contrast = 25;
        document.history.reset(RecipeCodec::encodeRecipe({}, {}));
        document.history.record(RecipeCodec::encodeRecipe(document.settings, {}));
        if (!check(writeBytes(labelled, "labelled photo") && Sidecar::write(labelled, document),
                   "labelled sidecar written")) return 1;
        // A label saved under its French name by an earlier IPR.
        QCborMap map = documentOf(labelled);
        QCborMap metadata = map.value(QStringLiteral("metadata")).toMap();
        metadata.insert(QStringLiteral("colorLabel"), QStringLiteral("Rouge"));
        map.insert(QStringLiteral("metadata"), metadata);
        if (!check(writeDocument(labelled, map), "former label written")) return 1;
        const auto full = Sidecar::read(labelled);
        const auto light = Sidecar::readMetadata(labelled);
        if (!check(full && full->metadata.colorLabel == QStringLiteral("red") && full->history.size() == 2,
                   "a former label name is read as its key")) return 1;
        if (!check(light && light->rating == 3 && light->ratingSet && light->colorLabel == QStringLiteral("red") &&
                   light->colorLabelSet && light->flagged,
                   "the metadata alone reads the stars, the label and the flag")) return 1;
        if (!check(!Sidecar::readMetadata(QDir(directory.path()).filePath(QStringLiteral("absent.png"))) &&
                   writeBytes(labelled, "the same photo, edited elsewhere") && !Sidecar::readMetadata(labelled),
                   "the metadata alone follows the same identity of the photo as the whole sidecar")) return 1;
        const QString former = QDir(directory.path()).filePath(QStringLiteral("former.png"));
        if (!check(writeBytes(former, "former photo") && writeVersion9(former), "former binary sidecar written")) return 1;
        const auto binary = Sidecar::readMetadata(former);
        if (!check(binary && binary->rating == 3 && binary->colorLabel == QStringLiteral("green") && binary->flagged,
                   "the metadata alone of a former binary sidecar")) return 1;
    }

    std::cout << "sidecar: ok\n";
    return 0;
}
