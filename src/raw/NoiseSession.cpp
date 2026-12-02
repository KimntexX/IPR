#include "NoiseSession.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QSet>

#include <algorithm>
#include <cmath>
#include <numeric>
#include <set>
#include <tuple>

namespace NoiseSession {
namespace {

const QStringList Formats{QStringLiteral("CR2"), QStringLiteral("CR3"), QStringLiteral("ARW"), QStringLiteral("NEF"),
                          QStringLiteral("DNG"), QStringLiteral("RAF"), QStringLiteral("ORF"), QStringLiteral("RW2")};
const QStringList Modes{QStringLiteral("raw"), QStringLiteral("c-raw")};
const QStringList Bayers{QStringLiteral("RGGB"), QStringLiteral("BGGR"), QStringLiteral("GRBG"), QStringLiteral("GBRG")};
constexpr Rational DarkShutter{1, 200};
constexpr double DarkSignal = 20.0;   // DN after black: a role suggestion only

bool validIso(const std::optional<int> &iso)
{
    return iso && *iso >= 25 && *iso <= 409600;
}

bool fourFinite(const std::optional<std::array<double, 4>> &values)
{
    return values && std::all_of(values->begin(), values->end(),
                                 [](double v) { return std::isfinite(v) && std::abs(v) <= 65535.0; });
}

std::optional<Rational> positiveRational(const std::optional<std::array<qint64, 2>> &value)
{
    constexpr qint64 largest = 4294967295LL;
    if (!value || (*value)[0] < 1 || (*value)[0] > largest || (*value)[1] < 1 || (*value)[1] > largest)
        return std::nullopt;
    const auto divisor = std::gcd((*value)[0], (*value)[1]);
    return Rational{quint64((*value)[0] / divisor), quint64((*value)[1] / divisor)};
}

struct Metadata
{
    std::tuple<QString, QString, QString, QString, int, int, QString> identity;
    Rational shutter, aperture;
    qint64 sequence = 0;
    QString kind;   // dark, flat
    std::array<double, 4> white{};
};

// The canonical pairing fields of a capture, or the reason it is refused.
std::optional<Metadata> prepare(const Capture &capture, QString &reason)
{
    static const QRegularExpression fingerprint(QStringLiteral("^[a-f0-9]{64}$"));
    bool levels = fourFinite(capture.black) && fourFinite(capture.white);
    if (levels)
        for (size_t i = 0; i < 4; ++i)
            levels = levels && 0.0 <= (*capture.black)[i] && (*capture.black)[i] < (*capture.white)[i] &&
                     (*capture.white)[i] <= 65535.0;
    if (capture.make.trimmed().isEmpty() || capture.model.trimmed().isEmpty() || !Modes.contains(capture.mode) ||
        !Formats.contains(capture.format) || !fingerprint.match(capture.sha256).hasMatch() || !validIso(capture.iso) ||
        !capture.sequence || *capture.sequence < 0 || !levels ||
        !(capture.role.isEmpty() || capture.role == QStringLiteral("dark") || capture.role == QStringLiteral("flat"))) {
        reason = QStringLiteral("metadata_missing");
        return std::nullopt;
    }
    if (!Bayers.contains(capture.bayer) || !capture.dimensions || (*capture.dimensions)[0] < 4 || (*capture.dimensions)[1] < 4) {
        reason = QStringLiteral("mosaic_unsupported");
        return std::nullopt;
    }
    const auto shutter = positiveRational(capture.shutter);
    const auto aperture = positiveRational(capture.aperture);
    if (!shutter || !aperture) {
        reason = QStringLiteral("metadata_missing");
        return std::nullopt;
    }
    QString kind = capture.role;
    if (kind.isEmpty()) {
        if (!fourFinite(capture.signal)) {
            reason = QStringLiteral("metadata_missing");
            return std::nullopt;
        }
        double largest = 0.0;
        for (double value : *capture.signal) largest = std::max(largest, std::abs(value));
        kind = largest <= DarkSignal ? QStringLiteral("dark") : QStringLiteral("flat");
    }
    Metadata metadata;
    metadata.identity = {capture.make.trimmed().toCaseFolded(), capture.model.trimmed().toCaseFolded(), capture.format,
                         capture.mode, (*capture.dimensions)[0], (*capture.dimensions)[1], capture.bayer};
    metadata.shutter = *shutter;
    metadata.aperture = *aperture;
    metadata.sequence = *capture.sequence;
    metadata.kind = kind;
    metadata.white = *capture.white;
    return metadata;
}

struct Item
{
    FileRow *row;
    const Metadata *metadata;
};

void reject(FileRow &row, const QString &reason)
{
    row.role = QStringLiteral("excluded");
    row.reason = reason;
}

struct RawPair
{
    Rational shutter;
    FileRow *a, *b;
};

// Successive eligible exposures of one kind, paired in acquisition order.
std::vector<RawPair> pairKind(const std::vector<Item> &rows, const QString &kind)
{
    std::vector<Item> items;
    for (const Item &item : rows)
        if (item.metadata->kind == kind) items.push_back(item);
    std::vector<RawPair> pairs;
    std::optional<Rational> aperture;
    size_t i = 0;
    while (i + 1 < items.size()) {
        const Item &first = items[i], &second = items[i + 1];
        const Rational shutter = first.metadata->shutter, opening = first.metadata->aperture;
        bool changed = shutter != second.metadata->shutter || opening != second.metadata->aperture;
        if (changed && i + 2 < items.size()) {
            const Metadata &following = *items[i + 2].metadata;
            if (second.metadata->shutter == following.shutter && second.metadata->aperture == following.aperture) {
                // Preserve the next complete pair after an orphaned exposure.
                reject(*first.row, QStringLiteral("exposure_drift"));
                i += 1;
                continue;
            }
        }
        i += 2;
        if (kind == QStringLiteral("dark"))
            changed = changed || shutter != DarkShutter;
        else if (aperture)
            changed = changed || opening != *aperture;
        if (changed) {
            reject(*first.row, QStringLiteral("exposure_drift"));
            reject(*second.row, QStringLiteral("exposure_drift"));
            continue;
        }
        if (!aperture && kind == QStringLiteral("flat"))
            aperture = opening;
        pairs.push_back({shutter, first.row, second.row});
    }
    if (i < items.size())
        reject(*items[i].row, kind == QStringLiteral("dark") ? QStringLiteral("dark_count") : QStringLiteral("level_count"));
    return pairs;
}

Pair entry(const RawPair &pair, const QString &role)
{
    pair.a->role = pair.b->role = role;
    return {pair.shutter, pair.a->name, pair.b->name};
}

IsoPlan planIso(int iso, const std::vector<Item> &rows)
{
    IsoPlan plan;
    plan.iso = iso;
    // One white-level table per ISO; black may vary between captures and is subtracted per capture.
    for (const Item &item : rows)
        if (item.metadata->white != rows.front().metadata->white) {
            for (const Item &each : rows) reject(*each.row, QStringLiteral("different_camera_or_mode"));
            plan.reasons = {QStringLiteral("different_camera_or_mode")};
            return plan;
        }
    const std::vector<RawPair> darks = pairKind(rows, QStringLiteral("dark"));
    std::vector<RawPair> flats = pairKind(rows, QStringLiteral("flat"));
    std::stable_sort(flats.begin(), flats.end(), [](const RawPair &a, const RawPair &b) { return a.shutter < b.shutter; });
    std::vector<std::pair<Rational, std::vector<RawPair>>> levels;
    for (const RawPair &pair : flats) {
        if (levels.empty() || levels.back().first != pair.shutter) levels.push_back({pair.shutter, {}});
        levels.back().second.push_back(pair);
    }
    const bool reserveDark = darks.size() >= 2;
    std::optional<Rational> reservedLevel;
    if (levels.size() >= 3) reservedLevel = levels[(levels.size() - 1) / 2].first;
    for (size_t index = 0; index < darks.size(); ++index) {
        if (reserveDark && index + 1 == darks.size())
            plan.darkReserved.push_back(entry(darks[index], QStringLiteral("dark_reserved")));
        else
            plan.darkFit.push_back(entry(darks[index], QStringLiteral("dark_fit")));
    }
    for (const auto &[shutter, pairs] : levels) {
        const bool reserved = reservedLevel && shutter == *reservedLevel;
        Level level{shutter, {}};
        for (const RawPair &pair : pairs)
            level.pairs.push_back(entry(pair, reserved ? QStringLiteral("flat_reserved") : QStringLiteral("flat_fit")));
        (reserved ? plan.flatReserved : plan.flatFit).push_back(std::move(level));
    }
    if (plan.darkFit.size() < 3 || plan.darkReserved.empty())
        plan.reasons.append(QStringLiteral("dark_count"));
    if (plan.flatFit.size() < 6 || plan.flatReserved.empty())
        plan.reasons.append(QStringLiteral("level_count"));
    if (!plan.reasons.isEmpty() && std::any_of(rows.begin(), rows.end(), [](const Item &item) {
            return item.row->reason == QStringLiteral("exposure_drift");
        }))
        plan.reasons.append(QStringLiteral("exposure_drift"));
    return plan;
}

} // namespace

Plan plan(const std::vector<Capture> &captures)
{
    std::vector<const Capture *> byName;
    for (const Capture &capture : captures) byName.push_back(&capture);
    std::stable_sort(byName.begin(), byName.end(), [](const Capture *a, const Capture *b) { return a->name < b->name; });
    Plan result;
    result.files.reserve(byName.size());
    std::vector<Metadata> metadata;
    metadata.reserve(byName.size());
    std::vector<Item> valid;
    for (const Capture *capture : byName) {
        FileRow row;
        row.name = capture->name;
        row.sha256 = capture->sha256;
        if (validIso(capture->iso)) row.iso = capture->iso;
        result.files.push_back(row);
        QString reason;
        if (std::optional<Metadata> prepared = prepare(*capture, reason)) {
            metadata.push_back(std::move(*prepared));
            valid.push_back({&result.files.back(), &metadata.back()});
        } else {
            reject(result.files.back(), reason);
        }
    }
    std::stable_sort(valid.begin(), valid.end(), [](const Item &a, const Item &b) {
        return std::tie(a.metadata->sequence, a.row->name) < std::tie(b.metadata->sequence, b.row->name);
    });
    QSet<QString> fingerprints;
    std::vector<Item> eligible;
    for (const Item &item : valid) {
        if (fingerprints.contains(item.row->sha256)) {
            reject(*item.row, QStringLiteral("duplicate_input"));
        } else {
            fingerprints.insert(item.row->sha256);
            eligible.push_back(item);
        }
    }
    std::set<decltype(Metadata::identity)> identities;
    for (const Item &item : eligible) identities.insert(item.metadata->identity);
    if (identities.size() > 1) {
        for (const Item &item : eligible) reject(*item.row, QStringLiteral("different_camera_or_mode"));
        result.reason = QStringLiteral("different_camera_or_mode");
        return result;
    }
    if (eligible.empty()) {
        const bool onlyMosaic = !result.files.empty() && std::all_of(result.files.begin(), result.files.end(),
            [](const FileRow &row) { return row.reason == QStringLiteral("mosaic_unsupported"); });
        result.reason = onlyMosaic ? QStringLiteral("mosaic_unsupported") : QStringLiteral("metadata_missing");
        return result;
    }
    std::stable_sort(eligible.begin(), eligible.end(), [](const Item &a, const Item &b) { return *a.row->iso < *b.row->iso; });
    for (size_t start = 0; start < eligible.size();) {
        size_t end = start;
        while (end < eligible.size() && *eligible[end].row->iso == *eligible[start].row->iso) ++end;
        result.isos.push_back(planIso(*eligible[start].row->iso,
                                      std::vector<Item>(eligible.begin() + std::ptrdiff_t(start),
                                                        eligible.begin() + std::ptrdiff_t(end))));
        start = end;
    }
    return result;
}

QStringList rawFiles(const QString &folder)
{
    QStringList files;
    for (const QFileInfo &info : QDir(folder).entryInfoList(QDir::Files, QDir::Name))
        if (Formats.contains(info.suffix().toUpper()))
            files.append(info.absoluteFilePath());
    return files;
}

Plan planFolder(const QString &folder, const std::function<std::optional<Capture>(const QString &path)> &read)
{
    std::vector<Capture> captures;
    for (const QString &path : rawFiles(folder)) {
        const QFileInfo info(path);
        QString digest;
        QFile file(info.absoluteFilePath());
        if (file.open(QIODevice::ReadOnly)) {
            QCryptographicHash hash(QCryptographicHash::Sha256);
            if (hash.addData(&file)) digest = QString::fromLatin1(hash.result().toHex());
        }
        std::optional<Capture> capture = read ? read(info.absoluteFilePath()) : std::nullopt;
        Capture entry = capture ? std::move(*capture) : Capture{};
        entry.name = info.fileName();
        entry.sha256 = digest;
        captures.push_back(std::move(entry));
    }
    return plan(captures);
}

} // namespace NoiseSession
