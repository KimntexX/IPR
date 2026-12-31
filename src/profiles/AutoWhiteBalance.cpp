#include "AutoWhiteBalance.h"

#include <QCoreApplication>

#include <algorithm>
#include <cmath>
#include <limits>
#include <vector>

namespace AutoWhiteBalance {
namespace {

constexpr qint64 MaximumSamples = 262144;      // a 512 x 512 grid at most, whatever the photo
constexpr double ClippedFraction = 0.95;       // of the brightest channel seen
constexpr double DarkFraction = 0.01;          // of the brightest luminance seen
constexpr std::size_t MinimumCandidates = 1000;
constexpr std::size_t MinimumSelected = 500;
// Chromaticity windows in natural log of R/G and B/G: the first takes nearly the whole
// scene (a grey world start, even far from the as-shot balance), the next ones keep only
// the pixels closest to the current neutral.
constexpr double Radii[] = {1.5, 0.7, 0.4, 0.25, 0.15};
// Beyond this distance from grey, after the fit, the estimate is no illuminant.
constexpr double MaximumResidual = 0.1;

struct Candidate
{
    double logRed;
    double logBlue;
    double weight;
};

struct Fit
{
    Result settings;
    double cost = std::numeric_limits<double>::infinity();
};

QString tr(const char *text)
{
    return QCoreApplication::translate("AutoWhiteBalance", text);
}

std::vector<Candidate> candidates(const ipr::Image &cameraRgb)
{
    std::vector<Candidate> found;
    const qint64 pixels = qint64(cameraRgb.width()) * cameraRgb.height();
    const int step = std::max(1, int(std::ceil(std::sqrt(double(pixels) / double(MaximumSamples)))));
    float brightest = 0.0f;
    for (int y = 0; y < cameraRgb.height(); y += step) {
        const auto *row = cameraRgb.row<ipr::Vec3f>(y);
        for (int x = 0; x < cameraRgb.width(); x += step)
            for (int c = 0; c < 3; ++c)
                if (std::isfinite(row[x][c])) brightest = std::max(brightest, row[x][c]);
    }
    if (!(brightest > 0.0f))
        return found;
    const double clipped = ClippedFraction * brightest;
    const double dark = DarkFraction * brightest;
    found.reserve(std::size_t((cameraRgb.width() / step + 1) * (cameraRgb.height() / step + 1)));
    for (int y = 0; y < cameraRgb.height(); y += step) {
        const auto *row = cameraRgb.row<ipr::Vec3f>(y);
        for (int x = 0; x < cameraRgb.width(); x += step) {
            const double r = row[x][0], g = row[x][1], b = row[x][2];
            if (!std::isfinite(r) || !std::isfinite(g) || !std::isfinite(b) || r <= 0.0 || g <= 0.0 || b <= 0.0)
                continue;
            if (r >= clipped || g >= clipped || b >= clipped)
                continue;   // one clipped channel already tints the pixel
            const double luminance = 0.25 * r + 0.5 * g + 0.25 * b;
            if (luminance < dark)
                continue;   // noise decides the colour of the shadows
            found.push_back({std::log(r / g), std::log(b / g), luminance});
        }
    }
    return found;
}

// Squared log distance between the gains of a setting and those that bring the neutral to grey.
double cost(const CameraProfileEngine::WhiteBalanceGains &gainsOf, int temperature, int tint,
            const ipr::Vec3d &target)
{
    ipr::Vec3d gains;
    if (!gainsOf(temperature, tint, gains) ||
        !(gains[0] > 0.0) || !(gains[1] > 0.0) || !(gains[2] > 0.0))
        return std::numeric_limits<double>::infinity();
    const double red = std::log(gains[0] / gains[1]) - target[0];
    const double blue = std::log(gains[2] / gains[1]) - target[2];
    return red * red + blue * blue;
}

int kelvinOf(double mired)
{
    return std::clamp(int(std::lround(1.0e6 / mired)), 2000, 50000);
}

void search(const CameraProfileEngine::WhiteBalanceGains &gainsOf, const ipr::Vec3d &target,
            double firstMired, double lastMired, double miredStep, int firstTint, int lastTint,
            int tintStep, Fit &best, double &bestMired)
{
    for (double mired = firstMired; mired <= lastMired + 1e-9; mired += miredStep) {
        const int temperature = kelvinOf(std::clamp(mired, 20.0, 500.0));
        for (int tint = std::max(firstTint, -150); tint <= std::min(lastTint, 150); tint += tintStep) {
            const double value = cost(gainsOf, temperature, tint, target);
            if (value < best.cost) {
                best = {{temperature, tint}, value};
                bestMired = std::clamp(mired, 20.0, 500.0);
            }
        }
    }
}

} // namespace

std::optional<ipr::Vec3d> sceneNeutral(const ipr::Image &cameraRgb)
{
    if (cameraRgb.empty() || cameraRgb.depth() != ipr::Depth::F32 || cameraRgb.channels() != 3)
        return std::nullopt;
    const std::vector<Candidate> all = candidates(cameraRgb);
    if (all.size() < MinimumCandidates)
        return std::nullopt;
    const std::size_t minimum = std::max(MinimumSelected, all.size() / 100);
    double centreRed = 0.0, centreBlue = 0.0;
    bool first = true;
    for (const double radius : Radii) {
        double red = 0.0, blue = 0.0, weights = 0.0;
        std::size_t selected = 0;
        for (const Candidate &candidate : all) {
            const double dr = candidate.logRed - centreRed, db = candidate.logBlue - centreBlue;
            if (dr * dr + db * db > radius * radius)
                continue;
            red += candidate.weight * candidate.logRed;
            blue += candidate.weight * candidate.logBlue;
            weights += candidate.weight;
            ++selected;
        }
        if (selected < minimum || !(weights > 0.0)) {
            if (first)
                return std::nullopt;
            break;   // the narrower window holds too few greys: keep the wider estimate
        }
        centreRed = red / weights;
        centreBlue = blue / weights;
        first = false;
    }
    return ipr::Vec3d(std::exp(centreRed), 1.0, std::exp(centreBlue));
}

std::optional<Result> settingsFor(const CameraProfileEngine::DcpWorkingContext &context,
                                  const ipr::Vec3d &neutral, QString *error)
{
    if (!(neutral[0] > 0.0) || !(neutral[1] > 0.0) || !(neutral[2] > 0.0) ||
        !std::isfinite(neutral[0]) || !std::isfinite(neutral[1]) || !std::isfinite(neutral[2])) {
        if (error) *error = tr("Aucune zone neutre trouvée : balance de prise de vue conservée.");
        return std::nullopt;
    }
    // Gains that bring the neutral to grey, in log relative to green.
    const ipr::Vec3d target(-std::log(neutral[0] / neutral[1]), 0.0, -std::log(neutral[2] / neutral[1]));
    QString profileError;
    const auto gainsOf = CameraProfileEngine::whiteBalanceGainsFor(context, &profileError);
    if (!gainsOf) {
        if (error) *error = profileError;
        return std::nullopt;
    }
    Fit best;
    double mired = 0.0;
    search(gainsOf, target, 20.0, 500.0, 10.0, -150, 150, 10, best, mired);
    if (!std::isfinite(best.cost)) {
        if (error) *error = tr("Le profil couleur ne donne pas de balance des blancs.");
        return std::nullopt;
    }
    const int coarseTint = best.settings.tint;
    search(gainsOf, target, mired - 10.0, mired + 10.0, 1.0, coarseTint - 10, coarseTint + 10, 1, best, mired);
    const int fineTint = best.settings.tint;
    search(gainsOf, target, mired - 1.0, mired + 1.0, 0.1, fineTint - 1, fineTint + 1, 1, best, mired);
    if (std::sqrt(best.cost) > MaximumResidual) {
        if (error) *error = tr("Aucune zone neutre trouvée : balance de prise de vue conservée.");
        return std::nullopt;
    }
    return best.settings;
}

std::optional<Result> estimate(const CameraProfileEngine::DcpWorkingContext &context, QString *error)
{
    const auto neutral = sceneNeutral(context.cameraRgb);
    if (!neutral) {
        if (error) *error = tr("Aucune zone neutre trouvée : balance de prise de vue conservée.");
        return std::nullopt;
    }
    return settingsFor(context, *neutral, error);
}

} // namespace AutoWhiteBalance
