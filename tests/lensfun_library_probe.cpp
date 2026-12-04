// What the Lensfun library itself computes, for tests/check_lensfun_library.py. Not part of IPR's
// build: compiled against the library at the commit config/lensfun-database.json names.
//
//   lensfun_library_probe DATABASE_FOLDER WIDTH HEIGHT
//
// For every rectilinear lens of the database, on a sensor of its own crop factor and on one half as
// large again, at three focal lengths: one line for the lens and the capture, then, at eight radii of
// the corrected photo, where green, red and blue are read and the gain of the vignetting.
#include <lensfun.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

int main(int argc, char **argv)
{
    if (argc < 4) return 2;
    const int width = std::atoi(argv[2]), height = std::atoi(argv[3]);
    lfDatabase database;
    if (database.Load(argv[1]) != LF_NO_ERROR) return 1;
    const double cornerX = width - 1, cornerY = height - 1;
    for (const lfLens *const *entry = database.GetLenses(); entry && *entry; ++entry) {
        const lfLens &lens = **entry;
        if (lens.Type != LF_RECTILINEAR) continue;
        // Around the measured focal lengths, not on them alone: interpolation is half of the matter.
        const double low = lens.MinFocal, high = std::max(lens.MaxFocal, lens.MinFocal);
        for (const double crop : {double(lens.CropFactor), 1.5 * lens.CropFactor})
            for (const double part : {0.0, 0.37, 1.0}) {
                const float focal = float(low + part * (high - low));
                const float aperture = std::max(lens.MinAperture, 1.0f) * 1.5f, distance = 12.0f;
                if (!(focal > 0) || (part > 0 && high == low)) continue;
                lfModifier modifier(&lens, focal, float(crop), width, height, LF_PF_F32, false);
                modifier.EnableDistortionCorrection();
                modifier.EnableTCACorrection();
                modifier.EnableVignettingCorrection(aperture, distance);
                std::printf("lens\t%s\t%s\t%s\t%.9g\t%.9g\t%.9g\t%.9g\t%.9g\n", lf_mlstr_get(lens.Maker), lf_mlstr_get(lens.Model),
                            lens.Mounts && lens.Mounts[0] ? lens.Mounts[0] : "", lens.CropFactor, crop, focal, aperture, distance);
                for (int step = 1; step <= 8; ++step) {
                    const double part8 = step / 8.0;
                    const float x = float(cornerX / 2 + part8 * cornerX / 2), y = float(cornerY / 2 + part8 * cornerY / 2);
                    float read[6] = {x, y, x, y, x, y};
                    modifier.ApplySubpixelGeometryDistortion(x, y, 1, 1, read);
                    float pixel[3] = {1, 1, 1};
                    modifier.ApplyColorModification(pixel, x, y, 1, 1, LF_CR_3(RED, GREEN, BLUE), 0);
                    std::printf("%.9g\t%.9g\t%.9g\t%.9g\t%.9g\t%.9g\t%.9g\t%.9g\t%.9g\n", x, y, read[2], read[3], read[0], read[1],
                                read[4], read[5], pixel[1]);
                }
            }
    }
    return 0;
}
