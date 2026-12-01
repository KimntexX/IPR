#include "NoiseQualification.h"

#include <algorithm>
#include <cmath>
#include <set>

namespace NoiseQualification {
namespace {

// Compensated (Neumaier) summation, as close to Python's fsum as the parity cases need.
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

// The median as Python's statistics.median: the mean of the two middle values for an even count.
double median(std::vector<double> values)
{
    std::sort(values.begin(), values.end());
    const size_t middle = values.size() / 2;
    return values.size() % 2 ? values[middle] : (values[middle - 1] + values[middle]) / 2.0;
}

Result refused(Refusal refusal)
{
    return {std::nullopt, refusal};
}

} // namespace

QString name(Refusal refusal)
{
    switch (refusal) {
    case Refusal::DarkCount: return QStringLiteral("dark_count");
    case Refusal::LevelCount: return QStringLiteral("level_count");
    case Refusal::MetadataMissing: return QStringLiteral("metadata_missing");
    case Refusal::DarkInconsistent: return QStringLiteral("dark_inconsistent");
    case Refusal::TextureOrSaturation: return QStringLiteral("texture_or_saturation");
    case Refusal::InsufficientSignalSpan: return QStringLiteral("insufficient_signal_span");
    case Refusal::InvalidFit: return QStringLiteral("invalid_fit");
    case Refusal::ReservedError: return QStringLiteral("reserved_error");
    }
    return {};
}

Result qualifyPlane(const Input &input)
{
    if (input.darkFit.size() < 3 || input.darkReserved.empty())
        return refused(Refusal::DarkCount);
    if (input.flatFit.size() < 6 || input.flatReserved.empty())
        return refused(Refusal::LevelCount);
    if (!(std::isfinite(input.white) && std::isfinite(input.black) && 0.0 <= input.black &&
          input.black < input.white && input.white <= 65535.0))
        return refused(Refusal::MetadataMissing);
    const auto badDark = [](double v) { return !std::isfinite(v) || v <= 0.0; };
    if (std::any_of(input.darkFit.cbegin(), input.darkFit.cend(), badDark) ||
        std::any_of(input.darkReserved.cbegin(), input.darkReserved.cend(), badDark))
        return refused(Refusal::DarkInconsistent);

    const double headroom = input.white - input.black;
    const auto badFlat = [headroom](const Flat &flat) {
        return !(std::isfinite(flat.signal) && 0.0 < flat.signal && flat.signal < 0.95 * headroom &&
                 std::isfinite(flat.variance) && 0.0 < flat.variance && flat.variance <= 65535.0 * 65535.0 &&
                 flat.tiles >= 32);
    };
    if (std::any_of(input.flatFit.cbegin(), input.flatFit.cend(), badFlat) ||
        std::any_of(input.flatReserved.cbegin(), input.flatReserved.cend(), badFlat))
        return refused(Refusal::TextureOrSaturation);
    std::set<double> distinct;
    double low = input.flatFit.front().signal, high = low;
    for (const Flat &flat : input.flatFit) {
        distinct.insert(flat.signal);
        low = std::min(low, flat.signal);
        high = std::max(high, flat.signal);
    }
    if (distinct.size() != input.flatFit.size())
        return refused(Refusal::LevelCount);
    if (high - low < 0.20 * headroom ||
        std::any_of(input.flatReserved.cbegin(), input.flatReserved.cend(),
                    [low, high](const Flat &flat) { return flat.signal < low || flat.signal > high; }))
        return refused(Refusal::InsufficientSignalSpan);

    const double read = median(input.darkFit);
    for (double variance : input.darkFit)
        if (std::abs(read / variance - 1.0) > 0.25)
            return refused(Refusal::DarkInconsistent);

    // Relative least squares with a fixed intercept, rescaled so that the weights do not depend
    // on the variance units.
    double scale = input.flatFit.front().variance;
    for (const Flat &flat : input.flatFit)
        scale = std::min(scale, flat.variance);
    Sum numerator, denominator;
    for (const Flat &flat : input.flatFit) {
        const double weight = (scale / flat.variance) * (scale / flat.variance);
        numerator.add(weight * flat.signal * (flat.variance - read));
        denominator.add(weight * flat.signal * flat.signal);
    }
    if (denominator.value() <= 0.0)
        return refused(Refusal::InvalidFit);
    const double slope = numerator.value() / denominator.value();
    if (!(0.0 < slope && slope <= 1024.0 && read <= 65535.0 * 65535.0))
        return refused(Refusal::InvalidFit);
    Sum squares;
    for (const Flat &flat : input.flatFit) {
        const double error = (slope * flat.signal + read) / flat.variance - 1.0;
        squares.add(error * error);
    }
    const double rms = std::sqrt(squares.value() / double(input.flatFit.size()));
    if (rms > 0.20)
        return refused(Refusal::InvalidFit);

    std::vector<double> flatErrors, darkErrors;
    for (const Flat &flat : input.flatReserved)
        flatErrors.push_back(std::abs((slope * flat.signal + read) / flat.variance - 1.0));
    for (double variance : input.darkReserved)
        darkErrors.push_back(std::abs(read / variance - 1.0));
    const double holdout = median(flatErrors);
    const double darkHoldout = median(darkErrors);
    if (holdout > 0.25 || darkHoldout > 0.25)
        return refused(Refusal::ReservedError);
    return {Law{input.black, slope, read, low, high, rms, holdout, darkHoldout}, Refusal::DarkCount};
}

std::optional<std::pair<double, double>> normalizedLaw(double shotSlope, double readVariance, double divisor)
{
    if (!(std::isfinite(divisor) && divisor > 0.0))
        return std::nullopt;
    return std::make_pair(shotSlope / divisor, readVariance / (divisor * divisor));
}

} // namespace NoiseQualification
