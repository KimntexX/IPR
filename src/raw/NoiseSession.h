#ifndef IPR_RAW_NOISESESSION_H
#define IPR_RAW_NOISESESSION_H

#include <QString>
#include <QStringList>

#include <array>
#include <functional>
#include <optional>
#include <vector>

// The pairing plan of a qualification session, before any pixel is measured (paired-cfa-v1,
// protocole-bruit.md): the C++ port of Codex's tests/noise_bench/session.py, checked against
// tests/fixtures/noise-session-parity-v1.json. The RAW files of one camera and RAW mode are sorted
// into darks and flats per ISO, paired in acquisition order, and the last dark pair and the middle
// flat level are reserved; every file left out carries the reason of the report.
namespace NoiseSession {

// A positive EXIF rational, kept reduced.
struct Rational
{
    quint64 numerator = 0;
    quint64 denominator = 1;
    friend bool operator==(const Rational &a, const Rational &b)
    {
        return a.numerator * b.denominator == b.numerator * a.denominator;
    }
    friend bool operator!=(const Rational &a, const Rational &b) { return !(a == b); }
    friend bool operator<(const Rational &a, const Rational &b)
    {
        return a.numerator * b.denominator < b.numerator * a.denominator;
    }
};

// What the decoder tells of one RAW file; an absent field is a missing one.
struct Capture
{
    QString name;
    QString sha256;
    std::optional<int> iso;
    std::optional<qint64> sequence;            // acquisition order
    QString make, model, format, mode, bayer;  // format: CR2, CR3, ...; mode: raw, c-raw
    std::optional<std::array<int, 2>> dimensions;       // visible height, width
    std::optional<std::array<double, 4>> black, white;  // DN per Bayer position
    std::optional<std::array<qint64, 2>> shutter, aperture;
    std::optional<std::array<double, 4>> signal;        // mean above black, to tell darks from flats
    QString role;                                       // "", "dark" or "flat"; anything else is invalid
};

struct FileRow
{
    QString name;
    QString sha256;
    std::optional<int> iso;
    QString role = QStringLiteral("excluded");   // dark_fit, dark_reserved, flat_fit, flat_reserved, excluded
    QString reason;                              // why it was excluded
};

struct Pair
{
    Rational shutter;
    QString first, second;
};

struct Level
{
    Rational shutter;
    std::vector<Pair> pairs;
};

struct IsoPlan
{
    int iso = 0;
    QStringList reasons;   // why this ISO cannot be qualified yet, in the report's words
    std::vector<Pair> darkFit, darkReserved;
    std::vector<Level> flatFit, flatReserved;
};

struct Plan
{
    QString reason;                // set when no ISO can even be planned
    std::vector<FileRow> files;    // by name
    std::vector<IsoPlan> isos;     // by ISO
};

Plan plan(const std::vector<Capture> &captures);

// The RAW files of a folder, not of its subfolders, by name: absolute paths.
QStringList rawFiles(const QString &folder);

// The RAW files of a folder (not its subfolders), hashed, their metadata from `read` (nullopt for
// a file it cannot read), then planned.
Plan planFolder(const QString &folder, const std::function<std::optional<Capture>(const QString &path)> &read);

} // namespace NoiseSession

#endif // IPR_RAW_NOISESESSION_H
