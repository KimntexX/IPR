#include "NoiseQualification.h"

#include <QCoreApplication>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include <cmath>
#include <iostream>

namespace {

bool check(bool condition, const QString &message)
{
    if (condition)
        return true;
    std::cerr << "FAILED: " << message.toStdString() << '\n';
    return false;
}

std::vector<double> numbers(const QJsonValue &value)
{
    std::vector<double> result;
    for (const QJsonValue &item : value.toArray())
        result.push_back(item.toDouble());
    return result;
}

std::vector<NoiseQualification::Flat> flats(const QJsonValue &value)
{
    std::vector<NoiseQualification::Flat> result;
    for (const QJsonValue &item : value.toArray()) {
        const QJsonArray flat = item.toArray();
        result.push_back({flat.at(0).toDouble(), flat.at(1).toDouble(), flat.at(2).toInt()});
    }
    return result;
}

bool near(double actual, double expected, double tolerance)
{
    return std::abs(actual - expected) <= tolerance * std::max(1.0, std::abs(expected));
}

} // namespace

// The parity cases of tests/fixtures/noise-qualification-parity-v1.json, given as the argument.
int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    if (!check(argc > 1, QStringLiteral("parity fixture path"))) return 1;
    QFile file(QString::fromLocal8Bit(argv[1]));
    if (!check(file.open(QIODevice::ReadOnly), QStringLiteral("parity fixture readable"))) return 1;
    const QJsonObject fixture = QJsonDocument::fromJson(file.readAll()).object();
    if (!check(fixture.value("algorithm").toString() == QStringLiteral("paired-cfa-v1") &&
                   fixture.value("schema_version").toInt() == 1,
               QStringLiteral("the paired-cfa-v1 contract, version 1"))) return 1;
    const double tolerance = fixture.value("float_tolerance").toDouble(1e-10);
    const QJsonArray cases = fixture.value("cases").toArray();
    if (!check(!cases.isEmpty(), QStringLiteral("parity cases present"))) return 1;

    for (const QJsonValue &value : cases) {
        const QJsonObject item = value.toObject();
        const QString caseName = item.value("name").toString();
        const QJsonObject in = item.value("input").toObject();
        const QJsonObject expected = item.value("expected").toObject();
        const NoiseQualification::Input input{in.value("white").toDouble(), in.value("black").toDouble(),
                                              numbers(in.value("dark_fit")), numbers(in.value("dark_reserved")),
                                              flats(in.value("flat_fit")), flats(in.value("flat_reserved"))};
        const auto result = NoiseQualification::qualifyPlane(input);
        if (expected.contains("reason")) {
            if (!check(!result.law && NoiseQualification::name(result.refusal) == expected.value("reason").toString(),
                       caseName + QStringLiteral(": refused as ") + expected.value("reason").toString()))
                return 1;
            continue;
        }
        if (!check(result.law.has_value(), caseName + QStringLiteral(": qualified"))) return 1;
        const auto &law = *result.law;
        if (!check(near(law.shotSlope, expected.value("shot_slope_dn").toDouble(), tolerance) &&
                       near(law.readVariance, expected.value("read_variance_dn2").toDouble(), tolerance),
                   caseName + QStringLiteral(": slope and read variance"))) return 1;
        if (expected.contains("normalized_at_divisor_10000")) {
            const QJsonArray normalized = expected.value("normalized_at_divisor_10000").toArray();
            const auto converted = NoiseQualification::normalizedLaw(law.shotSlope, law.readVariance, 10000.0);
            if (!check(converted && near(converted->first, normalized.at(0).toDouble(), tolerance) &&
                           near(converted->second, normalized.at(1).toDouble(), tolerance),
                       caseName + QStringLiteral(": normalized law"))) return 1;
        }
    }
    if (!check(!NoiseQualification::normalizedLaw(0.5, 100, 0.0) && !NoiseQualification::normalizedLaw(0.5, 100, NAN),
               QStringLiteral("no normalized law without a positive divisor"))) return 1;
    std::cout << "noise qualification tests passed (" << cases.size() << " parity cases)\n";
    return 0;
}
