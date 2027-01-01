#ifndef IPR_PROFILES_AUTOWHITEBALANCE_H
#define IPR_PROFILES_AUTOWHITEBALANCE_H

#include "CameraProfileEngine.h"
#include "Image.h"
#include "Types.h"

#include <QString>

#include <optional>

// The Auto button of the white balance: one estimate from the photo, written into the
// temperature and tint sliders, which stay the user's to adjust. It works on the camera
// signal of a RAW (the as-shot balanced cameraRgb of the DCP context) and inverts the
// renderer's own white balance model, so the result renders the estimated grey neutral.
namespace AutoWhiteBalance {

struct Result
{
    int temperature = 0;
    int tint = 0;
};

// The colour of the scene's greys in the camera signal, relative to green (G = 1): the
// weighted mean of the near-neutral pixels, found by narrowing a chromaticity window
// around the as-shot neutral. Clipped, dark and non-finite pixels are ignored. Empty when
// too few pixels are close enough to grey to tell (a scene of saturated colours).
std::optional<ipr::Vec3d> sceneNeutral(const ipr::Image &cameraRgb);

// The temperature and tint whose gains bring that neutral to grey, within the slider
// ranges (2000-50000 K, tint -150..150). Empty, with error, when the profile cannot give
// gains.
std::optional<Result> settingsFor(const CameraProfileEngine::DcpWorkingContext &context,
                                  const ipr::Vec3d &neutral, QString *error = nullptr);

// Both steps on the context's camera signal; the error is a message for the user.
std::optional<Result> estimate(const CameraProfileEngine::DcpWorkingContext &context,
                               QString *error = nullptr);

} // namespace AutoWhiteBalance

#endif // IPR_PROFILES_AUTOWHITEBALANCE_H
