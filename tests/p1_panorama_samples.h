#ifndef IPR_TESTS_P1_PANORAMA_SAMPLES_H
#define IPR_TESTS_P1_PANORAMA_SAMPLES_H

#include <QFile>
#include <QImage>
#include <QtEndian>
#include <vector>

namespace P1Panorama {

// Sample buffer used by the P1 bench. Two LE u32 dimensions, then LE RGB words.
inline bool writeSamples(const QImage &image, const QString &path)
{
    if (image.isNull() || image.format() != QImage::Format_RGBA64)
        return false;
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::NewOnly))
        return false;
    const quint32 size[] = {qToLittleEndian(quint32(image.width())),
                            qToLittleEndian(quint32(image.height()))};
    if (file.write(reinterpret_cast<const char *>(size), sizeof(size)) != sizeof(size))
        return false;
    std::vector<quint16> row(size_t(image.width()) * 3);
    const qint64 bytes = qint64(row.size() * sizeof(row.front()));
    for (int y = 0; y < image.height(); ++y) {
        const auto *pixels = reinterpret_cast<const QRgba64 *>(image.constScanLine(y));
        for (int x = 0; x < image.width(); ++x) {
            const size_t start = size_t(x) * 3;
            row[start] = qToLittleEndian(pixels[x].red());
            row[start + 1] = qToLittleEndian(pixels[x].green());
            row[start + 2] = qToLittleEndian(pixels[x].blue());
        }
        if (file.write(reinterpret_cast<const char *>(row.data()), bytes) != bytes)
            return false;
    }
    return file.flush();
}

} // namespace P1Panorama

#endif // IPR_TESTS_P1_PANORAMA_SAMPLES_H
