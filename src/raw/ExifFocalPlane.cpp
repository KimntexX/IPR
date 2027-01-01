#include "ExifFocalPlane.h"

#include <libraw/libraw.h>

#include <cmath>
#include <cstdint>
#include <array>

namespace ExifFocalPlane {
namespace {

constexpr int ShortType = 3;      // TIFF int16u
constexpr int LongType = 4;       // TIFF int32u
constexpr int RationalType = 5;   // two int32u
constexpr unsigned int LittleEndian = 0x4949;   // "II"
constexpr double Tolerance = 0.04;

std::uint32_t decode(const unsigned char *bytes, int size, bool little)
{
    std::uint32_t value = 0;
    for (int i = 0; i < size; ++i)
        value |= std::uint32_t(bytes[little ? i : size - 1 - i]) << (8 * i);
    return value;
}

// Reads `size` bytes at the stream's position, then puts the stream back.
bool readBytes(LibRaw_abstract_datastream *input, unsigned char *bytes, int size)
{
    const INT64 position = input->tell();
    const int read = input->read(bytes, 1, size);
    input->seek(position, SEEK_SET);
    return read == size;
}

} // namespace

void read(void *context, int tag, int type, int count, unsigned int order, void *stream, long long)
{
    auto *capture = static_cast<Capture *>(context);
    auto *input = static_cast<LibRaw_abstract_datastream *>(stream);
    if (!capture || !input || count < 1)
        return;
    const bool little = order == LittleEndian;
    unsigned char bytes[8] = {};
    // LibRaw may set bits above the tag number for the directory it reads.
    switch (tag & 0xffff) {
    case XResolutionTag:
        if (type == RationalType && capture->xResolution == 0.0 && readBytes(input, bytes, 8)) {
            const std::uint32_t numerator = decode(bytes, 4, little), denominator = decode(bytes + 4, 4, little);
            if (denominator != 0)
                capture->xResolution = double(numerator) / double(denominator);
        }
        break;
    case ResolutionUnitTag:
        if (type == ShortType && capture->resolutionUnit == 0 && readBytes(input, bytes, 2))
            capture->resolutionUnit = int(decode(bytes, 2, little));
        break;
    case PixelXDimensionTag:
        if (capture->pixelWidth == 0 && (type == ShortType || type == LongType) &&
            readBytes(input, bytes, type == ShortType ? 2 : 4))
            capture->pixelWidth = int(decode(bytes, type == ShortType ? 2 : 4, little));
        break;
    default:
        break;
    }
}

double widthMm(const Capture &capture)
{
    const double unitMm = capture.resolutionUnit == 2 ? 25.4 : capture.resolutionUnit == 3 ? 10.0 : 0.0;
    if (unitMm == 0.0 || capture.pixelWidth <= 0 || !(capture.xResolution > 0.0))
        return 0.0;
    const double width = capture.pixelWidth / capture.xResolution * unitMm;
    // Beyond medium format or below a phone sensor, the tags do not describe this image.
    return width >= 4.0 && width <= 60.0 ? width : 0.0;
}

double standardWidthMm(double measuredMm, bool canon)
{
    if (!(measuredMm > 0.0))
        return 0.0;
    // Static arrays: an initializer_list chosen by ?: would point to a temporary
    // array gone at the end of that statement (GCC read freed memory there).
    static constexpr std::array<double, 3> CanonFormats{36.0, 28.7, 22.3};
    static constexpr std::array<double, 5> OtherFormats{36.0, 28.7, 23.6, 17.3, 13.2};
    const double *begin = canon ? CanonFormats.data() : OtherFormats.data();
    const double *end = begin + (canon ? CanonFormats.size() : OtherFormats.size());
    double nearest = 0.0;
    for (const double *format = begin; format != end; ++format)
        if (nearest == 0.0 || std::abs(measuredMm - *format) < std::abs(measuredMm - nearest))
            nearest = *format;
    return std::abs(measuredMm - nearest) <= Tolerance * nearest ? nearest : measuredMm;
}

} // namespace ExifFocalPlane
