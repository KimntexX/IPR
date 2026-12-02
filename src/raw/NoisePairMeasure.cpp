#include "NoisePairMeasure.h"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace NoisePairMeasure {
namespace {

constexpr int TileSide = 64;
constexpr int MinimumTiles = 32;
constexpr double TileDegreesOfFreedom = TileSide * TileSide - 3;

// Compensated (Neumaier) summation: the parity cases hold to 1e-10 over hundreds of thousands of samples.
class Sum
{
public:
    void add(double value)
    {
        const double total = m_sum + value;
        m_compensation += std::abs(m_sum) >= std::abs(value) ? (m_sum - total) + value : (value - total) + m_sum;
        m_sum = total;
    }
    double value() const { return m_sum + m_compensation; }

private:
    double m_sum = 0.0;
    double m_compensation = 0.0;
};

// One site of the window, black removed, as doubles in row-major order.
struct Plane
{
    int width = 0, height = 0;
    std::vector<double> values;
    double at(int x, int y) const { return values[size_t(y) * size_t(width) + size_t(x)]; }
};

Plane plane(const ipr::Image &mosaic, int dy, int dx, int top, int left, int rows, int columns, double black)
{
    Plane result{columns, rows, std::vector<double>(size_t(rows) * size_t(columns))};
    for (int y = 0; y < rows; ++y) {
        const auto *row = mosaic.row<std::uint16_t>(2 * (top + y) + dy);
        for (int x = 0; x < columns; ++x)
            result.values[size_t(y) * size_t(columns) + size_t(x)] = double(row[2 * (left + x) + dx]) - black;
    }
    return result;
}

double mean(const Plane &plane, int x0, int y0, int width, int height)
{
    Sum sum;
    for (int y = y0; y < y0 + height; ++y)
        for (int x = x0; x < x0 + width; ++x)
            sum.add(plane.at(x, y));
    return sum.value() / (double(width) * double(height));
}

double meanSignal(double a, double b)
{
    return (a + b) / 2.0;
}

bool excessDrift(double a, double b)
{
    return 100.0 * std::abs(a - b) > meanSignal(a, b);
}

double median(std::vector<double> values)
{
    std::sort(values.begin(), values.end());
    const size_t middle = values.size() / 2;
    return values.size() % 2 ? values[middle] : (values[middle - 1] + values[middle]) / 2.0;
}

// Residual sum of squares of a 64 × 64 tile against 1, x and y (centred axes are orthogonal).
double planeResidualEnergy(const std::array<double, TileSide * TileSide> &tile)
{
    static const auto coordinates = [] {
        std::array<double, TileSide> c{};
        for (int i = 0; i < TileSide; ++i) c[size_t(i)] = double(i) - (TileSide - 1) / 2.0;
        return c;
    }();
    double norm = 0.0;
    for (double c : coordinates) norm += c * c;
    norm *= TileSide;
    Sum total, alongX, alongY;
    for (int y = 0; y < TileSide; ++y)
        for (int x = 0; x < TileSide; ++x) {
            const double v = tile[size_t(y * TileSide + x)];
            total.add(v);
            alongX.add(v * coordinates[size_t(x)]);
            alongY.add(v * coordinates[size_t(y)]);
        }
    const double average = total.value() / double(TileSide * TileSide);
    const double slopeX = alongX.value() / norm, slopeY = alongY.value() / norm;
    Sum energy;
    for (int y = 0; y < TileSide; ++y)
        for (int x = 0; x < TileSide; ++x) {
            const double residual = tile[size_t(y * TileSide + x)] -
                                    (average + slopeX * coordinates[size_t(x)] + slopeY * coordinates[size_t(y)]);
            energy.add(residual * residual);
        }
    return energy.value();
}

Site darkSite(const Plane &a, const Plane &b)
{
    Site site;
    const size_t count = a.values.size();
    Sum differenceSum;
    for (size_t i = 0; i < count; ++i)
        differenceSum.add(a.values[i] - b.values[i]);
    const double differenceMean = differenceSum.value() / double(count);
    Sum squares;
    for (size_t i = 0; i < count; ++i) {
        const double d = a.values[i] - b.values[i] - differenceMean;
        squares.add(d * d);
    }
    const double variance = count > 1 ? squares.value() / double(count - 1) / 2.0 : 0.0;
    if (!(variance > 0.0)) {
        site.reason = QStringLiteral("dark_inconsistent");
        return site;
    }
    site.signal = meanSignal(mean(a, 0, 0, a.width, a.height), mean(b, 0, 0, b.width, b.height));
    site.variance = variance;
    return site;
}

Site flatSite(const Plane &a, const Plane &b, double headroomA, double headroomB)
{
    Site site;
    const int h = a.height, w = a.width;
    const double meanA = mean(a, 0, 0, w, h), meanB = mean(b, 0, 0, w, h);
    const double signal = meanSignal(meanA, meanB);
    site.candidateTiles = (h / TileSide) * (w / TileSide);
    site.reason = QStringLiteral("texture_or_saturation");
    site.detail = QStringLiteral("insufficient_tiles");
    if (std::min(meanA, meanB) <= 0.0) {
        site.detail = QStringLiteral("nonpositive_signal");
        return site;
    }
    if (excessDrift(meanA, meanB)) {
        site.reason = QStringLiteral("exposure_drift");
        site.detail = QStringLiteral("mean_drift");
        return site;
    }
    // The spread of the four quadrant means, before any plane is removed.
    double lowest = 0.0, highest = 0.0;
    bool first = true;
    for (const auto &[y0, y1] : {std::pair{0, h / 2}, std::pair{h / 2, h}})
        for (const auto &[x0, x1] : {std::pair{0, w / 2}, std::pair{w / 2, w}}) {
            const double value = meanSignal(mean(a, x0, y0, x1 - x0, y1 - y0), mean(b, x0, y0, x1 - x0, y1 - y0));
            lowest = first ? value : std::min(lowest, value);
            highest = first ? value : std::max(highest, value);
            first = false;
        }
    if (20.0 * (highest - lowest) > signal) {
        site.detail = QStringLiteral("quadrant_nonuniformity");
        return site;
    }

    std::vector<double> tileSignals, tileVariances;
    const double saturationA = 0.95 * headroomA, saturationB = 0.95 * headroomB;
    std::array<double, TileSide * TileSide> tileA{}, tileB{}, sum{}, difference{};
    for (int y = 0; y + TileSide <= h; y += TileSide)
        for (int x = 0; x + TileSide <= w; x += TileSide) {
            double maximumA = -INFINITY, maximumB = -INFINITY;
            Sum sumA, sumB;
            for (int ty = 0; ty < TileSide; ++ty)
                for (int tx = 0; tx < TileSide; ++tx) {
                    const size_t i = size_t(ty * TileSide + tx);
                    tileA[i] = a.at(x + tx, y + ty);
                    tileB[i] = b.at(x + tx, y + ty);
                    maximumA = std::max(maximumA, tileA[i]);
                    maximumB = std::max(maximumB, tileB[i]);
                    sumA.add(tileA[i]);
                    sumB.add(tileB[i]);
                }
            const double tileMeanA = sumA.value() / double(TileSide * TileSide);
            const double tileMeanB = sumB.value() / double(TileSide * TileSide);
            if (maximumA >= saturationA || maximumB >= saturationB) {
                ++site.rejections.saturation;
                continue;
            }
            if (std::min(tileMeanA, tileMeanB) <= 0.0) {
                ++site.rejections.nonpositiveSignal;
                continue;
            }
            if (excessDrift(tileMeanA, tileMeanB)) {
                ++site.rejections.exposureDrift;
                continue;
            }
            for (size_t i = 0; i < tileA.size(); ++i) {
                difference[i] = tileA[i] - tileB[i];
                sum[i] = (tileA[i] + tileB[i]) / 2.0;
            }
            const double differenceEnergy = planeResidualEnergy(difference);
            if (differenceEnergy <= 0.0) {
                ++site.rejections.zeroVariance;
                continue;
            }
            if (4.0 * planeResidualEnergy(sum) >= 2.0 * differenceEnergy) {
                ++site.rejections.texture;
                continue;
            }
            tileSignals.push_back(meanSignal(tileMeanA, tileMeanB));
            tileVariances.push_back(differenceEnergy / (2.0 * TileDegreesOfFreedom));
        }
    site.retainedTiles = int(tileSignals.size());
    if (site.retainedTiles >= MinimumTiles) {
        site.reason.clear();
        site.detail.clear();
        site.signal = median(tileSignals);
        site.variance = median(tileVariances);
    }
    return site;
}

bool validLevels(const std::vector<double> &black, const std::vector<double> &white)
{
    if (black.size() != 4 || white.size() != 4)
        return false;
    for (size_t i = 0; i < 4; ++i)
        if (!(std::isfinite(black[i]) && std::isfinite(white[i]) && 0.0 <= black[i] && black[i] < white[i] &&
              white[i] <= 65535.0))
            return false;
    return true;
}

struct Window
{
    int top = 0, left = 0, rows = 0, columns = 0;
};

// The central window in whole Bayer cells, or nothing for a mosaic the contract does not admit.
std::optional<Window> centralWindow(const ipr::Image &image)
{
    if (image.empty() || image.depth() != ipr::Depth::U16 || image.channels() != 1)
        return std::nullopt;
    const int height = image.height() / 2, width = image.width() / 2;   // whole Bayer cells
    Window window;
    window.top = height / 10;
    window.left = width / 10;
    window.rows = height - 2 * window.top;
    window.columns = width - 2 * window.left;
    if (window.rows < 2 || window.columns < 2)
        return std::nullopt;
    return window;
}

constexpr std::array<std::pair<int, int>, 4> Offsets{{{0, 0}, {0, 1}, {1, 0}, {1, 1}}};

} // namespace

Result measure(const ipr::Image &a, const ipr::Image &b, Kind kind, const std::vector<double> &blackA,
               const std::vector<double> &whiteA, const std::vector<double> &blackB, const std::vector<double> &whiteB)
{
    Result result;
    const auto window = centralWindow(a);
    if (!window || !centralWindow(b) || a.size() != b.size()) {
        result.reason = QStringLiteral("mosaic_unsupported");
        return result;
    }
    const auto [top, left, rows, columns] = *window;
    if (!validLevels(blackA, whiteA) || !validLevels(blackB, whiteB)) {
        result.reason = QStringLiteral("metadata_missing");
        return result;
    }
    result.window = std::array<int, 4>{left, top, columns, rows};
    for (size_t site = 0; site < 4; ++site) {
        const auto [dy, dx] = Offsets[site];
        const Plane planeA = plane(a, dy, dx, top, left, rows, columns, blackA[site]);
        const Plane planeB = plane(b, dy, dx, top, left, rows, columns, blackB[site]);
        result.sites.push_back(kind == Kind::Dark
                                   ? darkSite(planeA, planeB)
                                   : flatSite(planeA, planeB, whiteA[site] - blackA[site], whiteB[site] - blackB[site]));
    }
    for (const Site &site : result.sites)
        if (!site.reason.isEmpty()) {
            result.reason = site.reason;
            break;
        }
    return result;
}

std::optional<std::array<double, 4>> siteMeans(const ipr::Image &mosaic, const std::vector<double> &black)
{
    const auto window = centralWindow(mosaic);
    if (!window || black.size() != 4)
        return std::nullopt;
    std::array<double, 4> means{};
    for (size_t site = 0; site < 4; ++site) {
        const auto [dy, dx] = Offsets[site];
        Sum sum;
        for (int y = 0; y < window->rows; ++y) {
            const auto *row = mosaic.row<std::uint16_t>(2 * (window->top + y) + dy);
            for (int x = 0; x < window->columns; ++x)
                sum.add(double(row[2 * (window->left + x) + dx]) - black[site]);
        }
        means[site] = sum.value() / (double(window->rows) * double(window->columns));
    }
    return means;
}

} // namespace NoisePairMeasure
