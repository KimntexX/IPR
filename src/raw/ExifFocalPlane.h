#ifndef IPR_RAW_EXIFFOCALPLANE_H
#define IPR_RAW_EXIFFOCALPLANE_H

// The width of the recorded image on the sensor, from the standard EXIF tags
// FocalPlaneXResolution (0xA20E), FocalPlaneResolutionUnit (0xA210) and
// PixelXDimension (0xA002). It sets the scale of the lens corrections (LCP)
// when the profile gives no focal length in pixels. LibRaw does not expose
// these tags, and its sensor format can be wrong: on the EOS R6 Mark III it
// reports APS-C, which made IPR take 22.3 mm for a 36 mm sensor (Codex,
// 30 November 2026, against Lightroom on 6V1A0032). A crop mode records a
// narrower image at the same resolution, so its width follows.
namespace ExifFocalPlane {

constexpr int XResolutionTag = 0xA20E;
constexpr int ResolutionUnitTag = 0xA210;
constexpr int PixelXDimensionTag = 0xA002;

// What LibRaw's EXIF callback collected (first value of each tag).
struct Capture
{
    double xResolution = 0.0;   // pixels per unit
    int resolutionUnit = 0;     // 2 inch, 3 centimetre (EXIF)
    int pixelWidth = 0;
};

// LibRaw EXIF callback (LibRaw::set_exifparser_handler); `context` is a Capture and
// `stream` LibRaw's datastream, positioned on the value. Leaves the stream in place.
void read(void *context, int tag, int type, int count, unsigned int order, void *stream, long long base);

// Width of the recorded image, in millimetres; 0 when a tag is missing or implausible.
double widthMm(const Capture &capture);

// The standard format a measured width stands for, when it lies within 4 % of it:
// the measure is coarse on some bodies (22.99 mm on the 60D's 22.3 mm sensor), and
// the formats are what the lens profiles are made for. The measure itself otherwise.
// Canon's APS-C is 22.3 mm, the others' 23.6 mm.
double standardWidthMm(double measuredMm, bool canon);

} // namespace ExifFocalPlane

#endif // IPR_RAW_EXIFFOCALPLANE_H
