#include "AdjustmentTable.h"

#include <QStringList>

#include <algorithm>
#include <cmath>
#include <iterator>
#include <tuple>

namespace AdjustmentTable {

namespace {

using Settings = EditRecipe::Settings;

enum class Kind { Integer, Decimal, Switch };

struct Entry
{
    const char *name;
    Kind kind;
    int Settings::*integer;
    float Settings::*decimal;
    bool Settings::*toggle;
    double minimum;
    double maximum;
    double tolerance;   // a smaller change of a decimal is no change
};

constexpr Entry whole(const char *name, int Settings::*field, double minimum, double maximum)
{
    return {name, Kind::Integer, field, nullptr, nullptr, minimum, maximum, 0.0};
}

constexpr Entry decimal(const char *name, float Settings::*field, double minimum, double maximum, double tolerance)
{
    return {name, Kind::Decimal, nullptr, field, nullptr, minimum, maximum, tolerance};
}

constexpr Entry toggle(const char *name, bool Settings::*field)
{
    return {name, Kind::Switch, nullptr, nullptr, field, 0.0, 1.0, 0.0};
}

const Entry entries[] = {
    decimal("brightness", &Settings::brightness, -5.0, 5.0, 0.0),
    whole("contrast", &Settings::contrast, -100, 100),
    whole("blur", &Settings::blur, 0, 20),
    toggle("grayscale", &Settings::grayscale),
    whole("shadows", &Settings::shadows, -100, 100),
    whole("blacks", &Settings::blacks, -100, 100),
    whole("highlights", &Settings::highlights, -100, 100),
    whole("whites", &Settings::whites, -100, 100),
    whole("temperature", &Settings::temperature, 2000, 50000),
    whole("tint", &Settings::tint, -150, 150),
    whole("vibrance", &Settings::vibrance, -100, 100),
    whole("saturation", &Settings::saturation, -100, 100),
    whole("texture", &Settings::texture, -100, 100),
    whole("clarity", &Settings::clarity, -100, 100),
    whole("dehaze", &Settings::dehaze, -100, 100),
    whole("grain", &Settings::grain, 0, 100),
    whole("denoiseLuminance", &Settings::denoiseLuminance, 0, 100),
    whole("denoiseChrominance", &Settings::denoiseChrominance, 0, 100),
    whole("sharpeningAmount", &Settings::sharpeningAmount, 0, 200),
    decimal("sharpeningRadius", &Settings::sharpeningRadius, 0.3, 3.0, 0.0001),
    whole("sharpeningMasking", &Settings::sharpeningMasking, 0, 100),
};

const Entry *find(const QString &name)
{
    const auto found = std::find_if(std::begin(entries), std::end(entries),
                                    [&name](const Entry &entry) { return name == QLatin1String(entry.name); });
    return found == std::end(entries) ? nullptr : found;
}

} // namespace

Written write(Settings &settings, const QString &name, double value)
{
    const Entry *entry = find(name);
    if (!entry || !std::isfinite(value))
        return Written::Unknown;
    const double bounded = std::clamp(value, entry->minimum, entry->maximum);
    switch (entry->kind) {
    case Kind::Integer: {
        const int next = static_cast<int>(bounded);
        if (settings.*(entry->integer) == next)
            return Written::Unchanged;
        settings.*(entry->integer) = next;
        return Written::Changed;
    }
    case Kind::Decimal: {
        const float next = static_cast<float>(bounded);
        const float current = settings.*(entry->decimal);
        if (current == next || std::abs(double(current) - double(next)) < entry->tolerance)
            return Written::Unchanged;
        settings.*(entry->decimal) = next;
        return Written::Changed;
    }
    case Kind::Switch: {
        const bool next = value != 0.0;
        if (settings.*(entry->toggle) == next)
            return Written::Unchanged;
        settings.*(entry->toggle) = next;
        return Written::Changed;
    }
    }
    return Written::Unknown;
}

bool read(const Settings &settings, const QString &name, double &value)
{
    const Entry *entry = find(name);
    if (!entry)
        return false;
    switch (entry->kind) {
    case Kind::Integer: value = settings.*(entry->integer); break;
    case Kind::Decimal: value = settings.*(entry->decimal); break;
    case Kind::Switch: value = settings.*(entry->toggle) ? 1.0 : 0.0; break;
    }
    return true;
}

namespace {

// The index that the key's second part names, when it is a whole number below `count`.
bool indexIn(const QStringList &parts, size_t count, size_t &index)
{
    bool isIndex = false;
    const int value = parts.value(1).toInt(&isIndex);
    if (!isIndex || value < 0 || size_t(value) >= count)
        return false;
    index = size_t(value);
    return true;
}

// Hue, saturation and luminance: the three values of a mixer band and of a grading wheel.
int componentNamed(const QString &name)
{
    static const QStringList names{QStringLiteral("hue"), QStringLiteral("saturation"), QStringLiteral("luminance")};
    return int(names.indexOf(name));
}

using Triple = std::array<int, ColorMixer::BandCount> Settings::*;
using Wheels = std::array<int, 4> Settings::*;

bool holdOffMask(Settings &shown, const QStringList &parts)
{
    size_t mask = 0;
    if (parts.size() > 3 || !indexIn(parts, shown.localMasks.size(), mask))
        return false;
    LocalAdjustments::Mask &held = shown.localMasks[mask];
    if (parts.size() == 2) {
        held.visible = false;
        return true;
    }
    const int parameter = LocalAdjustments::parameterNamed(parts.at(2));
    if (parameter < 0)
        return false;
    held.values[size_t(parameter)] = LocalAdjustments::Values{}[size_t(parameter)];
    return true;
}

bool holdOffMixer(Settings &shown, const Settings &neutral, const QStringList &parts)
{
    static constexpr Triple fields[] = {&Settings::mixerHue, &Settings::mixerSaturation, &Settings::mixerLuminance};
    size_t band = 0;
    const int component = parts.size() == 3 ? componentNamed(parts.at(2)) : -1;
    if (component < 0 || !indexIn(parts, ColorMixer::BandCount, band))
        return false;
    (shown.*fields[component])[band] = (neutral.*fields[component])[band];
    return true;
}

bool holdOffGrading(Settings &shown, const Settings &neutral, const QStringList &parts)
{
    if (parts.size() == 2 && parts.at(1) == QLatin1String("blending")) {
        shown.gradingBlending = neutral.gradingBlending;
        return true;
    }
    if (parts.size() == 2 && parts.at(1) == QLatin1String("balance")) {
        shown.gradingBalance = neutral.gradingBalance;
        return true;
    }
    static constexpr Wheels fields[] = {&Settings::gradingHue, &Settings::gradingSaturation, &Settings::gradingLuminance};
    size_t wheel = 0;
    const int component = parts.size() == 3 ? componentNamed(parts.at(2)) : -1;
    if (component < 0 || !indexIn(parts, std::tuple_size_v<decltype(Settings::gradingHue)>, wheel))
        return false;
    (shown.*fields[component])[wheel] = (neutral.*fields[component])[wheel];
    return true;
}

// A picked colour keeps its source; the value named returns to the one of a new point.
bool holdOffPointColor(Settings &shown, const QStringList &parts)
{
    static const QStringList names{QStringLiteral("hue"), QStringLiteral("saturation"), QStringLiteral("luminance"),
                                   QStringLiteral("variance"), QStringLiteral("range")};
    static constexpr int PointColor::Point::*fields[] = {
        &PointColor::Point::hueShift, &PointColor::Point::saturationShift, &PointColor::Point::luminanceShift,
        &PointColor::Point::variance, &PointColor::Point::range};
    size_t point = 0;
    const int field = parts.size() == 3 ? int(names.indexOf(parts.at(2))) : -1;
    if (field < 0 || !indexIn(parts, std::min(shown.pointColor.count, shown.pointColor.points.size()), point))
        return false;
    shown.pointColor.points[point].*fields[field] = PointColor::Point{}.*fields[field];
    return true;
}

} // namespace

bool holdOff(Settings &shown, const Settings &neutral, const QString &key)
{
    const QStringList parts = key.split(QLatin1Char('/'));
    if (parts.size() == 1) {
        double value = 0.0;
        return read(neutral, key, value) && write(shown, key, value) != Written::Unknown;
    }
    const QString &group = parts.front();
    if (group == QLatin1String("mask"))
        return holdOffMask(shown, parts);
    if (group == QLatin1String("mixer"))
        return holdOffMixer(shown, neutral, parts);
    if (group == QLatin1String("grading"))
        return holdOffGrading(shown, neutral, parts);
    if (group == QLatin1String("pointColor"))
        return holdOffPointColor(shown, parts);
    return false;
}
} // namespace AdjustmentTable
