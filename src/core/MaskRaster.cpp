#include "MaskRaster.h"
#include "Parallel.h"

#include <QtEndian>
#include <algorithm>
#include <cmath>

namespace MaskRaster {
namespace {
constexpr qsizetype runSize = 8;
constexpr qsizetype maxBytes = 2 * 1024 * 1024;
constexpr quint32 inclusion = quint32(1) << 31;
constexpr qint64 maxArea = 128 * 1024 * 1024;

qint64 area(const QRect &bounds)
{
    return qint64(bounds.width()) * bounds.height();
}
}

bool valid(const Correction &c)
{
    if (c.source.isEmpty() || c.bounds.isEmpty() || c.bounds.x() < 0 || c.bounds.y() < 0 ||
        qint64(c.bounds.x()) + c.bounds.width() > c.source.width() ||
        qint64(c.bounds.y()) + c.bounds.height() > c.source.height() ||
        area(c.bounds) > maxArea || c.runs.isEmpty() || c.runs.size() > maxBytes || c.runs.size() % runSize)
        return false;
    quint32 end = 0;
    for (qsizetype i = 0; i < c.runs.size(); i += runSize) {
        const auto offset = qFromBigEndian<quint32>(c.runs.constData() + i);
        const auto length = qFromBigEndian<quint32>(c.runs.constData() + i + 4) & ~inclusion;
        if (!length || offset < end || quint64(offset) + length > quint64(area(c.bounds)))
            return false;
        end = offset + length;
    }
    return true;
}

Correction difference(const ipr::Size &source, const std::vector<std::uint8_t> &guide,
                      const std::vector<std::uint8_t> &refined)
{
    if (source.empty() || qint64(source.width) * source.height != qint64(guide.size()) ||
        guide.size() != refined.size())
        return {};
    int left = source.width, right = 0, top = source.height, bottom = 0;
    for (int y = 0; y < source.height; ++y) {
        const size_t row = size_t(y) * source.width;
        for (int x = 0; x < source.width; ++x) {
            if (guide[row + x] != refined[row + x]) {
                left = std::min(left, x); right = std::max(right, x + 1);
                top = std::min(top, y); bottom = std::max(bottom, y + 1);
            }
        }
    }
    if (left >= right || top >= bottom)
        return {};
    Correction result{QSize(source.width, source.height), QRect(left, top, right - left, bottom - top), {}};
    if (area(result.bounds) > maxArea)
        return {};
    for (int y = top; y < bottom; ++y) {
        const size_t row = size_t(y) * source.width;
        int x = left;
        while (x < right) {
            if (guide[row + x] == refined[row + x]) {
                ++x;
                continue;
            }
            const int first = x;
            const auto label = refined[row + x];
            do {
                ++x;
            } while (x < right && guide[row + x] != refined[row + x] && refined[row + x] == label);
            if (result.runs.size() >= maxBytes)
                return {};
            char run[runSize];
            qToBigEndian<quint32>(quint32(y - top) * result.bounds.width() + first - left, run);
            qToBigEndian<quint32>(quint32(x - first) | (label ? inclusion : 0), run + 4);
            result.runs.append(run, runSize);
        }
    }
    return result;
}

void apply(const Correction &c, const ipr::Matrix33d &transform, ipr::Image &coverage)
{
    if (coverage.empty() || !valid(c))
        return;
    if (coverage.width() == c.source.width() && coverage.height() == c.source.height() &&
        transform == ipr::Matrix33d::identity()) {
        const int stride = c.bounds.width();
        for (qsizetype i = 0; i < c.runs.size(); i += runSize) {
            int offset = int(qFromBigEndian<quint32>(c.runs.constData() + i));
            const auto packet = qFromBigEndian<quint32>(c.runs.constData() + i + 4);
            int remaining = int(packet & ~inclusion);
            while (remaining > 0) {
                const int first = offset % stride;
                const int count = std::min(remaining, stride - first);
                auto row = coverage.mutableRow<float>(c.bounds.y() + offset / stride);
                std::fill_n(row + c.bounds.x() + first, count, packet & inclusion ? 1.0f : 0.0f);
                offset += count;
                remaining -= count;
            }
        }
        return;
    }
    QByteArray labels(area(c.bounds), '\0');
    auto pixels = labels.data();
    for (qsizetype i = 0; i < c.runs.size(); i += runSize) {
        const auto offset = qFromBigEndian<quint32>(c.runs.constData() + i);
        const auto packet = qFromBigEndian<quint32>(c.runs.constData() + i + 4);
        std::fill_n(pixels + offset, packet & ~inclusion, (packet & inclusion) ? char(2) : char(1));
    }
    const auto data = labels.constData();
    const int width = coverage.width(), height = coverage.height();
    ipr::parallelRows(height, [&](int first, int last) {
        for (int y = first; y < last; ++y) {
            auto row = coverage.mutableRow<float>(y);
            const double v = (y + .5) / height;
            for (int x = 0; x < width; ++x) {
                const double u = (x + .5) / width;
                const auto point = transform * ipr::Vec3d(u, v, 1);
                if (point[2] <= 0)
                    continue;
                const double xx = c.source.width() * point[0] / point[2] - c.bounds.x();
                const double yy = c.source.height() * point[1] / point[2] - c.bounds.y();
                if (!(xx >= 0 && yy >= 0 && xx < c.bounds.width() && yy < c.bounds.height()))
                    continue;
                const char label = data[qsizetype(yy) * c.bounds.width() + qsizetype(xx)];
                if (label)
                    row[x] = label == 2 ? 1.0f : 0.0f;
            }
        }
    });
}

} // namespace MaskRaster
