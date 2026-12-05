#ifndef IPR_PROFILES_LENSFUNPROFILES_H
#define IPR_PROFILES_LENSFUNPROFILES_H

#include "CameraProfileEngine.h"

#include <QString>

// Lensfun's calibrations as lens profiles of IPR. A photo's camera and lens are copied once from the
// installed database into a small .lensfun file, which the recipe then names and fingerprints like an
// .lcp: the photo keeps its correction when the database changes, and the file serves every focal
// length and aperture of the lens.
namespace LensfunProfiles {

// The profile of this lens on this camera, written at its first use; empty when the database is not
// installed or does not know the lens.
QString profileFor(const QString &cameraMake, const QString &cameraModel,
                   const QString &lensMake, const QString &lensModel);

bool isProfile(const QString &path);
bool matchesLens(const QString &path, const QString &cameraMake, const QString &cameraModel,
                 const QString &lensMake, const QString &lensModel);
// As CameraProfileEngine::applyLcp, which calls it for these files.
bool apply(const QString &path, ipr::Image &linearRgb, const CameraProfileEngine::CaptureSettings &capture,
           QString *error, const CameraProfileEngine::LcpRenderOptions &options,
           CameraProfileEngine::LcpApplied *applied);

} // namespace LensfunProfiles

#endif // IPR_PROFILES_LENSFUNPROFILES_H
