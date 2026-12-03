#include "NoiseAssistant.h"
#include "RawDecoder.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include <cstdint>
#include <iostream>

namespace {

template<typename T, size_t Size>
QJsonValue values(const std::optional<std::array<T, Size>> &value)
{
    if (!value)
        return QJsonValue::Null;
    QJsonArray result;
    for (const T member : *value)
        result.append(double(member));
    return result;
}

QJsonObject describe(const QString &path)
{
    QFile file(path);
    QCryptographicHash hash(QCryptographicHash::Sha256);
    const bool hashed = file.open(QIODevice::ReadOnly) && hash.addData(&file);
    file.close();
    QJsonObject row{{"path", path}, {"name", QFileInfo(path).fileName()},
                    {"sha256", hashed ? QString::fromLatin1(hash.result().toHex()) : QString()}};
    QString error;
    const auto reading = RawDecoder::readSensor(path, &error);
    if (!reading) {
        row.insert("read_error", error);
        return row;
    }
    const NoiseSession::Capture c = NoiseAssistant::capture(*reading);
    row.insert("make", c.make);
    row.insert("model", c.model);
    row.insert("format", c.format);
    row.insert("mode", c.mode);
    row.insert("bayer", c.bayer);
    row.insert("iso", c.iso ? QJsonValue(*c.iso) : QJsonValue(QJsonValue::Null));
    row.insert("sequence", c.sequence ? QJsonValue(*c.sequence) : QJsonValue(QJsonValue::Null));
    row.insert("dimensions_hw", values(c.dimensions));
    row.insert("black_dn", values(c.black));
    row.insert("white_dn", values(c.white));
    row.insert("shutter", values(c.shutter));
    row.insert("aperture", values(c.aperture));
    row.insert("signal_dn", values(c.signal));
    return row;
}

bool dumpMosaic(const QString &path, const QString &destination)
{
    static_assert(Q_BYTE_ORDER == Q_LITTLE_ENDIAN);
    QString error;
    const auto reading = RawDecoder::readSensor(path, &error);
    if (!reading) {
        std::cerr << error.toStdString() << '\n';
        return false;
    }
    const ipr::Image &mosaic = reading->input.mosaic;
    if (mosaic.empty() || mosaic.depth() != ipr::Depth::U16 || mosaic.channels() != 1)
        return false;
    QFile out(destination);
    if (!out.open(QIODevice::WriteOnly | QIODevice::NewOnly))
        return false;
    const qint64 length = qint64(mosaic.width()) * sizeof(std::uint16_t);
    for (int y = 0; y < mosaic.height(); ++y)
        if (out.write(reinterpret_cast<const char *>(mosaic.row<std::uint16_t>(y)), length) != length)
            return false;
    return out.flush();
}

} // namespace

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    const QStringList args = app.arguments();
    if (args.size() == 4 && args[1] == QStringLiteral("mosaic"))
        return dumpMosaic(args[2], args[3]) ? 0 : 1;
    if (args.size() >= 4 && args[1] == QStringLiteral("metadata")) {
        QJsonArray captures;
        for (const QString &directory : args.mid(3))
            for (const QString &path : NoiseSession::rawFiles(directory))
                captures.append(describe(path));
        QFile out(args[2]);
        if (!out.open(QIODevice::WriteOnly | QIODevice::NewOnly))
            return 1;
        const auto json = QJsonDocument(captures).toJson();
        return out.write(json) == json.size() && out.flush() ? 0 : 1;
    }
    std::cerr << "usage: iprNoiseThresholdProbe metadata <new.json> <folder...> | mosaic <RAW> <new.u16>\n";
    return 2;
}
