#include "AdjustmentTable.h"

#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string>

using AdjustmentTable::Written;
using Settings = EditRecipe::Settings;

namespace {

void check(bool condition, const std::string &what)
{
    if (!condition) throw std::runtime_error(what);
}

double valueOf(const Settings &settings, const QString &name)
{
    double value = std::numeric_limits<double>::quiet_NaN();
    check(AdjustmentTable::read(settings, name, value), name.toStdString() + " reads");
    return value;
}

// The range the interface and the recipes have always had: a change here is a change of contract.
struct Range
{
    const char *name;
    double minimum;
    double maximum;
};

const Range ranges[] = {
    {"brightness", -5, 5}, {"contrast", -100, 100}, {"blur", 0, 20}, {"shadows", -100, 100}, {"blacks", -100, 100},
    {"highlights", -100, 100}, {"whites", -100, 100}, {"temperature", 2000, 50000}, {"tint", -150, 150},
    {"vibrance", -100, 100}, {"saturation", -100, 100}, {"texture", -100, 100}, {"clarity", -100, 100},
    {"dehaze", -100, 100}, {"grain", 0, 100}, {"denoiseLuminance", 0, 100}, {"denoiseChrominance", 0, 100},
    {"sharpeningAmount", 0, 200}, {"sharpeningRadius", 0.3, 3}, {"sharpeningMasking", 0, 100},
};

void everyRangeHolds()
{
    for (const Range &range : ranges) {
        const QString name = QString::fromLatin1(range.name);
        Settings settings;
        AdjustmentTable::write(settings, name, range.maximum + 1000);
        check(std::abs(valueOf(settings, name) - range.maximum) < 1e-6, name.toStdString() + " stops at its maximum");
        AdjustmentTable::write(settings, name, range.minimum - 1000);
        check(std::abs(valueOf(settings, name) - range.minimum) < 1e-6, name.toStdString() + " stops at its minimum");
    }
}

void eachNameReachesItsOwnField()
{
    Settings settings;
    AdjustmentTable::write(settings, QStringLiteral("contrast"), 11);
    AdjustmentTable::write(settings, QStringLiteral("shadows"), 12);
    AdjustmentTable::write(settings, QStringLiteral("blacks"), 13);
    AdjustmentTable::write(settings, QStringLiteral("highlights"), 14);
    AdjustmentTable::write(settings, QStringLiteral("whites"), 15);
    AdjustmentTable::write(settings, QStringLiteral("temperature"), 6100);
    AdjustmentTable::write(settings, QStringLiteral("tint"), 16);
    AdjustmentTable::write(settings, QStringLiteral("vibrance"), 17);
    AdjustmentTable::write(settings, QStringLiteral("saturation"), 18);
    AdjustmentTable::write(settings, QStringLiteral("texture"), 19);
    AdjustmentTable::write(settings, QStringLiteral("clarity"), 20);
    AdjustmentTable::write(settings, QStringLiteral("dehaze"), 21);
    AdjustmentTable::write(settings, QStringLiteral("grain"), 22);
    AdjustmentTable::write(settings, QStringLiteral("blur"), 3);
    AdjustmentTable::write(settings, QStringLiteral("denoiseLuminance"), 24);
    AdjustmentTable::write(settings, QStringLiteral("denoiseChrominance"), 25);
    AdjustmentTable::write(settings, QStringLiteral("sharpeningAmount"), 26);
    AdjustmentTable::write(settings, QStringLiteral("sharpeningMasking"), 27);
    AdjustmentTable::write(settings, QStringLiteral("sharpeningRadius"), 1.5);
    AdjustmentTable::write(settings, QStringLiteral("brightness"), 0.5);
    AdjustmentTable::write(settings, QStringLiteral("grayscale"), 1);
    check(settings.contrast == 11 && settings.shadows == 12 && settings.blacks == 13 && settings.highlights == 14, "tones");
    check(settings.whites == 15 && settings.temperature == 6100 && settings.tint == 16, "balance");
    check(settings.vibrance == 17 && settings.saturation == 18, "colour");
    check(settings.texture == 19 && settings.clarity == 20 && settings.dehaze == 21 && settings.grain == 22, "effects");
    check(settings.blur == 3 && settings.denoiseLuminance == 24 && settings.denoiseChrominance == 25, "noise");
    check(settings.sharpeningAmount == 26 && settings.sharpeningMasking == 27 && settings.sharpeningRadius == 1.5f, "sharpening");
    check(settings.brightness == 0.5f && settings.grayscale, "the rest");
}

void whatItAnswers()
{
    Settings settings;
    check(AdjustmentTable::write(settings, QStringLiteral("contrast"), 10) == Written::Changed, "a new value");
    check(AdjustmentTable::write(settings, QStringLiteral("contrast"), 10) == Written::Unchanged, "the same value");
    check(AdjustmentTable::write(settings, QStringLiteral("contrast"), 10.9) == Written::Unchanged, "a whole value truncates");
    check(AdjustmentTable::write(settings, QStringLiteral("contrast"), 500) == Written::Changed, "bounded, new");
    check(AdjustmentTable::write(settings, QStringLiteral("contrast"), 600) == Written::Unchanged, "bounded, the same");
    check(AdjustmentTable::write(settings, QStringLiteral("nothing"), 1) == Written::Unknown, "an unknown name");
    check(AdjustmentTable::write(settings, QString(), 1) == Written::Unknown, "no name");

    const Settings before = settings;
    for (const double invalid : {std::numeric_limits<double>::quiet_NaN(), std::numeric_limits<double>::infinity(),
                                 -std::numeric_limits<double>::infinity()})
        check(AdjustmentTable::write(settings, QStringLiteral("contrast"), invalid) == Written::Unknown, "not a number");
    check(settings.contrast == before.contrast, "and nothing changes");

    double value = 7;
    check(!AdjustmentTable::read(settings, QStringLiteral("nothing"), value) && value == 7, "an unknown name reads nothing");
}

void decimalsAndSwitches()
{
    Settings settings;
    AdjustmentTable::write(settings, QStringLiteral("sharpeningRadius"), 1.5);
    check(AdjustmentTable::write(settings, QStringLiteral("sharpeningRadius"), 1.50001) == Written::Unchanged, "a tiny change is none");
    check(AdjustmentTable::write(settings, QStringLiteral("sharpeningRadius"), 1.6) == Written::Changed, "a real change");
    check(AdjustmentTable::write(settings, QStringLiteral("brightness"), 0.1) == Written::Changed, "exposure");
    check(valueOf(settings, QStringLiteral("brightness")) == double(0.1f), "stored in single precision");
    check(AdjustmentTable::write(settings, QStringLiteral("brightness"), 0.1) == Written::Unchanged, "the same exposure");

    check(valueOf(settings, QStringLiteral("grayscale")) == 0.0, "off");
    check(AdjustmentTable::write(settings, QStringLiteral("grayscale"), 1) == Written::Changed, "on");
    check(valueOf(settings, QStringLiteral("grayscale")) == 1.0, "reads on");
    check(AdjustmentTable::write(settings, QStringLiteral("grayscale"), 5) == Written::Unchanged, "any value but zero is on");
    check(AdjustmentTable::write(settings, QStringLiteral("grayscale"), 0) == Written::Changed, "off again");
}

void holdOffTakesOutWhatItNames()
{
    Settings edited;
    edited.contrast = 40;
    edited.sharpeningRadius = 2.0f;
    edited.saturation = -30;
    LocalAdjustments::Mask mask;
    mask.values[size_t(LocalAdjustments::parameterNamed(QStringLiteral("exposure")))] = 0.8f;
    mask.values[size_t(LocalAdjustments::parameterNamed(QStringLiteral("contrast")))] = 25;
    edited.localMasks.push_back(mask);
    Settings neutral;
    neutral.temperature = 4800;

    Settings shown = edited;
    check(AdjustmentTable::holdOff(shown, neutral, QStringLiteral("contrast")), "a plain adjustment is held off");
    check(shown.contrast == neutral.contrast && shown.saturation == -30 && shown.sharpeningRadius == 2.0f,
          "only the named adjustment takes its neutral value");
    check(AdjustmentTable::holdOff(shown, neutral, QStringLiteral("temperature")) && shown.temperature == 4800,
          "the neutral value is the one given, not a constant");

    const int exposure = LocalAdjustments::parameterNamed(QStringLiteral("exposure"));
    const int contrast = LocalAdjustments::parameterNamed(QStringLiteral("contrast"));
    shown = edited;
    check(AdjustmentTable::holdOff(shown, neutral, QStringLiteral("mask/0/exposure")), "a mask value is held off");
    check(shown.localMasks[0].values[size_t(exposure)] == 0 && shown.localMasks[0].values[size_t(contrast)] == 25 &&
          shown.localMasks[0].visible, "only that value of the mask is taken out");
    check(AdjustmentTable::holdOff(shown, neutral, QStringLiteral("mask/0")) && !shown.localMasks[0].visible,
          "a whole mask is held off");

    for (const char *nothing : {"nothing", "mask", "mask/1", "mask/-1", "mask/x", "mask/0/nothing",
                                "mask/0/exposure/more", "other/0", ""}) {
        shown = edited;
        check(!AdjustmentTable::holdOff(shown, neutral, QString::fromLatin1(nothing)), std::string(nothing) + " names nothing");
        check(shown.contrast == 40 && shown.localMasks[0].visible &&
              shown.localMasks[0].values[size_t(exposure)] == 0.8f, std::string(nothing) + " changes nothing");
    }
}

// The colour panels: one value of a mixer band, of a grading wheel or of a picked colour, and
// nothing else, not even the same value of the next band, wheel or colour.
void holdOffReachesTheColourPanels()
{
    Settings edited;
    edited.mixerHue = {10, 20, 30, 40, 50, 60, 70, 80};
    edited.mixerSaturation[2] = -40;
    edited.mixerLuminance[2] = 15;
    edited.gradingHue = {200, 210, 220, 230};
    edited.gradingSaturation = {30, 31, 32, 33};
    edited.gradingLuminance[1] = -20;
    edited.gradingBlending = 80;
    edited.gradingBalance = -25;
    edited.pointColor.count = 2;
    edited.pointColor.points[0].source = {1.0, 0.5, 0.25};
    edited.pointColor.points[0].hueShift = 30;
    edited.pointColor.points[0].range = 80;
    edited.pointColor.points[1].hueShift = -60;
    const Settings neutral;

    Settings shown = edited;
    check(AdjustmentTable::holdOff(shown, neutral, QStringLiteral("mixer/2/saturation")), "a mixer value is held off");
    check(shown.mixerSaturation[2] == 0 && shown.mixerLuminance[2] == 15 && shown.mixerHue[2] == 30 &&
          shown.mixerHue == edited.mixerHue, "only that band's saturation is taken out");
    check(AdjustmentTable::holdOff(shown, neutral, QStringLiteral("mixer/7/hue")) && shown.mixerHue[7] == 0 &&
          shown.mixerHue[6] == 70, "the last band is reached");

    shown = edited;
    check(AdjustmentTable::holdOff(shown, neutral, QStringLiteral("grading/1/luminance")) && shown.gradingLuminance[1] == 0 &&
          shown.gradingHue[1] == 210 && shown.gradingSaturation[1] == 31, "a wheel's luminance is held off alone");
    check(AdjustmentTable::holdOff(shown, neutral, QStringLiteral("grading/3/saturation")) && shown.gradingSaturation[3] == 0 &&
          shown.gradingSaturation[2] == 32, "the global wheel is reached");
    check(AdjustmentTable::holdOff(shown, neutral, QStringLiteral("grading/blending")) && shown.gradingBlending == 50 &&
          shown.gradingBalance == -25, "the blending returns to its default, 50, not to zero");
    check(AdjustmentTable::holdOff(shown, neutral, QStringLiteral("grading/balance")) && shown.gradingBalance == 0,
          "the balance is held off");

    shown = edited;
    check(AdjustmentTable::holdOff(shown, neutral, QStringLiteral("pointColor/0/range")) && shown.pointColor.points[0].range == 50 &&
          shown.pointColor.points[0].hueShift == 30 && shown.pointColor.points[0].source == edited.pointColor.points[0].source,
          "a picked colour's range returns to a new point's, the colour itself kept");
    check(AdjustmentTable::holdOff(shown, neutral, QStringLiteral("pointColor/1/hue")) && shown.pointColor.points[1].hueShift == 0 &&
          shown.pointColor.points[0].hueShift == 30, "the second colour is held off alone");

    for (const char *nothing : {"mixer/8/hue", "mixer/-1/hue", "mixer/0", "mixer/0/variance", "mixer/0/hue/more",
                                "grading/4/hue", "grading/0", "grading/mix", "grading/blending/0",
                                "pointColor/2/hue", "pointColor/0/tone", "pointColor/0", "pointColor/x/hue"}) {
        shown = edited;
        check(!AdjustmentTable::holdOff(shown, neutral, QString::fromLatin1(nothing)), std::string(nothing) + " names nothing");
        check(shown.mixerHue == edited.mixerHue && shown.gradingHue == edited.gradingHue &&
              shown.gradingBlending == 80 && shown.pointColor.points[1].hueShift == -60,
              std::string(nothing) + " changes nothing");
    }
}

} // namespace

int main()
{
    try {
        everyRangeHolds();
        eachNameReachesItsOwnField();
        whatItAnswers();
        decimalsAndSwitches();
        holdOffTakesOutWhatItNames();
        holdOffReachesTheColourPanels();
    } catch (const std::exception &error) {
        std::cerr << "FAILED: " << error.what() << '\n';
        return 1;
    }
    std::cout << "adjustment table: all passed\n";
    return 0;
}
