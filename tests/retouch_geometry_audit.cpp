#include "Retouch.h"
#include "Geometry.h"
#include "Pixels.h"
#include "Resize.h"
#include "SystemMemory.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDateTime>
#include <QElapsedTimer>
#include <QFile>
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
} // namespace

int main(int argc, char **argv)
{
    QCoreApplication app(argc,argv);
    if (argc!=2) { std::cerr << "Usage: iprRetouchGeometryAudit OUTPUT.json\n"; return 2; }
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
        const QJsonObject proof{{"schema_version",1},{"data_version","v001"},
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
