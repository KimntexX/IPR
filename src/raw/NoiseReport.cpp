#include "NoiseReport.h"

#include <QDateTime>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSet>

#include <cmath>

namespace NoiseReport {
namespace {

const QStringList Reasons{QStringLiteral("different_camera_or_mode"), QStringLiteral("duplicate_input"),
                          QStringLiteral("metadata_missing"), QStringLiteral("mosaic_unsupported"),
                          QStringLiteral("dark_count"), QStringLiteral("dark_inconsistent"),
                          QStringLiteral("level_count"), QStringLiteral("exposure_drift"),
                          QStringLiteral("texture_or_saturation"), QStringLiteral("insufficient_signal_span"),
                          QStringLiteral("invalid_fit"), QStringLiteral("reserved_error"),
                          QStringLiteral("cancelled")};
const QStringList Roles{QStringLiteral("dark_fit"), QStringLiteral("dark_reserved"), QStringLiteral("flat_fit"),
                        QStringLiteral("flat_reserved"), QStringLiteral("excluded")};
const QStringList Statuses{QStringLiteral("qualified"), QStringLiteral("partial"), QStringLiteral("rejected"),
                           QStringLiteral("cancelled")};
const QStringList Formats{QStringLiteral("CR2"), QStringLiteral("CR3"), QStringLiteral("ARW"), QStringLiteral("NEF"),
                          QStringLiteral("DNG"), QStringLiteral("RAF"), QStringLiteral("ORF"), QStringLiteral("RW2")};
const QStringList Modes{QStringLiteral("raw"), QStringLiteral("c-raw")};
const QStringList Bayers{QStringLiteral("RGGB"), QStringLiteral("BGGR"), QStringLiteral("GRBG"), QStringLiteral("GBRG")};

// A malformed report: the parsing stops at the first defect, which `reason` names.
struct Invalid
{
    QString reason;
};

void require(bool condition, const QString &what)
{
    if (!condition)
        throw Invalid{what};
}

// The members of an object must be exactly the expected ones (the schemas forbid others).
void members(const QJsonObject &object, const QStringList &expected, const QString &where)
{
    for (const QString &key : object.keys())
        require(expected.contains(key), QStringLiteral("%1: unknown member %2").arg(where, key));
    for (const QString &key : expected)
        require(object.contains(key), QStringLiteral("%1: missing member %2").arg(where, key));
}

int integer(const QJsonValue &value, int minimum, int maximum, const QString &where)
{
    const double number = value.toDouble(std::nan(""));
    require(value.isDouble() && std::isfinite(number) && number == std::floor(number) && number >= minimum &&
                number <= maximum,
            QStringLiteral("%1: integer from %2 to %3 expected").arg(where).arg(minimum).arg(maximum));
    return int(number);
}

double number(const QJsonValue &value, double minimum, double maximum, bool exclusiveMinimum, const QString &where)
{
    const double result = value.toDouble(std::nan(""));
    require(value.isDouble() && std::isfinite(result) && (exclusiveMinimum ? result > minimum : result >= minimum) &&
                result <= maximum,
            QStringLiteral("%1: number out of range").arg(where));
    return result;
}

QString oneOf(const QJsonValue &value, const QStringList &allowed, const QString &where)
{
    require(value.isString() && allowed.contains(value.toString()), QStringLiteral("%1: unexpected value").arg(where));
    return value.toString();
}

QString name(const QJsonValue &value, int maximum, const QString &where)
{
    static const QRegularExpression pattern(QStringLiteral("^[A-Za-z0-9][A-Za-z0-9 ._()+-]*$"));
    const QString text = value.toString();
    require(value.isString() && !text.isEmpty() && text.size() <= maximum && pattern.match(text).hasMatch(),
            QStringLiteral("%1: invalid name").arg(where));
    return text;
}

Camera camera(const QJsonValue &value)
{
    const QJsonObject object = value.toObject();
    require(value.isObject(), QStringLiteral("camera: object expected"));
    members(object, {QStringLiteral("make"), QStringLiteral("model"), QStringLiteral("firmware")}, QStringLiteral("camera"));
    const QJsonValue firmware = object.value(QStringLiteral("firmware"));
    return {name(object.value(QStringLiteral("make")), 32, QStringLiteral("camera.make")),
            name(object.value(QStringLiteral("model")), 80, QStringLiteral("camera.model")),
            firmware.isNull() ? QString() : name(firmware, 32, QStringLiteral("camera.firmware"))};
}

Raw raw(const QJsonValue &value)
{
    const QJsonObject object = value.toObject();
    require(value.isObject(), QStringLiteral("raw: object expected"));
    members(object, {QStringLiteral("format"), QStringLiteral("mode"), QStringLiteral("bayer"), QStringLiteral("bits"),
                     QStringLiteral("visible_width_px"), QStringLiteral("visible_height_px")}, QStringLiteral("raw"));
    return {oneOf(object.value(QStringLiteral("format")), Formats, QStringLiteral("raw.format")),
            oneOf(object.value(QStringLiteral("mode")), Modes, QStringLiteral("raw.mode")),
            oneOf(object.value(QStringLiteral("bayer")), Bayers, QStringLiteral("raw.bayer")),
            integer(object.value(QStringLiteral("bits")), 10, 16, QStringLiteral("raw.bits")),
            integer(object.value(QStringLiteral("visible_width_px")), 64, 20000, QStringLiteral("raw.visible_width_px")),
            integer(object.value(QStringLiteral("visible_height_px")), 64, 20000, QStringLiteral("raw.visible_height_px"))};
}

NoiseQualification::Law plane(const QJsonValue &value, const QString &where)
{
    const QJsonObject object = value.toObject();
    require(value.isObject(), where + QStringLiteral(": object expected"));
    members(object, {QStringLiteral("black_dn"), QStringLiteral("shot_slope_dn"), QStringLiteral("read_variance_dn2"),
                     QStringLiteral("signal_min_dn"), QStringLiteral("signal_max_dn"), QStringLiteral("fit_rms_relative"),
                     QStringLiteral("reserved_abs_relative_median"), QStringLiteral("reserved_dark_abs_relative")}, where);
    NoiseQualification::Law law;
    law.black = number(object.value(QStringLiteral("black_dn")), 0, 65534, false, where);
    law.shotSlope = number(object.value(QStringLiteral("shot_slope_dn")), 0, 1024, true, where);
    law.readVariance = number(object.value(QStringLiteral("read_variance_dn2")), 0, 4294836225.0, true, where);
    law.signalMin = number(object.value(QStringLiteral("signal_min_dn")), 0, 65535, false, where);
    law.signalMax = number(object.value(QStringLiteral("signal_max_dn")), 0, 65535, true, where);
    law.fitRmsRelative = number(object.value(QStringLiteral("fit_rms_relative")), 0, 0.2, false, where);
    law.reservedAbsRelativeMedian = number(object.value(QStringLiteral("reserved_abs_relative_median")), 0, 0.25, false, where);
    law.reservedDarkAbsRelative = number(object.value(QStringLiteral("reserved_dark_abs_relative")), 0, 0.25, false, where);
    require(law.signalMin <= law.signalMax, where + QStringLiteral(": signal range reversed"));
    return law;
}

QualifiedIso qualifiedIso(const QJsonValue &value)
{
    const QJsonObject object = value.toObject();
    require(value.isObject(), QStringLiteral("iso: object expected"));
    members(object, {QStringLiteral("iso"), QStringLiteral("white_dn"), QStringLiteral("dark_pairs_fit"),
                     QStringLiteral("dark_pairs_reserved"), QStringLiteral("flat_levels_fit"),
                     QStringLiteral("flat_levels_reserved"), QStringLiteral("positions")}, QStringLiteral("iso"));
    QualifiedIso iso;
    iso.iso = integer(object.value(QStringLiteral("iso")), 25, 409600, QStringLiteral("iso.iso"));
    const QString where = QStringLiteral("ISO %1").arg(iso.iso);
    iso.white = integer(object.value(QStringLiteral("white_dn")), 2, 65535, where);
    iso.darkPairsFit = integer(object.value(QStringLiteral("dark_pairs_fit")), 3, 32, where);
    iso.darkPairsReserved = integer(object.value(QStringLiteral("dark_pairs_reserved")), 1, 32, where);
    iso.flatLevelsFit = integer(object.value(QStringLiteral("flat_levels_fit")), 6, 32, where);
    iso.flatLevelsReserved = integer(object.value(QStringLiteral("flat_levels_reserved")), 1, 32, where);
    const QJsonArray positions = object.value(QStringLiteral("positions")).toArray();
    require(positions.size() == 4, where + QStringLiteral(": four CFA positions expected"));
    for (int site = 0; site < 4; ++site)
        iso.positions[size_t(site)] = plane(positions.at(site), where + QStringLiteral(" CFA %1").arg(site));
    return iso;
}

QJsonObject planeObject(const NoiseQualification::Law &law)
{
    return {{"black_dn", law.black}, {"shot_slope_dn", law.shotSlope}, {"read_variance_dn2", law.readVariance},
            {"signal_min_dn", law.signalMin}, {"signal_max_dn", law.signalMax}, {"fit_rms_relative", law.fitRmsRelative},
            {"reserved_abs_relative_median", law.reservedAbsRelativeMedian},
            {"reserved_dark_abs_relative", law.reservedDarkAbsRelative}};
}

QJsonObject isoObject(const QualifiedIso &iso)
{
    QJsonArray positions;
    for (const auto &law : iso.positions)
        positions.append(planeObject(law));
    return {{"iso", iso.iso}, {"white_dn", iso.white}, {"dark_pairs_fit", iso.darkPairsFit},
            {"dark_pairs_reserved", iso.darkPairsReserved}, {"flat_levels_fit", iso.flatLevelsFit},
            {"flat_levels_reserved", iso.flatLevelsReserved}, {"positions", positions}};
}

QJsonObject cameraObject(const Camera &camera)
{
    return {{"make", camera.make}, {"model", camera.model},
            {"firmware", camera.firmware.isEmpty() ? QJsonValue() : QJsonValue(camera.firmware)}};
}

QJsonObject rawObject(const Raw &raw)
{
    return {{"format", raw.format}, {"mode", raw.mode}, {"bayer", raw.bayer}, {"bits", raw.bits},
            {"visible_width_px", raw.visibleWidth}, {"visible_height_px", raw.visibleHeight}};
}

} // namespace

QString statusOf(const Report &report)
{
    if (report.qualified.empty())
        return QStringLiteral("rejected");
    return report.rejected.empty() ? QStringLiteral("qualified") : QStringLiteral("partial");
}

std::optional<Report> parse(const QByteArray &json, QString *reason)
{
    QJsonParseError error;
    const QJsonDocument document = QJsonDocument::fromJson(json, &error);
    try {
        require(error.error == QJsonParseError::NoError && document.isObject(), QStringLiteral("not a JSON object"));
        const QJsonObject root = document.object();
        members(root, {QStringLiteral("kind"), QStringLiteral("schema_version"), QStringLiteral("algorithm"),
                       QStringLiteral("measured_at_utc"), QStringLiteral("status"), QStringLiteral("camera"),
                       QStringLiteral("raw"), QStringLiteral("input"), QStringLiteral("rejected_isos"),
                       QStringLiteral("qualified_isos")}, QStringLiteral("report"));
        require(root.value(QStringLiteral("kind")).toString() == QStringLiteral("ipr.noise.qualification") &&
                    root.value(QStringLiteral("schema_version")).toInt(-1) == 1 && root.value(QStringLiteral("schema_version")).isDouble() &&
                    root.value(QStringLiteral("algorithm")).toString() == QStringLiteral("paired-cfa-v1"),
                QStringLiteral("not a paired-cfa-v1 qualification report, version 1"));
        Report report;
        report.measuredAtUtc = root.value(QStringLiteral("measured_at_utc")).toString();
        require(root.value(QStringLiteral("measured_at_utc")).isString() && report.measuredAtUtc.endsWith(QLatin1Char('Z')) &&
                    report.measuredAtUtc.size() <= 35 &&
                    QDateTime::fromString(report.measuredAtUtc, Qt::ISODateWithMs).isValid(),
                QStringLiteral("measured_at_utc: UTC date and time expected"));
        report.status = oneOf(root.value(QStringLiteral("status")), Statuses, QStringLiteral("status"));
        report.camera = camera(root.value(QStringLiteral("camera")));
        report.raw = raw(root.value(QStringLiteral("raw")));

        static const QRegularExpression fileName(QStringLiteral("^[^/\\\\]*[^/\\\\.]$"));
        static const QRegularExpression digest(QStringLiteral("^[a-f0-9]{64}$"));
        const QJsonArray input = root.value(QStringLiteral("input")).toArray();
        require(root.value(QStringLiteral("input")).isArray() && input.size() <= 2048, QStringLiteral("input: list expected"));
        for (const QJsonValue &value : input) {
            const QJsonObject object = value.toObject();
            require(value.isObject(), QStringLiteral("input: object expected"));
            members(object, {QStringLiteral("name"), QStringLiteral("sha256"), QStringLiteral("iso"), QStringLiteral("role"),
                             QStringLiteral("reason")}, QStringLiteral("input"));
            Input item;
            item.name = object.value(QStringLiteral("name")).toString();
            require(!item.name.isEmpty() && item.name.size() <= 160 && fileName.match(item.name).hasMatch(),
                    QStringLiteral("input: a file name, never a path"));
            item.sha256 = object.value(QStringLiteral("sha256")).toString();
            require(digest.match(item.sha256).hasMatch(), QStringLiteral("input: SHA-256 expected"));
            if (!object.value(QStringLiteral("iso")).isNull())
                item.iso = integer(object.value(QStringLiteral("iso")), 25, 409600, QStringLiteral("input.iso"));
            item.role = oneOf(object.value(QStringLiteral("role")), Roles, QStringLiteral("input.role"));
            if (!object.value(QStringLiteral("reason")).isNull())
                item.reason = oneOf(object.value(QStringLiteral("reason")), Reasons, QStringLiteral("input.reason"));
            report.input.push_back(std::move(item));
        }
        const QJsonArray rejected = root.value(QStringLiteral("rejected_isos")).toArray();
        require(root.value(QStringLiteral("rejected_isos")).isArray() && rejected.size() <= 32,
                QStringLiteral("rejected_isos: list expected"));
        for (const QJsonValue &value : rejected) {
            const QJsonObject object = value.toObject();
            require(value.isObject(), QStringLiteral("rejected_isos: object expected"));
            members(object, {QStringLiteral("iso"), QStringLiteral("reasons")}, QStringLiteral("rejected_isos"));
            RejectedIso iso;
            iso.iso = integer(object.value(QStringLiteral("iso")), 25, 409600, QStringLiteral("rejected_isos.iso"));
            const QJsonArray reasons = object.value(QStringLiteral("reasons")).toArray();
            require(!reasons.isEmpty() && reasons.size() <= 12, QStringLiteral("rejected_isos: one to twelve reasons"));
            for (const QJsonValue &item : reasons)
                iso.reasons.append(oneOf(item, Reasons, QStringLiteral("rejected_isos.reasons")));
            report.rejected.push_back(std::move(iso));
        }
        const QJsonArray qualified = root.value(QStringLiteral("qualified_isos")).toArray();
        require(root.value(QStringLiteral("qualified_isos")).isArray() && qualified.size() <= 32,
                QStringLiteral("qualified_isos: list expected"));
        QSet<int> seen;
        for (const QJsonValue &value : qualified) {
            report.qualified.push_back(qualifiedIso(value));
            require(!seen.contains(report.qualified.back().iso), QStringLiteral("qualified_isos: an ISO twice"));
            seen.insert(report.qualified.back().iso);
        }

        const bool complete = report.input.size() >= 22;
        if (report.status == QStringLiteral("qualified"))
            require(complete && !report.qualified.empty() && report.rejected.empty(),
                    QStringLiteral("status qualified: every ISO qualified, from at least 22 files"));
        else if (report.status == QStringLiteral("partial"))
            require(complete && !report.qualified.empty() && !report.rejected.empty(),
                    QStringLiteral("status partial: qualified and rejected ISOs, from at least 22 files"));
        else if (report.status == QStringLiteral("rejected"))
            require(report.qualified.empty() && !report.rejected.empty(), QStringLiteral("status rejected: no qualified ISO"));
        else
            require(report.qualified.empty(), QStringLiteral("status cancelled: no qualified ISO"));
        return report;
    } catch (const Invalid &invalid) {
        if (reason) *reason = invalid.reason;
        return std::nullopt;
    }
}

QByteArray write(const Report &report)
{
    QJsonArray input, rejected, qualified;
    for (const Input &item : report.input)
        input.append(QJsonObject{{"name", item.name}, {"sha256", item.sha256},
                                 {"iso", item.iso ? QJsonValue(*item.iso) : QJsonValue()}, {"role", item.role},
                                 {"reason", item.reason.isEmpty() ? QJsonValue() : QJsonValue(item.reason)}});
    for (const RejectedIso &iso : report.rejected)
        rejected.append(QJsonObject{{"iso", iso.iso}, {"reasons", QJsonArray::fromStringList(iso.reasons)}});
    for (const QualifiedIso &iso : report.qualified)
        qualified.append(isoObject(iso));
    const QJsonObject root{{"kind", "ipr.noise.qualification"}, {"schema_version", 1}, {"algorithm", "paired-cfa-v1"},
                           {"measured_at_utc", report.measuredAtUtc}, {"status", report.status},
                           {"camera", cameraObject(report.camera)}, {"raw", rawObject(report.raw)}, {"input", input},
                           {"rejected_isos", rejected}, {"qualified_isos", qualified}};
    return QJsonDocument(root).toJson(QJsonDocument::Indented);
}

QByteArray contribution(const Report &report)
{
    if (report.qualified.empty())
        return {};
    QJsonArray isos;
    for (const QualifiedIso &iso : report.qualified)
        isos.append(isoObject(iso));
    const QJsonObject root{{"kind", "ipr.noise.contribution"}, {"schema_version", 1}, {"algorithm", "paired-cfa-v1"},
                           {"camera", cameraObject(report.camera)}, {"raw", rawObject(report.raw)}, {"isos", isos}};
    return QJsonDocument(root).toJson(QJsonDocument::Compact);
}

} // namespace NoiseReport
