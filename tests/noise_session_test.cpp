#include "NoiseSession.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>
#include <QTemporaryDir>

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

std::optional<qint64> integer(const QJsonValue &value)
{
    if (!value.isDouble() || value.toDouble() != std::floor(value.toDouble())) return std::nullopt;
    return qint64(value.toDouble());
}

template <size_t N>
std::optional<std::array<double, N>> numbers(const QJsonValue &value)
{
    const QJsonArray array = value.toArray();
    if (!value.isArray() || array.size() != qsizetype(N)) return std::nullopt;
    std::array<double, N> result{};
    for (size_t i = 0; i < N; ++i) {
        if (!array.at(qsizetype(i)).isDouble()) return std::nullopt;
        result[i] = array.at(qsizetype(i)).toDouble();
    }
    return result;
}

std::optional<std::array<qint64, 2>> rational(const QJsonValue &value)
{
    const auto pair = numbers<2>(value);
    if (!pair || (*pair)[0] != std::floor((*pair)[0]) || (*pair)[1] != std::floor((*pair)[1])) return std::nullopt;
    return std::array<qint64, 2>{qint64((*pair)[0]), qint64((*pair)[1])};
}

// A capture of the fixture: its defaults, the name, sequence and placeholder digest, then overrides.
NoiseSession::Capture capture(const QJsonObject &defaults, const QJsonArray &spec)
{
    QJsonObject fields = defaults;
    const qint64 order = qint64(spec.at(1).toDouble());
    fields.insert("name", spec.at(0).toString() + QStringLiteral(".CR3"));
    fields.insert("sequence", spec.at(1));
    fields.insert("sha256", QStringLiteral("%1").arg(order + 1, 64, 16, QLatin1Char('0')));
    const QJsonObject overrides = spec.at(2).toObject();
    for (const QString &key : overrides.keys()) fields.insert(key, overrides.value(key));
    NoiseSession::Capture c;
    c.name = fields.value("name").toString();
    c.sha256 = fields.value("sha256").toString();
    if (const auto iso = integer(fields.value("iso"))) c.iso = int(*iso);
    c.sequence = integer(fields.value("sequence"));
    c.make = fields.value("make").toString();
    c.model = fields.value("model").toString();
    c.format = fields.value("format").toString();
    c.mode = fields.value("mode").toString();
    c.bayer = fields.value("bayer").toString();
    if (const auto dims = numbers<2>(fields.value("dimensions_hw"))) c.dimensions = std::array<int, 2>{int((*dims)[0]), int((*dims)[1])};
    c.black = numbers<4>(fields.value("black_dn"));
    c.white = numbers<4>(fields.value("white_dn"));
    c.signal = numbers<4>(fields.value("signal_dn"));
    c.shutter = rational(fields.value("shutter"));
    c.aperture = rational(fields.value("aperture"));
    const QJsonValue role = fields.value("role");
    c.role = role.isString() ? role.toString() : (role.isUndefined() || role.isNull() ? QString() : QStringLiteral("?"));
    return c;
}

QString stem(const QString &name)
{
    return QFileInfo(name).completeBaseName();
}

// The plan as the fixture writes it: [iso, reasons, dark fit, dark reserved, fit levels, reserved levels].
QJsonArray abbreviated(const NoiseSession::Plan &plan)
{
    const auto pairs = [](const std::vector<NoiseSession::Pair> &list) {
        QJsonArray out;
        for (const auto &pair : list) out.append(QJsonArray{stem(pair.first), stem(pair.second)});
        return out;
    };
    const auto levels = [&](const std::vector<NoiseSession::Level> &list) {
        QJsonArray out;
        for (const auto &level : list)
            out.append(QJsonArray{QJsonArray{qint64(level.shutter.numerator), qint64(level.shutter.denominator)}, pairs(level.pairs)});
        return out;
    };
    QJsonArray isos;
    for (const auto &iso : plan.isos)
        isos.append(QJsonArray{iso.iso, QJsonArray::fromStringList(iso.reasons), pairs(iso.darkFit), pairs(iso.darkReserved),
                               levels(iso.flatFit), levels(iso.flatReserved)});
    return isos;
}

QJsonObject excluded(const NoiseSession::Plan &plan)
{
    QJsonObject out;
    for (const auto &row : plan.files)
        if (row.role == QStringLiteral("excluded")) out.insert(stem(row.name), row.reason);
    return out;
}

} // namespace

// The parity cases of tests/fixtures/noise-session-parity-v1.json, given as the argument.
int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    if (!check(argc > 1, QStringLiteral("parity fixture path"))) return 1;
    QFile file(QString::fromLocal8Bit(argv[1]));
    if (!check(file.open(QIODevice::ReadOnly), QStringLiteral("parity fixture readable"))) return 1;
    const QJsonObject fixture = QJsonDocument::fromJson(file.readAll()).object();
    const QJsonObject defaults = fixture.value("defaults").toObject();
    const QJsonArray cases = fixture.value("cases").toArray();
    if (!check(!cases.isEmpty(), QStringLiteral("parity cases present"))) return 1;

    for (const QJsonValue &value : cases) {
        const QJsonObject item = value.toObject();
        const QString name = item.value("name").toString();
        std::vector<NoiseSession::Capture> captures;
        for (const QJsonValue &spec : item.value("captures").toArray()) captures.push_back(capture(defaults, spec.toArray()));
        const auto plan = NoiseSession::plan(captures);
        const auto reversedPlan = NoiseSession::plan(std::vector<NoiseSession::Capture>(captures.rbegin(), captures.rend()));
        const QJsonValue reason = item.value("reason");
        if (!check(plan.reason == (reason.isNull() ? QString() : reason.toString()), name + QStringLiteral(": reason ") + plan.reason) ||
            !check(excluded(plan) == item.value("excluded").toObject(),
                   name + QStringLiteral(": excluded ") + QString::fromUtf8(QJsonDocument(excluded(plan)).toJson(QJsonDocument::Compact))) ||
            !check(abbreviated(plan) == item.value("isos").toArray(),
                   name + QStringLiteral(": plan ") + QString::fromUtf8(QJsonDocument(abbreviated(plan)).toJson(QJsonDocument::Compact))) ||
            !check(abbreviated(reversedPlan) == abbreviated(plan) && excluded(reversedPlan) == excluded(plan),
                   name + QStringLiteral(": the order of the captures changes nothing")))
            return 1;
        // Every paired file has the role of its pair, and no file is paired twice.
        QSet<QString> paired;
        bool once = true;
        for (const auto &iso : plan.isos) {
            for (const auto *list : {&iso.darkFit, &iso.darkReserved})
                for (const auto &pair : *list) for (const QString &n : {pair.first, pair.second}) once = once && !paired.contains(n), paired.insert(n);
            for (const auto *list : {&iso.flatFit, &iso.flatReserved})
                for (const auto &level : *list) for (const auto &pair : level.pairs)
                    for (const QString &n : {pair.first, pair.second}) once = once && !paired.contains(n), paired.insert(n);
        }
        int roles = 0;
        for (const auto &row : plan.files) roles += row.reason.isEmpty() ? 1 : 0;
        if (!check(once && roles == paired.size(), name + QStringLiteral(": each paired file has one role"))) return 1;
    }

    // A folder: RAW files hashed, other files and folders left out, an unreadable RAW refused.
    QTemporaryDir directory;
    const auto write = [&](const QString &name, const QByteArray &data) {
        QFile out(QDir(directory.path()).filePath(name));
        return out.open(QIODevice::WriteOnly) && out.write(data) == data.size();
    };
    if (!check(directory.isValid() && write("1.CR3", "one") && write("2.cr3", "two") && write("3.CR3", "one") &&
                   write("bad.CR3", "not decodable") && write("receipt.ipr", "receipt") &&
                   QDir(directory.path()).mkdir("nested.CR3"),
               QStringLiteral("folder written"))) return 1;
    const auto folder = NoiseSession::planFolder(directory.path(), [&](const QString &path) -> std::optional<NoiseSession::Capture> {
        if (QFileInfo(path).completeBaseName() == QStringLiteral("bad")) return std::nullopt;
        NoiseSession::Capture c = capture(defaults, QJsonArray{QStringLiteral("x"), QFileInfo(path).completeBaseName().toInt(), QJsonObject()});
        return c;
    });
    QStringList rows;
    for (const auto &row : folder.files) rows.append(row.name + QLatin1Char(':') + row.role + QLatin1Char(':') + row.reason);
    if (!check(rows == QStringList{QStringLiteral("1.CR3:dark_fit:"), QStringLiteral("2.cr3:dark_fit:"),
                                   QStringLiteral("3.CR3:excluded:duplicate_input"), QStringLiteral("bad.CR3:excluded:metadata_missing")} &&
                   folder.files[0].sha256 == folder.files[2].sha256 && folder.files[0].sha256 != folder.files[1].sha256,
               QStringLiteral("a folder is hashed and planned: ") + rows.join(QStringLiteral(", ")))) return 1;
    std::cout << "noise session tests passed (" << cases.size() << " parity cases)\n";
    return 0;
}
