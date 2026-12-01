#include "NoiseReport.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include <functional>
#include <iostream>

namespace {

bool check(bool condition, const char *message)
{
    if (condition)
        return true;
    std::cerr << "FAILED: " << message << '\n';
    return false;
}

NoiseQualification::Law law(double slope)
{
    NoiseQualification::Law result;
    result.black = 2048;
    result.shotSlope = slope;
    result.readVariance = 100;
    result.signalMin = 150;
    result.signalMax = 7800;
    result.fitRmsRelative = 0.02;
    result.reservedAbsRelativeMedian = 0.03;
    result.reservedDarkAbsRelative = 0.01;
    return result;
}

// A partial session: ISO 1600 qualified, ISO 6400 refused, 24 files.
NoiseReport::Report session()
{
    NoiseReport::Report report;
    report.measuredAtUtc = QStringLiteral("2026-12-02T10:15:00Z");
    report.camera = {QStringLiteral("Canon"), QStringLiteral("EOS 60D"), {}};
    report.raw = {QStringLiteral("CR2"), QStringLiteral("raw"), QStringLiteral("RGGB"), 14, 5184, 3456};
    for (int index = 0; index < 24; ++index) {
        const bool dark = index < 8;
        report.input.push_back({QStringLiteral("IMG_%1.CR2").arg(7000 + index),
                                QString(64, QLatin1Char("0123456789abcdef"[index % 16])), 1600,
                                dark ? (index == 7 ? QStringLiteral("dark_reserved") : QStringLiteral("dark_fit"))
                                     : (index >= 22 ? QStringLiteral("flat_reserved") : QStringLiteral("flat_fit")),
                                {}});
    }
    report.input.push_back({QStringLiteral("IMG_8000.CR2"), QString(64, QLatin1Char('f')), 6400,
                            QStringLiteral("excluded"), QStringLiteral("texture_or_saturation")});
    NoiseReport::QualifiedIso iso;
    iso.iso = 1600;
    iso.white = 13584;
    iso.darkPairsFit = 3;
    iso.darkPairsReserved = 1;
    iso.flatLevelsFit = 6;
    iso.flatLevelsReserved = 1;
    iso.positions = {law(6.85), law(6.84), law(6.74), law(6.86)};
    report.qualified.push_back(iso);
    report.rejected.push_back({6400, {QStringLiteral("texture_or_saturation")}});
    report.status = NoiseReport::statusOf(report);
    return report;
}

QByteArray edited(const QByteArray &json, const std::function<void(QJsonObject &)> &change)
{
    QJsonObject root = QJsonDocument::fromJson(json).object();
    change(root);
    return QJsonDocument(root).toJson();
}

} // namespace

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    const NoiseReport::Report report = session();
    if (!check(report.status == QStringLiteral("partial"), "qualified and rejected ISOs make a partial session")) return 1;

    // A report round-trips.
    QString reason;
    const QByteArray json = NoiseReport::write(report);
    const auto parsed = NoiseReport::parse(json, &reason);
    if (!check(parsed.has_value(), "a written report reads back")) { std::cerr << reason.toStdString() << '\n'; return 1; }
    if (!check(parsed->camera.model == QStringLiteral("EOS 60D") && parsed->camera.firmware.isEmpty() &&
                   parsed->raw.bits == 14 && parsed->input.size() == 25 && *parsed->input[0].iso == 1600 &&
                   parsed->input[24].reason == QStringLiteral("texture_or_saturation") &&
                   parsed->qualified.size() == 1 && parsed->qualified[0].positions[3].shotSlope == 6.86 &&
                   parsed->rejected[0].reasons == QStringList{QStringLiteral("texture_or_saturation")},
               "every field reads back")) return 1;

    // The contribution keeps the camera, its mode and the laws, never a file.
    const QJsonObject contribution = QJsonDocument::fromJson(NoiseReport::contribution(report)).object();
    if (!check(contribution.value("kind").toString() == QStringLiteral("ipr.noise.contribution") &&
                   contribution.keys() == QStringList({"algorithm", "camera", "isos", "kind", "raw", "schema_version"}) &&
                   contribution.value("isos").toArray().size() == 1 &&
                   !NoiseReport::contribution(report).contains("IMG_") &&
                   NoiseReport::contribution(report).size() < 96 * 1024,
               "the contribution holds no file name and fits the form")) return 1;
    NoiseReport::Report refused = report;
    refused.qualified.clear();
    if (!check(NoiseReport::contribution(refused).isEmpty() && NoiseReport::statusOf(refused) == QStringLiteral("rejected"),
               "nothing to contribute without a qualified ISO")) return 1;

    // Defects are refused with a reason.
    const std::vector<std::pair<const char *, std::function<void(QJsonObject &)>>> defects{
        {"another kind", [](QJsonObject &root) { root["kind"] = "ipr.noise.contribution"; }},
        {"an unknown member", [](QJsonObject &root) { root["note"] = "free text"; }},
        {"a missing member", [](QJsonObject &root) { root.remove("raw"); }},
        {"a path instead of a file name", [](QJsonObject &root) {
             QJsonArray input = root["input"].toArray();
             QJsonObject first = input[0].toObject();
             first["name"] = "C:/Photos/IMG_7000.CR2";
             input[0] = first;
             root["input"] = input;
         }},
        {"a status that contradicts the ISOs", [](QJsonObject &root) { root["status"] = "qualified"; }},
        {"a slope out of range", [](QJsonObject &root) {
             QJsonArray isos = root["qualified_isos"].toArray();
             QJsonObject iso = isos[0].toObject();
             QJsonArray positions = iso["positions"].toArray();
             QJsonObject site = positions[0].toObject();
             site["shot_slope_dn"] = 0;
             positions[0] = site;
             iso["positions"] = positions;
             isos[0] = iso;
             root["qualified_isos"] = isos;
         }},
        {"a local time", [](QJsonObject &root) { root["measured_at_utc"] = "2026-12-02T11:15:00+01:00"; }},
        {"a make with a forbidden character", [](QJsonObject &root) {
             QJsonObject camera = root["camera"].toObject();
             camera["make"] = "Canon/Inc";
             root["camera"] = camera;
         }},
    };
    for (const auto &[what, change] : defects) {
        reason.clear();
        if (!check(!NoiseReport::parse(edited(json, change), &reason) && !reason.isEmpty(), what)) return 1;
    }
    if (!check(!NoiseReport::parse("not json", &reason), "malformed JSON is refused")) return 1;
    // With a folder: the report and the contribution, for the JSON Schema validators of packaging/.
    if (argc > 1) {
        QFile reportFile(QDir(QString::fromLocal8Bit(argv[1])).filePath(QStringLiteral("report.json")));
        QFile contributionFile(QDir(QString::fromLocal8Bit(argv[1])).filePath(QStringLiteral("contribution.json")));
        if (!check(reportFile.open(QIODevice::WriteOnly) && reportFile.write(json) == json.size() &&
                       contributionFile.open(QIODevice::WriteOnly) &&
                       contributionFile.write(NoiseReport::contribution(report)) > 0,
                   "report and contribution written")) return 1;
    }
    std::cout << "noise report tests passed\n";
    return 0;
}
