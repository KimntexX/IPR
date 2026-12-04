#include "FrameSpool.h"
#include "Types.h"

bool FrameSpool::write(const ipr::Image &image, quint64 &written, const std::function<bool()> &cancelled)
{
    if (!m_file.open(QIODevice::WriteOnly | QIODevice::Truncate))
        return false;
    const qint64 rowBytes = qint64(image.width()) * qint64(image.pixelBytes());
    for (int y = 0; y < image.height(); ++y) {
        if (cancelled && y % 16 == 0 && cancelled())
            return false;
        if (m_file.write(reinterpret_cast<const char *>(image.row<unsigned char>(y)), rowBytes) != rowBytes)
            return false; // a full disk shows here
    }
    if (!m_file.flush())   // what the buffer still held: closing would ignore its failure
        return false;
    m_file.close();
    if (m_file.error() != QFile::NoError || !m_file.open(QIODevice::ReadOnly))
        return false;
    written += quint64(image.height()) * quint64(rowBytes);
    return true;
}

bool FrameSpool::read(const ipr::Size &size, ipr::Depth depth, int channels, int row, int rows, ipr::Image &band)
{
    band = ipr::Image::create({size.width, rows}, depth, channels);
    const qint64 rowBytes = qint64(size.width) * qint64(band.pixelBytes());
    if (!m_file.seek(qint64(row) * rowBytes))
        return false;
    for (int y = 0; y < rows; ++y)
        if (m_file.read(reinterpret_cast<char *>(band.mutableRow<unsigned char>(y)), rowBytes) != rowBytes)
            return false;
    return true;
}

void FrameSpool::remove()
{
    m_file.close();
    m_file.remove();
}
