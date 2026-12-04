#include "StackJob.h"

#include "FrameSpool.h"

#include "Resize.h"
#include "Pixels.h"

#include <QCoreApplication>
#include <QDir>
#include <QStorageInfo>
#include <QTemporaryDir>

#include <algorithm>
#include <cmath>
#include <memory>

namespace StackJob {
namespace {

constexpr int proxyDivisor = 16;          // of the reference's side, to compare the levels of a frame
constexpr float darkestForGain = 0.005f;  // of white: below it, the noise decides the ratio
constexpr float brightestForGain = 0.9f;  // of white: above it, clipping does
constexpr double largestGainGap = 0.25;   // a frame further from the reference is another exposure
constexpr int minimumBandRows = 16;
constexpr double subjectMargin = 0.15;    // around what the matches span, of its size

// What a small subject needs around what the matches span.
ipr::Recti subjectArea(const ipr::Rectd &inliers, const ipr::Size &size)
{
    const double marginX = subjectMargin * inliers.width + 32.0, marginY = subjectMargin * inliers.height + 32.0;
    const ipr::Recti area(int(inliers.x - marginX), int(inliers.y - marginY),
                        int(inliers.width + 2.0 * marginX), int(inliers.height + 2.0 * marginY));
    return area & ipr::Recti(0, 0, size.width, size.height);
}

// The pixels of a frame that the subject's area can reach, kept as decoded.
StackTurbulence::View subjectView(const ipr::Image &frame, const ipr::Recti &subject, const ipr::Matrix33d &referenceToFrame, int reach)
{
    ipr::Point2d lowest(frame.width(), frame.height()), highest(0, 0);
    for (const ipr::Point2i corner : {subject.tl(), ipr::Point2i(subject.x + subject.width, subject.y),
                                   ipr::Point2i(subject.x, subject.y + subject.height), subject.br()}) {
        const ipr::Vec3d mapped = referenceToFrame * ipr::Vec3d(corner.x, corner.y, 1.0);
        const ipr::Point2d place(mapped[0] / mapped[2], mapped[1] / mapped[2]);
        lowest = {std::min(lowest.x, place.x), std::min(lowest.y, place.y)};
        highest = {std::max(highest.x, place.x), std::max(highest.y, place.y)};
    }
    const ipr::Recti wanted(int(lowest.x) - reach, int(lowest.y) - reach,
                          int(highest.x - lowest.x) + 2 * reach + 1, int(highest.y - lowest.y) + 2 * reach + 1);
    const ipr::Recti area = wanted & ipr::Recti(0, 0, frame.width(), frame.height());
    StackTurbulence::View view;
    view.origin = area.tl();
    view.referenceToFrame = referenceToFrame;
    if (!area.empty())
        view.pixels = frame.copy(area);
    return view;
}

ipr::Image proxyOf(const ipr::Image &image)
{
    return ipr::resized(image, ipr::Size(std::max(1, image.width() / proxyDivisor), std::max(1, image.height() / proxyDivisor)),
                        ipr::Interpolation::Area);
}

// Per channel, the median ratio of the reference to a registered frame, where both are
// well exposed. Corrects the flicker of a lamp and a different as-shot balance.
bool levelGains(const ipr::Image &referenceProxy, const ipr::Image &frameProxy, ipr::Vec3d &gains)
{
    std::array<std::vector<float>, 3> ratios;
    for (int y = 0; y < referenceProxy.height(); ++y) {
        const ipr::Vec3f *a = referenceProxy.row<ipr::Vec3f>(y), *b = frameProxy.row<ipr::Vec3f>(y);
        for (int x = 0; x < referenceProxy.width(); ++x)
            for (int c = 0; c < 3; ++c)
                if (a[x][c] > darkestForGain && b[x][c] > darkestForGain &&
                    a[x][c] < brightestForGain && b[x][c] < brightestForGain)
                    ratios[size_t(c)].push_back(a[x][c] / b[x][c]);
    }
    for (int c = 0; c < 3; ++c) {
        std::vector<float> &values = ratios[size_t(c)];
        if (values.empty())
            return false;
        const auto middle = values.begin() + std::ptrdiff_t(values.size() / 2);
        std::nth_element(values.begin(), middle, values.end());
        gains[c] = *middle;
    }
    return true;
}

} // namespace

ipr::Recti largestRectangle(const std::vector<ipr::Vec2i> &spans)
{
    ipr::Recti best;
    qint64 bestArea = 0;
    const int rows = int(spans.size());
    // In a convex area the narrowest row of a range is one of its two ends.
    for (int top = 0; top < rows; ++top) {
        if (spans[size_t(top)][1] <= spans[size_t(top)][0])
            continue;
        for (int bottom = rows - 1; bottom >= top; --bottom) {
            const int height = bottom - top + 1;
            if (spans[size_t(bottom)][1] <= spans[size_t(bottom)][0])
                continue;
            const int left = std::max(spans[size_t(top)][0], spans[size_t(bottom)][0]);
            const int right = std::min(spans[size_t(top)][1], spans[size_t(bottom)][1]);
            const qint64 area = qint64(std::max(0, right - left)) * height;
            if (area > bestArea) {
                bestArea = area;
                best = ipr::Recti(left, top, right - left, height);
            }
        }
    }
    return best;
}

quint64 scratchBytesNeeded(int frameCount, const ipr::Size &size, Method method)
{
    const quint64 rgb = quint64(std::max(0, size.width)) * quint64(std::max(0, size.height)) * 3 * sizeof(float);
    const quint64 cfa = method == Method::BayerDrizzle ? StackDrizzle::scratchBytesNeeded(size) : 0;
    return quint64(std::max(0, frameCount)) * (rgb + cfa);
}

Result run(const Request &request)
{
    Result result;
    const auto stopped = [&] {
        if (request.cancelled && request.cancelled()) {
            result.cancelled = true;
            result.error = QCoreApplication::translate("StackJob", "Annulé.");
            return true;
        }
        return false;
    };
    if (request.frameCount < 2 || !request.frame) {
        result.error = QCoreApplication::translate("StackJob", "Il faut au moins deux images pour un empilement.");
        return result;
    }
    if (request.referenceIndex < 0 || request.referenceIndex >= request.frameCount) {
        result.error = QCoreApplication::translate("StackJob", "L'image de référence n'appartient pas à la série.");
        return result;
    }
    if (stopped())
        return result;

    int done = 0;
    int total = request.frameCount + 1;
    const auto advance = [&] {
        if (request.progress)
            request.progress(++done, total);
    };

    Frame reference = request.frame(request.referenceIndex);
    if (reference.cameraRgb.empty() || !(reference.cameraRgb.depth() == ipr::Depth::F32 && reference.cameraRgb.channels() == 3)) {
        result.error = reference.error.isEmpty()
            ? QCoreApplication::translate("StackJob", "L'image de référence n'a pas pu être décodée.") : reference.error;
        return result;
    }
    const ipr::Size size = reference.cameraRgb.size();
    result.frameSize = size;

    const QString root = request.scratchRoot.isEmpty() ? QDir::tempPath() : request.scratchRoot;
    const QStorageInfo storage(root);
    const bool drizzle = request.method == Method::BayerDrizzle;
    const quint64 needed = scratchBytesNeeded(request.frameCount, size, request.method);
    if (!storage.isValid() || quint64(std::max<qint64>(0, storage.bytesAvailable())) < needed + request.minimumFreeDiskBytes) {
        result.error = QCoreApplication::translate("StackJob", "Espace disque insuffisant dans %1 : %2 Go nécessaires pour le tampon.")
            .arg(root).arg(double(needed + request.minimumFreeDiskBytes) / 1e9, 0, 'f', 1);
        return result;
    }
    // Declared before the spool: the files close before their folder goes.
    QTemporaryDir scratch(QDir(root).filePath(QStringLiteral("ipr-stack-XXXXXX")));
    if (!scratch.isValid()) {
        result.error = QCoreApplication::translate("StackJob", "Impossible de créer le dossier tampon dans %1.").arg(root);
        return result;
    }
    std::vector<std::unique_ptr<FrameSpool>> spool;
    std::vector<std::unique_ptr<StackDrizzle::Source>> cfa;

    std::vector<ipr::Vec2i> spans(size_t(size.height), ipr::Vec2i(0, size.width));
    ipr::Recti subject;
    std::vector<StackTurbulence::View> views;
    StackTurbulence::View pendingView;
    bool hasPendingView = false;
    // The reference waits for the first frame that tells whether the subject is small.
    ipr::Image referencePixels;
    const StackAlignment::Pyramid referencePyramid = StackAlignment::buildPyramid(reference.cameraRgb, request.alignment);
    const ipr::Image referenceProxy = proxyOf(reference.cameraRgb);

    const auto spoolFrame = [&](const ipr::Image &image, const RawDecoder::CameraMosaic &mosaic,
                                const ipr::Matrix33d &referenceToFrame, const ipr::Image &localGrid,
                                const ipr::Vec3d &gains) {
        std::unique_ptr<StackDrizzle::Source> source;
        if (drizzle && mosaic.pixels.size() == size) {
            source = std::make_unique<StackDrizzle::Source>(scratch.filePath(QStringLiteral("%1.cfa").arg(spool.size())),
                                                            scratch.filePath(QStringLiteral("%1.grid").arg(spool.size())));
            if (!StackDrizzle::prepare(mosaic, referenceToFrame, localGrid, gains, *source, result.scratchBytes, request.cancelled))
                return false;
        }
        auto file = std::make_unique<FrameSpool>(scratch.filePath(QStringLiteral("%1.frame").arg(spool.size())));
        if (!file->write(image, result.scratchBytes, request.cancelled))
            return false;
        spool.push_back(std::move(file));
        if (drizzle) cfa.push_back(std::move(source));
        return true;
    };

    result.frames.resize(size_t(request.frameCount));
    FrameReport &referenceReport = result.frames[size_t(request.referenceIndex)];
    referenceReport.index = request.referenceIndex;
    referenceReport.reference = true;
    referenceReport.used = request.mergeReference;
    referenceReport.alignment.valid = true;
    if (request.mergeReference && !spoolFrame(reference.cameraRgb, reference.mosaic,
                                               ipr::Matrix33d::identity(), {}, referenceReport.gains)) {
        if (stopped()) return result;
        result.error = QCoreApplication::translate("StackJob", "IPR ne peut pas écrire dans le dossier temporaire. Vérifiez l’espace libre.");
        return result;
    }
    if (request.correctTurbulence && request.mergeReference)
        referencePixels = std::move(reference.cameraRgb);
    reference.cameraRgb = {};
    reference.mosaic = {};
    advance();

    for (int index = 0; index < request.frameCount; ++index) {
        if (index == request.referenceIndex)
            continue;
        if (stopped())
            return result;
        FrameReport &report = result.frames[size_t(index)];
        report.index = index;
        hasPendingView = false;
        Frame frame = request.frame(index);
        if (frame.cameraRgb.empty() || !(frame.cameraRgb.depth() == ipr::Depth::F32 && frame.cameraRgb.channels() == 3) || frame.cameraRgb.size() != size) {
            report.exclusion = !frame.error.isEmpty() ? frame.error
                : frame.cameraRgb.empty() ? QCoreApplication::translate("StackJob", "Image illisible.")
                                          : QCoreApplication::translate("StackJob", "Dimensions différentes de l'image de référence.");
            advance();
            continue;
        }
        const StackAlignment::Pyramid framePyramid = StackAlignment::buildPyramid(frame.cameraRgb, request.alignment);
        report.alignment = StackAlignment::estimate(referencePyramid, framePyramid, request.alignment, request.cancelled);
        if (stopped())
            return result;
        if (!report.alignment.valid) {
            report.exclusion = report.alignment.error;
            advance();
            continue;
        }
        // A small subject: its original pixels wait for the second pass.
        if (request.correctTurbulence && report.alignment.model == StackAlignment::Model::Similarity) {
            if (subject.empty())
                subject = subjectArea(report.alignment.inlierArea, size);
            const quint64 viewBytes = quint64(subject.area()) * quint64(3 * sizeof(float));
            const int reach = request.turbulence.local.radius + request.turbulence.local.blockHalf + StackAlignment::interpolationMargin;
            if (viewBytes * quint64(request.frameCount) <= request.memoryBudgetBytes) {
                if (!referencePixels.empty())
                    views.push_back(subjectView(referencePixels, subject, ipr::Matrix33d::identity(), reach));
                pendingView = subjectView(frame.cameraRgb, subject, report.alignment.referenceToFrame, reach);
                hasPendingView = true;
            } else {
                result.turbulence.reason = QCoreApplication::translate("StackJob", "Sujet trop grand pour la seconde passe.");
            }
        }
        referencePixels = {};
        StackAlignment::Resampled resampled = StackAlignment::resample(
            frame.cameraRgb, framePyramid[0], referencePyramid[0], report.alignment.referenceToFrame, request.localRefinement,
            request.local, drizzle && !frame.mosaic.pixels.empty());
        report.localBlocks = resampled.localBlocks;
        report.localLargest = resampled.localLargest;
        ipr::Image registered = std::move(resampled.pixels);
        frame.cameraRgb = {};
        if (!levelGains(referenceProxy, proxyOf(registered), report.gains)) {
            report.exclusion = QCoreApplication::translate("StackJob", "Aucune zone bien exposée à comparer à la référence.");
            advance();
            continue;
        }
        const double gap = std::max({std::abs(report.gains[0] - 1.0), std::abs(report.gains[1] - 1.0), std::abs(report.gains[2] - 1.0)});
        if (gap > largestGainGap) {
            report.exclusion = QCoreApplication::translate("StackJob", "Exposition trop différente de la référence.");
            advance();
            continue;
        }
        registered = ipr::multiplied(registered, std::vector<double>{report.gains[0], report.gains[1], report.gains[2]});
        if (!spoolFrame(registered, frame.mosaic, report.alignment.referenceToFrame, resampled.localGrid, report.gains)) {
            if (stopped()) return result;
            result.error = QCoreApplication::translate("StackJob", "IPR ne peut pas écrire dans le dossier temporaire. Vérifiez l’espace libre.");
            return result;
        }
        if (hasPendingView) {
            pendingView.gains = report.gains;
            views.push_back(std::move(pendingView));
            hasPendingView = false;
        }
        StackAlignment::narrowSpans(report.alignment.referenceToFrame, size, report.localLargest, spans);
        report.used = true;
        advance();
    }

    result.usedFrames = int(spool.size());
    if (result.usedFrames < (request.mergeReference ? 2 : 1)) {
        result.error = QCoreApplication::translate("StackJob", "Aucune autre image n'a pu être recalée sur la référence.");
        return result;
    }
    // The existing motion decision needs five views. Keep RGB for shorter
    // series where the Bayer samples would otherwise bypass that protection.
    const bool drizzleActive = drizzle && result.usedFrames >= StackMerge::minimumFramesForRejection &&
        std::any_of(cfa.begin(), cfa.end(), [](const auto &source) { return source && !source->size.empty(); });
    result.commonArea = largestRectangle(spans);
    if (result.commonArea.empty()) {
        result.error = QCoreApplication::translate("StackJob", "Les images recalées n'ont aucune zone commune.");
        return result;
    }

    const int context = (StackMerge::decisionWindow - 1) / 2 + (drizzleActive ? StackDrizzle::blendContext : 0);
    const quint64 perPixel = drizzleActive ? quint64(6) * quint64(result.usedFrames) + 10 : 3 * quint64(result.usedFrames);
    const quint64 rowBytes = quint64(size.width) * perPixel * sizeof(float);
    const quint64 budgetRows = request.memoryBudgetBytes / std::max<quint64>(1, rowBytes);
    const int minRows = drizzleActive ? 1 : minimumBandRows;
    quint64 room = budgetRows;
    if (drizzleActive) room -= std::min(room, quint64(2 * context));
    const int bandRows = int(std::clamp<quint64>(room, quint64(minRows),
                                               quint64(std::max(minRows, result.commonArea.height))));
    result.bandRows = bandRows;
    const int bands = (result.commonArea.height + bandRows - 1) / bandRows;
    total = request.frameCount + bands;
    result.cameraRgb = ipr::Image::create(result.commonArea.size(), ipr::Depth::F32, 3);
    std::vector<ipr::Image> rows(spool.size()), cut(spool.size());
    for (int band = 0; band < bands; ++band) {
        if (stopped()) {
            result.cameraRgb = {};
            return result;
        }
        const int top = band * bandRows;
        const int height = std::min(bandRows, result.commonArea.height - top);
        // The decisions look around a pixel: each part reads that much more, the same
        // context whatever the bands. The common area keeps a margin inside the frame.
        const ipr::Recti kept(result.commonArea.x, result.commonArea.y + top, result.commonArea.width, height);
        const ipr::Recti wanted(kept.x - context, kept.y - context, kept.width + 2 * context, kept.height + 2 * context);
        const ipr::Recti readable = wanted & ipr::Recti(0, 0, size.width, size.height);
        for (size_t i = 0; i < spool.size(); ++i) {
            if (!spool[i]->read(size, ipr::Depth::F32, 3, readable.y, readable.height, rows[i])) {
                result.cameraRgb = {};
                result.error = QCoreApplication::translate("StackJob", "Lecture impossible dans le dossier tampon.");
                return result;
            }
            cut[i] = rows[i].view(ipr::Recti(readable.x, 0, readable.width, readable.height));
        }
        ipr::Image merged;
        StackMerge::Statistics statistics;
        std::vector<ipr::Image> rejection;
        if (!StackMerge::merge(cut, request.rejectionSigma, merged, &statistics, drizzleActive ? &rejection : nullptr)) {
            result.cameraRgb = {};
            result.error = QCoreApplication::translate("StackJob", "Fusion impossible.");
            return result;
        }
        if (drizzleActive && !StackDrizzle::merge(cfa, rejection, readable, kept, merged, result.drizzle, request.cancelled)) {
            result.cameraRgb = {};
            if (!stopped())
                result.error = QCoreApplication::translate("StackJob", "Lecture impossible dans le dossier tampon.");
            return result;
        }
        ipr::Image place = result.cameraRgb.mutableView(ipr::Recti(0, top, result.commonArea.width, height));
        ipr::copyInto(merged.view(ipr::Recti(result.commonArea.x - readable.x, result.commonArea.y + top - readable.y,
                                             result.commonArea.width, height)), place);
        result.merge.samples += statistics.samples;
        result.merge.rejected += statistics.rejected;
        advance();
    }
    if (!views.empty()) {
        const ipr::Recti inMerged = (subject & result.commonArea) - result.commonArea.tl();
        result.subject = inMerged + result.commonArea.tl();
        StackTurbulence::Options options = request.turbulence;
        options.rejectionSigma = request.rejectionSigma;
        result.turbulence = StackTurbulence::refine(result.cameraRgb, inMerged, result.commonArea.tl(), views, options, request.cancelled);
        if (stopped()) {
            result.cameraRgb = {};
            return result;
        }
    }
    result.success = true;
    return result;
}

} // namespace StackJob
