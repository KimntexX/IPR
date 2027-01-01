#ifndef IPR_CORE_MASKRASTER_H
#define IPR_CORE_MASKRASTER_H

#include "Image.h"
#include <QByteArray>
#include <QRect>
#include <QSize>
#include <cstdint>
#include <vector>

namespace MaskRaster {

struct Correction
{
    QSize source;
    QRect bounds;
    QByteArray runs;

    bool operator==(const Correction &other) const
    {
        return source == other.source && bounds == other.bounds && runs == other.runs;
    }
};

bool valid(const Correction &correction);
Correction difference(const ipr::Size &source, const std::vector<std::uint8_t> &guide,
                      const std::vector<std::uint8_t> &refined);
// Apply explicit inclusions/exclusions through a normalized canvas-to-source map.
void apply(const Correction &correction, const ipr::Matrix33d &canvasToSource, ipr::Image &coverage);

} // namespace MaskRaster
#endif // IPR_CORE_MASKRASTER_H
