#include "Retouch.h"
#include "Geometry.h"
#include "Filters.h"
#include "Pixels.h"
#include "RawDecoder.h"
#include "RenderChain.h"
#include "Resize.h"
#include "SystemMemory.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDateTime>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>

#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <stdexcept>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <psapi.h>
#endif

namespace {
constexpr double pi = 3.14159265358979323846;
const ipr::Size fullSize(4096, 2048), previewSize(2048, 1024);

QString hashOf(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) return {};
    QCryptographicHash hash(QCryptographicHash::Sha256);
    return hash.addData(&file) ? QString::fromLatin1(hash.result().toHex()) : QString();
}

// The vNNN of the evidence file name.
QString versionOf(const QString &path)
{
    for (const QString &part : QFileInfo(path).baseName().split(QLatin1Char('-')))
        if (part.size() == 4 && part.startsWith(QLatin1Char('v')))
            return part;
    return {};
}

QString gitOutput(const QStringList &arguments)
{
    QProcess process;
    process.start(QStringLiteral("git"), arguments);
    if (!process.waitForStarted(2000)) return {};
    if (!process.waitForFinished(5000)) {
        process.kill(); process.waitForFinished(2000); return {};
    }
    return QString::fromUtf8(process.readAllStandardOutput()).trimmed();
}

QJsonValue peakMemory()
{
#ifdef Q_OS_WIN
    PROCESS_MEMORY_COUNTERS counters{};
    if (GetProcessMemoryInfo(GetCurrentProcess(), &counters, sizeof(counters)))
        return double(counters.PeakWorkingSetSize);
#endif
    return QJsonValue::Null;
}

// A deterministic signal at pixel centres; the preview is reduced from it,
// rather than independently generating a different texture at each size.
ipr::Image scene(bool textured)
{
    auto image = ipr::Image::create(fullSize, ipr::Depth::F32, 3);
    for (int y=0; y<fullSize.height; ++y) {
        auto *row = image.mutableRow<ipr::Vec3f>(y);
        for (int x=0; x<fullSize.width; ++x) {
            const double u=(x+.5)/fullSize.width, v=(y+.5)/fullSize.height;
            const float detail = textured ? float(.035*std::sin(2*pi*117*u)*std::cos(2*pi*53*v)) : 0;
            const float level=float(.24+.12*u+.08*v)+detail;
            row[x]={level*.9f,level,level*.8f};
            if (std::abs(u-.32)<.009 && std::abs(v-.43)<.014) row[x]={.9f,.8f,.75f};
        }
    }
    return image;
}

Retouch::Operation operation(Retouch::Kind kind, const Geometry::Settings &frame)
{
    Retouch::Operation result; result.kind=kind; result.frame=frame;
    const auto target=Geometry::toCanvas(frame,fullSize,{.32,.43});
    const auto source=Geometry::toCanvas(frame,fullSize,{.72,.63});
    if (!target || !source) throw std::runtime_error("Invalid fixture landmarks");
    LocalAdjustments::BrushStroke stroke;
    stroke.points.push_back({float(target->x),float(target->y)});
    stroke.size=.035f; stroke.feather=.3f;
    result.strokes.push_back(stroke);
    result.source={float(source->x-target->x),float(source->y-target->y)};
    return result;
}

struct Metrics {
    std::array<double,3> total{}, baseline{}, response{};
    double outside = 0;
    qint64 selected=0, unselected=0;
};

Metrics compare(const ipr::Image &preview, const ipr::Image &previewInput,
                const ipr::Image &full, const ipr::Image &fullInput, const ipr::Image &zone)
{
    const auto reduced = ipr::resized(full, preview.size(), ipr::Interpolation::Area);
    const auto reducedInput = ipr::resized(fullInput, preview.size(), ipr::Interpolation::Area);
    Metrics result;
    for (int y=0; y<preview.height(); ++y) {
        const auto *a=preview.row<ipr::Vec3f>(y), *b=reduced.row<ipr::Vec3f>(y);
        const auto *ai=previewInput.row<ipr::Vec3f>(y), *bi=reducedInput.row<ipr::Vec3f>(y);
        const auto *weights=zone.row<float>(y);
        for (int x=0; x<preview.width(); ++x) {
            if (weights[x]>.1f) {
                ++result.selected;
                for (int c=0; c<3; ++c) {
                    result.total[size_t(c)] += std::abs(a[x][c]-b[x][c]);
                    result.baseline[size_t(c)] += std::abs(ai[x][c]-bi[x][c]);
                    result.response[size_t(c)] += std::abs((a[x][c]-ai[x][c])-(b[x][c]-bi[x][c]));
                }
            }
            if (weights[x]==0) {
                ++result.unselected;
                for (int c=0; c<3; ++c)
                    result.outside=std::max(result.outside,double(std::abs(a[x][c]-ai[x][c])));
            }
        }
    }
    return result;
}

QJsonArray mean(const std::array<double,3> &sum, qint64 count)
{
    QJsonArray result;
    for (double value:sum) result.append(count ? QJsonValue(value/double(count)) : QJsonValue(QJsonValue::Null));
    return result;
}

// --- Removals on real photos: the preview's zone against the export's, reduced to its size ---

ipr::Image rgbOf(const ipr::Image &rgba)
{
    ipr::Image rgb = ipr::Image::create(rgba.size(), ipr::Depth::F32, 3);
    for (int y = 0; y < rgb.height(); ++y) {
        const float *in = rgba.row<float>(y);
        auto *out = rgb.mutableRow<ipr::Vec3f>(y);
        for (int x = 0; x < rgb.width(); ++x)
            out[x] = {in[4 * x], in[4 * x + 1], in[4 * x + 2]};
    }
    return rgb;
}

double displayLevel(float linear)
{
    const double v = std::clamp(double(linear), 0.0, 1.0);
    return 255.0 * (v <= 0.0031308 ? 12.92 * v : 1.055 * std::pow(v, 1.0 / 2.4) - 0.055);
}

// Mean difference in display levels over the zone, and 95th percentile of the pixels.
QJsonObject levelGap(const ipr::Image &a, const ipr::Image &b, const ipr::Image &zone)
{
    std::vector<double> gaps;
    double sum = 0.0;
    for (int y = 0; y < a.height(); ++y) {
        const auto *left = a.row<ipr::Vec3f>(y), *right = b.row<ipr::Vec3f>(y);
        const float *weight = zone.row<float>(y);
        for (int x = 0; x < a.width(); ++x) {
            if (weight[x] <= 0.5f) continue;
            double gap = 0.0;
            for (int c = 0; c < 3; ++c) gap += std::abs(displayLevel(left[x][c]) - displayLevel(right[x][c])) / 3.0;
            gaps.push_back(gap);
            sum += gap;
        }
    }
    if (gaps.empty()) return {{"pixels", 0}};
    const auto p95 = gaps.begin() + std::ptrdiff_t(0.95 * double(gaps.size() - 1));
    std::nth_element(gaps.begin(), p95, gaps.end());
    return {{"pixels", double(gaps.size())}, {"mean_levels", sum / double(gaps.size())}, {"p95_levels", *p95}};
}

// Root mean square of what a blur of 1.5 pixels removes, luminance, display levels: the fine detail.
double fineDetail(const ipr::Image &rgb, const ipr::Image &zone, bool inside)
{
    ipr::Image luminance = ipr::Image::create(rgb.size(), ipr::Depth::F32, 1);
    for (int y = 0; y < rgb.height(); ++y) {
        const auto *in = rgb.row<ipr::Vec3f>(y);
        float *out = luminance.mutableRow<float>(y);
        for (int x = 0; x < rgb.width(); ++x)
            out[x] = float(displayLevel(0.2627f * in[x][0] + 0.6780f * in[x][1] + 0.0593f * in[x][2]));
    }
    const ipr::Image blurred = ipr::gaussianBlurred(luminance, 1.5, ipr::BlurBorder::LastPixel);
    double sum = 0.0;
    qint64 count = 0;
    for (int y = 0; y < rgb.height(); ++y) {
        const float *value = luminance.row<float>(y), *slow = blurred.row<float>(y), *weight = zone.row<float>(y);
        for (int x = 0; x < rgb.width(); ++x) {
            if (inside ? weight[x] <= 0.5f : weight[x] > 0.0f) continue;
            sum += double(value[x] - slow[x]) * double(value[x] - slow[x]);
            ++count;
        }
    }
    return count ? std::sqrt(sum / double(count)) : 0.0;
}

ipr::Recti around(const ipr::Image &zone, int margin)
{
    int left = zone.width(), top = zone.height(), right = -1, bottom = -1;
    for (int y = 0; y < zone.height(); ++y)
        for (int x = 0; x < zone.width(); ++x)
            if (zone.row<float>(y)[x] > 0.0f) {
                left = std::min(left, x); right = std::max(right, x);
                top = std::min(top, y); bottom = y;
            }
    return ipr::Recti(left - margin, top - margin, right - left + 1 + 2 * margin, bottom - top + 1 + 2 * margin) &
           ipr::Recti(0, 0, zone.width(), zone.height());
}

int photos(const QStringList &files, const QString &output)
{
    QJsonArray records;
    for (const QString &file : files) {
        const auto master = RawDecoder::decode(file);
        if (master.isNull()) { std::cerr << "Cannot decode " << file.toStdString() << '\n'; return 1; }
        const auto proxy = RenderChain::editProxy(master);
        const ipr::Image full = rgbOf(master.linearRgba), reduced = rgbOf(proxy.linearRgba);
        for (const float radius : {0.004f, 0.015f, 0.04f}) {   // of the long side: a dust spot, an object, a large zone
            for (int place = 0; place < 8; ++place) {
                Retouch::Operation operation;
                LocalAdjustments::BrushStroke stroke;
                stroke.size = radius;
                stroke.feather = 0.2f;
                const float x = 0.14f + 0.24f * float(place % 4), y = place < 4 ? 0.3f : 0.7f;
                stroke.points = {{x - radius / 2, y}, {x + radius / 2, y + radius / 3}};
                operation.strokes.push_back(stroke);
                ipr::Image preview = reduced.clone(), exported = full.clone();
                QElapsedTimer timer;
                timer.start();
                const int smallFailures = Retouch::apply(preview, {operation});
                const double smallMs = double(timer.nsecsElapsed()) / 1e6;
                timer.restart();
                const int fullFailures = Retouch::apply(exported, {operation});
                const double fullMs = double(timer.nsecsElapsed()) / 1e6;
                const ipr::Image zone = Retouch::coverage(operation, reduced.size());
                const ipr::Image fullZone = Retouch::coverage(operation, full.size());
                const ipr::Recti window = around(fullZone, 64);
                QJsonObject record{{"photo", QFileInfo(file).fileName()}, {"radius_long_side", double(radius)}, {"place", place},
                                   {"preview_not_done", smallFailures}, {"export_not_done", fullFailures},
                                   {"preview_apply_ms", smallMs}, {"export_apply_ms", fullMs},
                                   {"gap", levelGap(preview, ipr::resized(exported, preview.size(), ipr::Interpolation::Area), zone)},
                                   {"export_fine_detail", fineDetail(exported.copy(window), fullZone.copy(window), true)},
                                   {"surrounding_fine_detail", fineDetail(full.copy(window), fullZone.copy(window), false)}};
                records.append(record);
            }
        }
        std::cout << QFileInfo(file).fileName().toStdString() << std::endl;
    }
    const QJsonObject proof{{"schema_version", 1}, {"data_version", versionOf(output)}, {"campaign", "retouch-preview-export-photos"},
        {"created_utc", QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs)},
        {"candidate_commit", gitOutput({"rev-parse", "HEAD"})}, {"candidate_dirty", !gitOutput({"status", "--porcelain"}).isEmpty()},
        {"method", "Removal of 8 places by 3 brush radii per photo, neutral RAW development. The zone of the 2048-pixel preview against "
                   "the whole-resolution one reduced by area to the same size, mean over RGB of the sRGB-encoded absolute difference "
                   "(coverage > 0.5). Fine detail: RMS of what a Gaussian blur of 1.5 pixels removes, at whole resolution."},
        {"records", records}};
    QFile out(output);
    const auto bytes = QJsonDocument(proof).toJson(QJsonDocument::Indented);
    return out.open(QIODevice::NewOnly | QIODevice::WriteOnly) && out.write(bytes) == bytes.size() ? 0 : 1;
}

int sparseEdge(const QString &output)
{
    const ipr::Size size(6144, 1536), preview(2048, 512);
    auto image = ipr::Image::create(size, ipr::Depth::F32, 3);
    auto mask = ipr::Image::zeros(size, ipr::Depth::U8, 1);
    constexpr int thinX = 6087, thinY = 705;
    for (int y = 0; y < size.height; ++y) {
        auto *row = image.mutableRow<ipr::Vec3f>(y);
        for (int x = 0; x < size.width; ++x)
            row[x] = {.18f, .20f, .22f};
    }
    // Both components are in one object mask. Sampling the 3x reduction at
    // pixel centres misses the one-pixel component's horizontal phase.
    for (int y = 730; y < 794; ++y) {
        auto *row = image.mutableRow<ipr::Vec3f>(y);
        auto *selected = mask.mutableRow<std::uint8_t>(y);
        for (int x = 3000; x < 3064; ++x) {
            row[x] = {.9f, .8f, .7f};
            selected[x] = 255;
        }
    }
    image.mutableRow<ipr::Vec3f>(thinY)[thinX] = {.9f, .8f, .7f};
    mask.mutableRow<std::uint8_t>(thinY)[thinX] = 255;
    Retouch::Operation operation;
    operation.objectPixels = std::make_shared<const ipr::Image>(mask.share());
    operation.objectMargin = 0.0f;
    const auto fullZone = Retouch::coverage(operation, size);
    const auto previewZone = Retouch::coverage(operation, preview);
    const auto before = image.row<ipr::Vec3f>(thinY)[thinX];
    const int failures = Retouch::apply(image, {operation});
    const auto after = image.row<ipr::Vec3f>(thinY)[thinX];
    const double centralChange = .9 - double(image.row<ipr::Vec3f>(750)[3030][0]);
    const QJsonObject proof{{"schema_version", 1}, {"data_version", versionOf(output)},
        {"campaign", "retouch-sparse-edge"}, {"candidate_commit", gitOutput({"rev-parse", "HEAD"})},
        {"tool_sha256", hashOf(QCoreApplication::applicationFilePath())},
        {"created_utc", QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs)},
        {"source_px", QJsonArray{size.width, size.height}}, {"preview_px", QJsonArray{preview.width, preview.height}},
        {"thin_xy", QJsonArray{thinX, thinY}}, {"full_coverage_thin", fullZone.row<float>(thinY)[thinX]},
        {"preview_area_around_thin", previewZone.row<float>(thinY / 3)[thinX / 3]},
        {"thin_before_red", before[0]}, {"thin_after_red", after[0]},
        {"main_component_red_change", centralChange}, {"reported_failures", failures}};
    QFile file(output);
    const auto bytes = QJsonDocument(proof).toJson(QJsonDocument::Indented);
    return file.open(QIODevice::WriteOnly | QIODevice::NewOnly) && file.write(bytes) == bytes.size() ? 0 : 1;
}
} // namespace

int main(int argc, char **argv)
{
    QCoreApplication app(argc,argv);
    if (argc == 3 && app.arguments()[1] == QStringLiteral("sparse-edge"))
        return sparseEdge(app.arguments()[2]);
    if (argc > 3 && app.arguments()[1] == QStringLiteral("photos")) {
        try { return photos(app.arguments().mid(3), app.arguments()[2]); }
        catch (const std::exception &error) { std::cerr << error.what() << '\n'; return 1; }
    }
    if (argc!=2) { std::cerr << "Usage: iprRetouchGeometryAudit OUTPUT.json | photos OUTPUT.json RAW... | sparse-edge OUTPUT.json\n"; return 2; }
    const QString output=QString::fromLocal8Bit(argv[1]);
    if (QFile::exists(output)) { std::cerr << "Evidence already exists\n"; return 2; }
    try {
        const auto memory = SystemMemory::read();
        if (memory.valid && memory.availableBytes < quint64(1536)*1024*1024)
            throw std::runtime_error("Insufficient available RAM for the bounded synthetic audit");
        QElapsedTimer wall; wall.start();
        QJsonArray records;
        bool passed=true;
        for (bool textured : {false,true}) {
            const auto high=scene(textured);
            const auto low=ipr::resized(high,previewSize,ipr::Interpolation::Area);
            for (int mode=0; mode<5; ++mode) {
                Geometry::Settings geometry;
                if (mode==1) geometry.rotation=13;
                if (mode==2) geometry.flipHorizontal=true;
                if (mode==3) geometry.quarterTurns=1;
                if (mode==4) { geometry.vertical=20; geometry.horizontal=-12; }
                const auto largeInput=Geometry::warpRgb(high.share(),geometry,Geometry::Quality::Export);
                const auto smallInput=Geometry::warpRgb(low.share(),geometry,Geometry::Quality::Preview);
                for (int frameAngle : {0,17}) {
                    Geometry::Settings frame; frame.rotation=float(frameAngle);
                    for (auto kind : {Retouch::Kind::Remove,Retouch::Kind::Heal,Retouch::Kind::Clone}) {
                        const auto op=operation(kind,frame);
                        auto large=largeInput.clone(), previewResult=smallInput.clone();
                        QElapsedTimer timer; timer.start();
                        const int largeFailures=Retouch::applyOnCanvas(large,{op},geometry,fullSize);
                        const double largeMs=double(timer.nsecsElapsed())/1e6;
                        timer.restart();
                        const int smallFailures=Retouch::applyOnCanvas(previewResult,{op},geometry,previewSize);
                        const double smallMs=double(timer.nsecsElapsed())/1e6;
                        const auto weights=Retouch::canvasCoverage(op,geometry,previewSize);
                        const auto metrics=compare(previewResult,smallInput,large,largeInput,weights);
                        const bool invariant = largeFailures==0 && smallFailures==0 && metrics.selected>0 && metrics.outside==0;
                        passed &= invariant;
                        records.append(QJsonObject{{"scene",textured ? "texture" : "smooth"},{"geometry_mode",mode},
                            {"creation_rotation_deg",frameAngle},{"kind",Retouch::kindName(kind)},
                            {"preview_not_done",smallFailures},{"full_not_done",largeFailures},
                            {"preview_apply_ms",smallMs},{"full_apply_ms",largeMs},
                            {"selected_pixels",double(metrics.selected)},{"outside_pixels",double(metrics.unselected)},
                            {"roi_total_mae_rgb",mean(metrics.total,metrics.selected)},
                            {"roi_baseline_mae_rgb",mean(metrics.baseline,metrics.selected)},
                            {"roi_response_mae_rgb",mean(metrics.response,metrics.selected)},
                            {"outside_preview_max_change",metrics.outside},{"invariants_passed",invariant}});
                        std::cout << records.size() << "/60 " << Retouch::kindName(kind).toStdString() << std::endl;
                    }
                }
            }
        }
        const QJsonObject proof{{"schema_version",1},{"data_version",versionOf(output)},
            {"campaign","retouch-preview-export-geometry"},{"created_utc",QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs)},
            {"candidate_commit",gitOutput({"rev-parse","HEAD"})},{"candidate_dirty",!gitOutput({"status","--porcelain"}).isEmpty()},
            {"tool_sha256",hashOf(app.applicationFilePath())},{"probe_source_sha256",hashOf(QString::fromUtf8(__FILE__))},
            {"source_px",QJsonArray{4096,2048}},{"preview_px",QJsonArray{2048,1024}},
            {"units","F32 linear RGB; absolute differences per channel, not encoded display levels"},
            {"method","Area-reduced input; preview geometry cubic, full geometry Lanczos. Total, no-retouch baseline, and correction-delta MAE in identical ROI (coverage > 0.1). Timings isolate applyOnCanvas, exclude geometry preparation, decode, display and IO. Sequential cases, single timing per case, no benchmark acceptance threshold."},
            {"geometry_modes",QJsonArray{"identity","rotation13","horizontal_mirror","quarter_turn","vertical20_horizontal-12"}},
            {"fixture",QJsonObject{{"target",QJsonArray{.32,.43}},{"source",QJsonArray{.72,.63}},{"brush_radius_long_side",.035},{"feather",.3},
                {"texture_formula","level=.24+.12*u+.08*v+.035*sin(2*pi*117*u)*cos(2*pi*53*v); RGB=level*(.9,1,.8)"}}},
            {"initial_available_memory_bytes",memory.valid ? QJsonValue(double(memory.availableBytes)) : QJsonValue(QJsonValue::Null)},
            {"invariants_passed",passed},{"elapsed_ms",double(wall.elapsed())},{"peak_process_working_set_bytes",peakMemory()},
            {"limitations",QJsonArray{"Synthetic scenes, no real RAW/DCP or complete UI measurements", "Preview/export MAE is descriptive, no post-hoc parity gate", "No ground truth for semantic reconstruction", "Memory is process peak including allocator retention, not per-case live allocations"}},
            {"records",records}};
        QFile file(output);
        if (!file.open(QIODevice::NewOnly|QIODevice::WriteOnly)) throw std::runtime_error("Cannot create evidence");
        const auto bytes=QJsonDocument(proof).toJson(QJsonDocument::Indented);
        if (file.write(bytes)!=bytes.size()) throw std::runtime_error("Incomplete evidence write");
        std::cout << "invariants " << (passed ? "passed" : "failed") << std::endl;
        return passed ? 0 : 3;
    } catch (const std::exception &error) { std::cerr << error.what() << '\n'; return 1; }
}
