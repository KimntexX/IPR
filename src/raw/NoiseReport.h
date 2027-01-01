#ifndef IPR_RAW_NOISEREPORT_H
#define IPR_RAW_NOISEREPORT_H

#include "NoiseQualification.h"

#include <QByteArray>
#include <QString>
#include <QStringList>

#include <array>
#include <optional>
#include <vector>

// The local report of a camera qualification (packaging/noise-qualification-v1.schema.json) and
// the public contribution drawn from it (packaging/noise-contribution-v1.schema.json, for the form
// of issue #35). The report keeps the names and digests of the RAW files; the contribution keeps
// only the camera, its RAW mode and the qualified laws.
namespace NoiseReport {

struct Camera
{
    QString make;
    QString model;
    QString firmware;   // empty: unknown
};

struct Raw
{
    QString format;     // CR2, CR3, ARW, NEF, DNG, RAF, ORF, RW2
    QString mode;       // raw, c-raw
    QString bayer;      // RGGB, BGGR, GRBG, GBRG
    int bits = 0;
    int visibleWidth = 0;
    int visibleHeight = 0;
};

// A RAW file of the session and the part it played.
struct Input
{
    QString name;       // file name only, never a path
    QString sha256;
    std::optional<int> iso;
    QString role;       // dark_fit, dark_reserved, flat_fit, flat_reserved, excluded
    QString reason;     // why it was excluded, empty otherwise
};

struct QualifiedIso
{
    int iso = 0;
    int white = 0;
    int darkPairsFit = 0, darkPairsReserved = 0;
    int flatLevelsFit = 0, flatLevelsReserved = 0;
    std::array<NoiseQualification::Law, 4> positions{};   // raster order of the 2x2 CFA cell
};

struct RejectedIso
{
    int iso = 0;
    QStringList reasons;
};

struct Report
{
    QString measuredAtUtc;   // ISO 8601, ending in Z
    QString status;          // qualified, partial, rejected, cancelled
    Camera camera;
    Raw raw;
    std::vector<Input> input;
    std::vector<RejectedIso> rejected;
    std::vector<QualifiedIso> qualified;
};

// The status the qualified and rejected ISOs give a finished session.
QString statusOf(const Report &report);

// Reads a report; nullopt with a reason on an unknown kind or version, a missing or malformed
// field, a value outside the schema, or a status that contradicts the ISO lists.
std::optional<Report> parse(const QByteArray &json, QString *reason);
QByteArray write(const Report &report);

// The public contribution: camera, mode and qualified ISOs; empty when no ISO is qualified.
QByteArray contribution(const Report &report);

} // namespace NoiseReport

#endif // IPR_RAW_NOISEREPORT_H
