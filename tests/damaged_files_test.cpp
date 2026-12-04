// Every kind of file IPR reads, damaged at random: each must be read or refused, never read beyond its
// end, overflow a computation or stop the program. Meant for the sanitizers (IPR_SANITIZERS), which see
// what goes unnoticed otherwise; without them, it still finds the crashes and the endless readings.
//   damagedFilesTests STYLES_FOLDER LENSFUN_FIXTURE [ROUNDS [FOLDER_OF_REAL_FILES]]
#include "CameraDng.h"
#include "CameraProfileEngine.h"
#include "CameraProfileLibrary.h"
#include "ColorPipeline.h"
#include "ImageExporter.h"
#include "ImageImporter.h"
#include "LensfunCalibration.h"
#include "LensfunDatabase.h"
#include "NoiseLaw.h"
#include "NoiseReport.h"
#include "Pixels.h"
#include "RawDecoder.h"
#include "RawNormalization.h"
#include "RawSelection.h"
#include "RecipeCodec.h"
#include "RenderChain.h"
#include "Sidecar.h"

#include <QCborArray>
#include <QCborMap>
#include <QCborValue>
#include <QDataStream>
#include <QDir>
#include <QDirIterator>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QImage>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStandardPaths>
#include <QTemporaryDir>

#include <algorithm>
#include <cstdio>
#include <functional>
#include <iostream>
#include <limits>
#include <map>
#include <random>
#include <string>

namespace {

using Random = std::mt19937;

constexpr qint64 SlowMs = 10'000;   // told, and kept where IPR_KEEP_SLOW says

int below(Random &random, qsizetype limit) { return limit > 0 ? int(random() % std::uint32_t(limit)) : 0; }

QByteArray contents(const QString &path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

bool write(const QString &path, const QByteArray &bytes)
{
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size();
}

// One to eight wounds: what a bad disk, a cut download or a hostile hand does.
QByteArray damaged(QByteArray bytes, Random &random)
{
    static const char *const extremes[] = {"\x00\x00\x00\x00", "\xff\xff\xff\xff", "\x7f\xff\xff\xff", "\xff\xff\xff\x7f", "\x80\x00\x00\x00",
                                           "\x00\x00\x00\x80", "\x01\x00\x00\x00", "\x00\x00\x00\x01", "\x00\x00\xc0\x7f", "\x00\x00\x80\xff"};
    // The directories, sizes and offsets are near the beginning: half of the wounds are there.
    const auto place = [&](int size) {
        const qsizetype reach = std::max<qsizetype>(1, bytes.size() - size);
        return below(random, random() % 2 ? std::min<qsizetype>(512, reach) : reach);
    };
    for (int wounds = 1 + below(random, 8); wounds > 0 && bytes.size() > 8; --wounds)
        switch (below(random, 7)) {
        case 0: bytes[place(1)] = char(random()); break;
        case 1: bytes[place(1)] = char(bytes.at(place(1)) ^ (1 << below(random, 8))); break;
        case 2: bytes.replace(place(4), 4, QByteArray(extremes[below(random, std::size(extremes))], 4)); break;
        case 3: bytes.truncate(below(random, bytes.size())); break;
        case 4: bytes.remove(place(16), 1 + below(random, 16)); break;
        case 5: bytes.insert(place(1), bytes.mid(place(64), 1 + below(random, 64))); break;
        case 6: {   // a number written as text
            static const QByteArray numbers[] = {"-1", "0", "1e999", "nan", "-inf", "99999999999999999999", "1e-320", ""};
            qsizetype at = place(1);
            while (at < bytes.size() && !std::isdigit(static_cast<unsigned char>(bytes.at(at)))) ++at;
            qsizetype end = at;
            while (end < bytes.size() && std::isdigit(static_cast<unsigned char>(bytes.at(end)))) ++end;
            if (end > at) bytes.replace(at, end - at, numbers[below(random, std::size(numbers))]);
            break;
        }
        }
    return bytes;
}

// A value another program, or a later version, could have written: of the right place, and absurd.
QCborValue absurd(const QCborValue &value, Random &random)
{
    static const double numbers[] = {0.0, -0.0, 1.0, -1.0, 0.5, 100.0, -100.0, 1e-30, 1e9, -1e9, 1e300, -1e300,
                                     std::numeric_limits<double>::quiet_NaN(), std::numeric_limits<double>::infinity(), -std::numeric_limits<double>::infinity()};
    static const qint64 integers[] = {0, 1, -1, 7, 100, -100, 255, 65536, std::numeric_limits<int>::max(), std::numeric_limits<int>::min(),
                                      std::numeric_limits<qint64>::max(), std::numeric_limits<qint64>::min()};
    switch (below(random, 8)) {
    case 0: return QCborValue(QCborValue::Null);
    case 1: return QStringLiteral("?");
    case 2: return QCborArray();
    case 3: return value.isInteger() ? QCborValue(numbers[below(random, std::size(numbers))]) : QCborValue(integers[below(random, std::size(integers))]);
    default: break;
    }
    if (value.isDouble()) return numbers[below(random, std::size(numbers))];
    if (value.isInteger()) return integers[below(random, std::size(integers))];
    if (value.isBool()) return !value.toBool();
    return value;
}

// Each scalar of a tree with a chance in `odds`; lists sometimes grow, shrink or repeat.
QCborValue wounded(const QCborValue &value, Random &random, int odds)
{
    if (value.isMap()) {
        QCborMap map;
        for (const auto &entry : value.toMap())
            if (below(random, 4 * odds)) map.insert(entry.first, wounded(entry.second, random, odds));
        return map;
    }
    if (value.isArray()) {
        QCborArray array;
        for (const QCborValue &entry : value.toArray()) {
            if (!below(random, 4 * odds)) continue;
            array.append(wounded(entry, random, odds));
            if (!below(random, 4 * odds)) array.append(array.last());
        }
        return array;
    }
    return below(random, odds) ? value : absurd(value, random);
}

// The settings of a sidecar, wounded inside its form: the file itself stays good.
QByteArray woundedRecipe(const QByteArray &sidecar, Random &random)
{
    const QCborValue whole = QCborValue::fromCbor(sidecar);
    QCborMap map = (whole.isTag() ? whole.taggedValue() : whole).toMap();
    const int odds = 2 + below(random, 40);
    for (const QString &part : {QStringLiteral("settings"), QStringLiteral("metadata"), QStringLiteral("raw")})
        map.insert(part, wounded(map.value(part), random, odds));
    return (whole.isTag() ? QCborValue(whole.tag(), map) : QCborValue(map)).toCbor();
}

ipr::Image patch(int width, int height)
{
    ipr::Image image = ipr::Image::create({width, height}, ipr::Depth::F32, 3);
    for (int y = 0; y < height; ++y)
        for (int x = 0; x < width; ++x)
            image.mutableRow<ipr::Vec3f>(y)[x] = ipr::Vec3f(float(x) / float(width), float(y) / float(height), 0.3f);
    return image;
}

const QString Make = QStringLiteral("Canon"), Model = QStringLiteral("EOS 60D"), Lens = QStringLiteral("EF50mm f/1.8 STM");

void readDcp(const QString &path)
{
    CameraProfileEngine::dcpMatchesCamera(path, Make, Model);
    CameraProfileEngine::dcpCameraData(path);
    CameraProfileLibrary::described({path});
    for (const double kelvin : {2000.0, 6500.0}) {
        ipr::Image image = patch(16, 12);
        CameraProfileEngine::applyDcp(path, image, kelvin);
        CameraProfileEngine::autoBlackSceneLuminance(path, image, kelvin);
    }
    QString error;
    const QString added = CameraProfileLibrary::add(path, Make, Model, &error);
    if (!added.isEmpty()) QFile::remove(added);
}

void readLens(const QString &path)
{
    CameraProfileEngine::lcpMatchesLens(path, Make, Model, {}, Lens);
    CameraProfileEngine::laterLcpVersion(path);
    CameraProfileEngine::CaptureSettings capture;
    capture.focalLengthMm = 50;
    capture.sensorWidthMm = 22.3;
    capture.aperture = 2.8;
    ipr::Image image = patch(48, 32);
    CameraProfileEngine::applyLcp(path, image, capture);
}

void readDng(const QString &path)
{
    CameraDng::Content content;
    if (CameraDng::isCameraDng(path)) CameraDng::read(path, content);
}

void readImage(const QString &path) { ImageImport::load(path); }

int sidecarsRead = 0;

void readSidecar(const QString &path)
{
    const auto document = Sidecar::read(path.chopped(4));
    if (!document) return;
    ++sidecarsRead;
    // What was read must also render: the preview, and the export of the photo.
    static const ColorPipeline::WorkingImage photo = [] {
        ColorPipeline::WorkingImage image;
        image.linearRgba = ipr::Image::create({180, 120}, ipr::Depth::F32, 4);
        for (int y = 0; y < 120; ++y)
            for (int x = 0; x < 180; ++x)
                image.linearRgba.mutableRow<ipr::Vec4f>(y)[x] = ipr::Vec4f(float(x) / 180.f, 0.5f * float(y) / 120.f, (x / 8 + y / 8) % 2 ? 0.4f : 0.1f, 1.f);
        image.colorSpace = ColorPipeline::workingColorSpace();
        return image;
    }();
    RenderChain::preview(photo, document->settings, true, 4.0);
    RenderChain::cropped(RenderChain::workingImage(photo, document->settings), document->settings.geometry);
    RawSelection::fromSaved(document->raw);
    EditHistory history = document->history;
    for (int step = -1; step <= history.size(); ++step) {
        history.changes(step);
        if (const auto recipe = history.moveTo(step)) {
            EditRecipe::Settings settings;
            EditRecipe::RawDevelopment raw;
            RecipeCodec::decodeRecipe(*recipe, settings, raw);
        }
    }
}

// Of the photo a sidecar was saved for, in both of its forms.
qint64 photoSize(const QByteArray &sidecar)
{
    QDataStream stream(sidecar);
    quint32 magic = 0;
    quint16 version = 0;
    qint64 size = 0;
    stream >> magic >> version >> size;
    if (version >= 1 && version <= 9 && size > 0 && size < 200'000'000)
        return size;
    QCborValue value = QCborValue::fromCbor(sidecar);
    if (value.isTag()) value = value.taggedValue();
    return value.toMap().value(QStringLiteral("ipr")).toMap().value(QStringLiteral("photo")).toMap().value(QStringLiteral("size")).toInteger(0);
}

void readJson(const QString &path)
{
    const QByteArray json = contents(path);
    QString reason;
    if (const auto report = NoiseReport::parse(json, &reason)) NoiseReport::contribution(*report);
    LensfunDatabase::parse(json);
    NoiseLaw::loadCatalog(path, &reason);
    RawNormalization::Context context;
    context.cameraMake = Make;
    context.cameraModel = Model;
    context.iso = 100;
    RawNormalization::resolve(path, context, &reason);
}

void readRaw(const QString &path)
{
    QString error;
    RawDecoder::readSensor(path, &error);
    RawDecoder::Options options;
    options.useNormalizationEnvironment = false;
    ImageMetadata metadata;
    RawDecoder::decode(path, options, &metadata, &error);
}

struct Kind
{
    std::string name;
    QString suffix;
    std::function<void(const QString &)> read;
    QList<QByteArray> samples;
    int rounds = 0;
    std::function<QByteArray(const QByteArray &, Random &)> damage = [](const QByteArray &sample, Random &random) { return damaged(sample, random); };
};

const std::map<QString, std::function<void(const QString &)>> &readers()
{
    static const std::map<QString, std::function<void(const QString &)>> all{
        {QStringLiteral("dcp"), readDcp}, {QStringLiteral("lcp"), readLens}, {QStringLiteral("lensfun"), readLens}, {QStringLiteral("ipr"), readSidecar},
        {QStringLiteral("json"), readJson}, {QStringLiteral("dng"), readDng}, {QStringLiteral("tif"), readImage}, {QStringLiteral("png"), readImage},
        {QStringLiteral("jpg"), readImage}, {QStringLiteral("cr2"), readRaw}, {QStringLiteral("cr3"), readRaw}};
    return all;
}

const QByteArray AdobeLens =
    "<x:xmpmeta xmlns:x=\"adobe:ns:meta/\"><rdf:RDF xmlns:rdf=\"http://www.w3.org/1999/02/22-rdf-syntax-ns#\"><rdf:Description "
    "xmlns:stCamera=\"http://ns.adobe.com/photoshop/1.0/camera-profile\"><rdf:Seq>"
    "<rdf:li><rdf:Description stCamera:Lens=\"EF50mm f/1.8 STM\" stCamera:FocalLength=\"50\" stCamera:FocusDistance=\"1.2\" stCamera:ApertureValue=\"2\">"
    "<stCamera:PerspectiveModel><rdf:Description stCamera:ScaleFactor=\"0.99\" stCamera:FocalLengthX=\"1.4\" stCamera:ImageXCenter=\"0.5\" stCamera:ImageYCenter=\"0.49\" "
    "stCamera:RadialDistortParam1=\"-0.05\" stCamera:RadialDistortParam2=\"0.2\" stCamera:RadialDistortParam3=\"-0.3\" stCamera:TangentialDistortParam1=\"0.0001\">"
    "<stCamera:ChromaticRedGreenModel stCamera:RadialDistortParam1=\"0.001\"/><stCamera:ChromaticBlueGreenModel stCamera:RadialDistortParam1=\"-0.001\"/>"
    "<stCamera:VignetteModel stCamera:VignetteModelParam1=\"-0.6\" stCamera:VignetteModelParam2=\"0.3\" stCamera:VignetteModelParam3=\"-0.1\"/>"
    "</rdf:Description></stCamera:PerspectiveModel></rdf:Description></rdf:li>"
    "<rdf:li><rdf:Description stCamera:Lens=\"EF50mm f/1.8 STM\" stCamera:FocalLength=\"50\" stCamera:FocusDistance=\"100\" stCamera:ApertureValue=\"6\">"
    "<stCamera:PerspectiveModel stCamera:RadialDistortParam1=\"-0.04\"/></rdf:Description></rdf:li>"
    "</rdf:Seq></rdf:Description></rdf:RDF></x:xmpmeta>";

// The Lensfun entries of one camera and one lens, as the profile file IPR writes of them.
QByteArray lensfunProfile(const QByteArray &fixture)
{
    const QByteArray xml = QJsonDocument::fromJson(fixture).object().value(QStringLiteral("xml")).toString().toUtf8();
    const auto element = [&](const QByteArray &tag, const QByteArray &model) {
        const qsizetype name = xml.indexOf("<model>" + model + "</model>"), start = xml.lastIndexOf('<' + tag + '>', name), end = xml.indexOf("</" + tag + '>', name);
        return name < 0 || start < 0 || end < 0 ? QByteArray() : xml.mid(start, end + tag.size() + 3 - start);
    };
    const QByteArray camera = element("camera", "Canon EOS 60D"), lens = element("lens", "Canon EF 50mm f/1.8 STM");
    if (camera.isEmpty() || lens.isEmpty()) return {};
    return "<lensdatabase version=\"2\"><mount><name>Canon EF-S</name><compat>Canon EF</compat></mount>" + camera + lens + "</lensdatabase>";
}

} // namespace

int main(int argc, char **argv)
{
    QGuiApplication app(argc, argv);
    QCoreApplication::setOrganizationName(QStringLiteral("IPR-tests"));
    QCoreApplication::setApplicationName(QStringLiteral("damaged-files-%1").arg(QCoreApplication::applicationPid()));
    QStandardPaths::setTestModeEnabled(true);
    qInstallMessageHandler([](QtMsgType, const QMessageLogContext &, const QString &) {});   // refusals by the thousand
    const QStringList arguments = app.arguments();
    if (arguments.size() < 3) return 2;
    const int rounds = std::max(1, arguments.value(3, QStringLiteral("150")).toInt());
    QTemporaryDir folder;

    std::vector<Kind> kinds;
    if (const QString real = arguments.value(4); !real.isEmpty()) {
        std::map<QString, Kind> bySuffix;
        for (QDirIterator files(real, QDir::Files, QDirIterator::Subdirectories); files.hasNext();) {
            const QString path = files.next(), suffix = QFileInfo(path).suffix().toLower();
            const auto reader = readers().find(suffix);
            if (reader == readers().end()) continue;
            Kind &kind = bySuffix[suffix];
            kind = {("real " + suffix).toStdString(), suffix, reader->second, kind.samples, suffix.startsWith(QLatin1String("cr")) ? std::max(1, rounds / 20) : rounds};
            kind.samples.append(contents(path));
        }
        if (const auto sidecars = bySuffix.find(QStringLiteral("ipr")); sidecars != bySuffix.end()) {
            Kind recipes = sidecars->second;
            recipes.name = "real recipes";
            recipes.damage = woundedRecipe;
            kinds.push_back(std::move(recipes));
        }
        for (auto &[suffix, kind] : bySuffix) kinds.push_back(std::move(kind));
    } else {
        Kind dcp{"dcp", QStringLiteral("dcp"), readDcp, {}, rounds};
        for (const QFileInfo &file : QDir(arguments[1]).entryInfoList({QStringLiteral("Canon EOS 60D IPR *.dcp")}, QDir::Files)) dcp.samples.append(contents(file.filePath()));
        kinds.push_back(std::move(dcp));
        kinds.push_back({"lcp", QStringLiteral("lcp"), readLens, {AdobeLens}, rounds});
        kinds.push_back({"lensfun", QStringLiteral("lensfun"), readLens, {lensfunProfile(contents(arguments[2]))}, rounds});

        CameraDng::Content content;
        content.cameraRgb = patch(96, 64);
        content.cameraMake = Make;
        content.cameraModel = Model;
        content.lensModel = Lens;
        content.iso = 100;
        content.focalLengthMm = 50;
        content.colorMatrix = {0.67, -0.1, -0.09, -0.44, 1.24, 0.22, -0.09, 0.21, 0.6};
        content.provenance = QStringLiteral("test");
        const QString dng = folder.filePath(QStringLiteral("sample.dng"));
        kinds.push_back({"dng", QStringLiteral("dng"), readDng, {CameraDng::write(content, dng) ? contents(dng) : QByteArray()}, rounds});

        ColorPipeline::WorkingImage rendered;
        rendered.linearRgba = ipr::Image::create({96, 64}, ipr::Depth::F32, 4);
        ipr::fill(rendered.linearRgba, {0.2, 0.4, 0.1, 1.0});
        rendered.colorSpace = ColorPipeline::workingColorSpace();
        for (const QString &format : {QStringLiteral("TIFF"), QStringLiteral("PNG"), QStringLiteral("JPEG")}) {
            const ImageExporter::Result written = ImageExporter::write(rendered, folder.filePath(QStringLiteral("sample.") + ImageExporter::suffix(format)), format, 92);
            const QString suffix = format == QLatin1String("TIFF") ? QStringLiteral("tif") : format == QLatin1String("PNG") ? QStringLiteral("png") : QStringLiteral("jpg");
            kinds.push_back({format.toStdString(), suffix, readImage, {written.success ? contents(written.path) : QByteArray()}, rounds});
        }

        // Something of every panel, so that every reader and every stage of the rendering is reached.
        Sidecar::Document document;
        document.settings.temperature = 4800;
        document.settings.brightness = 0.4f;
        document.settings.contrast = 20;
        document.settings.highlights = -40;
        document.settings.shadows = 35;
        document.settings.saturation = 15;
        document.settings.vibrance = 20;
        document.settings.texture = 15;
        document.settings.clarity = 20;
        document.settings.dehaze = 10;
        document.settings.grain = 12;
        document.settings.denoiseLuminance = 20;
        document.settings.denoiseChrominance = 20;
        document.settings.sharpeningAmount = 40;
        document.settings.mixerHue[2] = 12;
        document.settings.geometry.rotation = 2.0f;
        for (const auto kind : {LocalAdjustments::Kind::Linear, LocalAdjustments::Kind::Radial, LocalAdjustments::Kind::Trapezoid}) {
            LocalAdjustments::Mask mask;
            LocalAdjustments::Shape shape;
            shape.kind = kind;
            mask.shapes.push_back(shape);
            document.settings.localMasks.push_back(mask);
        }
        EditRecipe::Settings other;
        document.history.reset(RecipeCodec::encodeRecipe(other, document.raw));
        document.history.record(RecipeCodec::encodeRecipe(document.settings, document.raw));
        document.history.addSnapshot(QStringLiteral("snapshot"), 1);
        const QString photo = folder.filePath(QStringLiteral("photo.cr3"));
        write(photo, "photo");
        const QByteArray sidecar = Sidecar::write(photo, document) ? contents(Sidecar::path(photo)) : QByteArray();
        kinds.push_back({"ipr", QStringLiteral("ipr"), readSidecar, {sidecar}, rounds});
        kinds.push_back({"recipes", QStringLiteral("ipr"), readSidecar, {sidecar}, rounds, woundedRecipe});
        Kind json{"json", QStringLiteral("json"), readJson, {}, rounds};
        for (const char *name : {":/config/noise-laws.json", ":/config/raw-normalization.json", ":/config/lensfun-database.json"}) json.samples.append(contents(QString::fromLatin1(name)));
        kinds.push_back(std::move(json));
    }

    for (const Kind &kind : kinds) {
        if (kind.samples.isEmpty() || std::any_of(kind.samples.begin(), kind.samples.end(), [](const QByteArray &sample) { return sample.size() < 16; })) {
            std::cerr << "FAILED: no sample of " << kind.name << '\n';
            return 1;
        }
        QElapsedTimer timer;
        timer.start();
        qint64 slowest = 0;
        for (int round = 0; round < kind.rounds; ++round) {
            Random random(std::uint32_t(round) * 2654435761u + 17u);
            const QByteArray &sample = kind.samples[below(random, kind.samples.size())];
            // Another name each time: the profiles are remembered by theirs.
            const QString path = folder.filePath(QStringLiteral("case-%1.%2").arg(round).arg(kind.suffix == QLatin1String("ipr") ? QStringLiteral("cr3.ipr") : kind.suffix));
            write(path, round == 0 ? sample : kind.damage(sample, random));
            if (kind.suffix == QLatin1String("ipr")) {
                // Beside a photo of the size it was saved for, without which it is not even read.
                QFile photo(path.chopped(4));
                if (photo.open(QIODevice::WriteOnly)) photo.resize(std::clamp<qint64>(photoSize(sample), 0, 200'000'000));
            }
            // What was being read is told before the crash it may cause.
            std::fprintf(stderr, "\r%s %d", kind.name.c_str(), round);
            QElapsedTimer one;
            one.start();
            kind.read(path);
            slowest = std::max(slowest, one.elapsed());
            if (one.elapsed() > SlowMs) {
                std::cout << kind.name << ", round " << round << ": " << one.elapsed() << " ms" << std::endl;
                if (const QString keep = qEnvironmentVariable("IPR_KEEP_SLOW"); !keep.isEmpty())
                    QFile::copy(path, QDir(keep).filePath(QFileInfo(path).fileName()));
            }
            QFile::remove(path);
            if (kind.suffix == QLatin1String("ipr")) QFile::remove(path.chopped(4));
        }
        std::fprintf(stderr, "\r");
        if (kind.suffix == QLatin1String("ipr") && sidecarsRead == 0) {
            std::cerr << "FAILED: no sidecar was read" << std::endl;
            return 1;
        }
        if (kind.suffix == QLatin1String("ipr")) std::cout << sidecarsRead << " sidecars still read, ";
        std::cout << kind.name << ": " << kind.rounds << " files, " << timer.elapsed() << " ms, the slowest " << slowest << " ms" << std::endl;
    }
    QDir(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)).removeRecursively();
    std::cout << "damaged files: OK\n";
    return 0;
}
