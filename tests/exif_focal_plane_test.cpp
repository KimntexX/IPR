#include "ExifFocalPlane.h"

#include <libraw/libraw.h>

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <iostream>
#include <vector>

namespace {

bool check(bool condition, const char *message)
{
    if (condition)
        return true;
    std::cerr << "FAILED: " << message << '\n';
    return false;
}

bool approximately(double a, double b, double tolerance = 0.01) { return std::abs(a - b) <= tolerance; }

void put(std::vector<unsigned char> &bytes, std::uint32_t value, int size, bool little)
{
    for (int i = 0; i < size; ++i)
        bytes.push_back(little ? (value >> (8 * i)) & 0xff : (value >> (8 * (size - 1 - i))) & 0xff);
}

} // namespace

int main()
{
    using namespace ExifFocalPlane;

    // Values read in the test corpus: EOS R6 Mark III CR3 (6V1A0032), EOS 60D CR2 (IMG_7217),
    // EOS R7 CR3 (7Y6A7599), all with FocalPlaneResolutionUnit = 2 (inch).
    const Capture r6{4922.2065063649225, 2, 6960};
    const Capture sixtyD{5728.176795580111, 2, 5184};
    const Capture r7{7936.145952109464, 2, 6960};
    if (!check(approximately(widthMm(r6), 35.92) && approximately(widthMm(sixtyD), 22.99) && approximately(widthMm(r7), 22.28),
               "the recorded width comes from the focal plane resolution")) return 1;
    if (!check(standardWidthMm(widthMm(r6), true) == 36.0,
               "the R6 Mark III is full frame, whatever LibRaw's format says")) return 1;
    if (!check(standardWidthMm(widthMm(sixtyD), true) == 22.3 && standardWidthMm(widthMm(r7), true) == 22.3,
               "the 60D's coarse 22.99 mm and the R7 are Canon APS-C (22.3 mm)")) return 1;
    // A 1.6x crop mode records about 4,350 px at the same resolution.
    const Capture crop{4922.2065063649225, 2, 4352};
    if (!check(standardWidthMm(widthMm(crop), true) == 22.3, "the R6 Mark III's crop mode is APS-C")) return 1;
    if (!check(standardWidthMm(23.5, false) == 23.6 && standardWidthMm(17.4, false) == 17.3,
               "other makes snap to their own formats")) return 1;
    if (!check(standardWidthMm(43.8, true) == 43.8 && standardWidthMm(0.0, true) == 0.0,
               "a width far from every format is kept as measured")) return 1;
    if (!check(widthMm({100.0, 3, 2400}) == 0.0 && widthMm({100.0, 3, 240}) == 24.0,
               "centimetres are understood and implausible widths refused")) return 1;
    if (!check(widthMm({}) == 0.0 && widthMm({4922.2, 0, 6960}) == 0.0 && widthMm({0.0, 2, 6960}) == 0.0,
               "a missing tag gives no width")) return 1;

    // The callback, in both byte orders, through LibRaw's stream.
    for (const bool little : {true, false}) {
        const unsigned int order = little ? 0x4949 : 0x4d4d;
        std::vector<unsigned char> rational(16, 0xab);
        put(rational, 3150212u, 4, little);   // 4922.20625 = 3150212 / 640
        put(rational, 640u, 4, little);
        std::vector<unsigned char> unit;
        put(unit, 2u, 2, little);
        std::vector<unsigned char> width;
        put(width, 6960u, 4, little);
        Capture capture;
        LibRaw_buffer_datastream resolutionStream(rational.data(), rational.size());
        resolutionStream.seek(16, SEEK_SET);
        // LibRaw may set bits above the tag number for the directory it reads.
        read(&capture, XResolutionTag | 0x20000, 5, 1, order, &resolutionStream, 0);
        if (!check(resolutionStream.tell() == 16, "the callback leaves the stream where LibRaw had it")) return 1;
        LibRaw_buffer_datastream unitStream(unit.data(), unit.size());
        read(&capture, ResolutionUnitTag, 3, 1, order, &unitStream, 0);
        LibRaw_buffer_datastream widthStream(width.data(), width.size());
        read(&capture, PixelXDimensionTag, 4, 1, order, &widthStream, 0);
        if (!check(approximately(capture.xResolution, 4922.20625, 1e-9) && capture.resolutionUnit == 2 &&
                       capture.pixelWidth == 6960,
                   "the callback reads the three tags in the file's byte order")) return 1;
        std::vector<unsigned char> other;
        put(other, 160u, 4, little);
        LibRaw_buffer_datastream otherStream(other.data(), other.size());
        read(&capture, PixelXDimensionTag, 4, 1, order, &otherStream, 0);
        if (!check(capture.pixelWidth == 6960, "the first value of a tag is kept (the thumbnail's comes later)"))
            return 1;
        read(nullptr, PixelXDimensionTag, 4, 1, order, &otherStream, 0);
        read(&capture, PixelXDimensionTag, 4, 1, order, nullptr, 0);
    }
    std::cout << "exif focal plane tests passed\n";
    return 0;
}
