#include "CameraProfileLibrary.h"

#include "CameraProfileEngine.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QHash>
#include <QMap>
#include <QMutex>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>
#include <QtEndian>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <optional>

namespace CameraProfileLibrary {
namespace {

constexpr qint64 LargestProfile = 16 * 1024 * 1024;
constexpr double MiddleGrey = 0.18;
const QByteArray IprNotice = QByteArrayLiteral("IPR contributors");

// The tags IPR reads or changes (DNG specification, chapter 6).
enum Tag : quint16 {
    UniqueCameraModel = 50708, ProfileName = 50936, ToneCurve = 50940, Copyright = 50942,
    LookTableDims = 50981, LookTableData = 50982
};
enum Type : quint16 { Ascii = 2, Long = 4, Float = 11 };

struct Value
{
    quint16 type = 0;
    quint32 count = 0;
    QByteArray bytes;   // little-endian
};
using Tags = QMap<quint16, Value>;

int sizeOf(quint16 type)
{
    switch (type) {
    case 1: case 2: case 6: case 7: return 1;
    case 3: case 8: return 2;
    case 4: case 9: case 11: return 4;
    case 5: case 10: case 12: return 8;
    default: return 0;
    }
}

template<typename Number>
Number numberAt(const QByteArray &bytes, qint64 offset, bool little)
{
    const auto *data = bytes.constData() + offset;
    return little ? qFromLittleEndian<Number>(data) : qFromBigEndian<Number>(data);
}

// The tags of a camera profile. The values are kept as they are stored: those of a big-endian file
// are only good for texts.
std::optional<Tags> readTags(const QByteArray &bytes, bool *littleEndian = nullptr)
{
    if (bytes.size() < 10 || (!bytes.startsWith("II") && !bytes.startsWith("MM")))
        return {};
    const bool little = bytes.startsWith("II");
    if (littleEndian) *littleEndian = little;
    const qint64 directory = numberAt<quint32>(bytes, 4, little);
    if (numberAt<quint16>(bytes, 2, little) != 0x4352 || directory + 2 > bytes.size())
        return {};
    const int count = numberAt<quint16>(bytes, directory, little);
    if (directory + 2 + 12LL * count > bytes.size())
        return {};
    Tags tags;
    for (int i = 0; i < count; ++i) {
        const qint64 entry = directory + 2 + 12LL * i;
        Value value;
        value.type = numberAt<quint16>(bytes, entry + 2, little);
        value.count = numberAt<quint32>(bytes, entry + 4, little);
        const qint64 size = qint64(value.count) * sizeOf(value.type);
        const qint64 offset = size <= 4 ? entry + 8 : qint64(numberAt<quint32>(bytes, entry + 8, little));
        if (size <= 0 || offset + size > bytes.size())
            continue;
        value.bytes = bytes.mid(offset, size);
        tags.insert(numberAt<quint16>(bytes, entry, little), value);
    }
    return tags;
}

QByteArray writeTags(const Tags &tags)
{
    const auto little = [](auto number) {
        QByteArray bytes(qsizetype(sizeof(number)), Qt::Uninitialized);
        qToLittleEndian(number, bytes.data());
        return bytes;
    };
    QByteArray entries, data;
    const quint32 start = quint32(8 + 2 + 12 * tags.size() + 4);
    for (auto tag = tags.cbegin(); tag != tags.cend(); ++tag) {
        entries += little(tag.key()) + little(tag->type) + little(tag->count);
        if (tag->bytes.size() <= 4) {
            entries += tag->bytes.leftJustified(4, '\0');
        } else {
            entries += little(quint32(start + data.size()));
            data += tag->bytes;
            if (data.size() % 2) data += '\0';
        }
    }
    return QByteArrayLiteral("II") + little(quint16(0x4352)) + little(quint32(8)) + little(quint16(tags.size())) + entries + little(quint32(0)) + data;
}

QString text(const Tags &tags, quint16 tag)
{
    const auto value = tags.constFind(tag);
    if (value == tags.cend() || value->type != Ascii)
        return {};
    const qsizetype end = value->bytes.indexOf('\0');
    return QString::fromLatin1(end < 0 ? value->bytes : value->bytes.left(end)).trimmed();
}

Value asText(const QString &value)
{
    const QByteArray bytes = value.toLatin1() + '\0';
    return {Ascii, quint32(bytes.size()), bytes};
}

std::vector<float> floats(const Tags &tags, quint16 tag)
{
    const auto value = tags.constFind(tag);
    if (value == tags.cend() || value->type != Float)
        return {};
    std::vector<float> numbers(value->count);
    for (quint32 i = 0; i < value->count; ++i)
        numbers[i] = qFromLittleEndian<float>(value->bytes.constData() + 4 * i);
    return numbers;
}

Value asFloats(const std::vector<float> &numbers)
{
    QByteArray bytes(qsizetype(numbers.size() * 4), Qt::Uninitialized);
    for (size_t i = 0; i < numbers.size(); ++i)
        qToLittleEndian(numbers[i], bytes.data() + 4 * i);
    return {Float, quint32(numbers.size()), bytes};
}

QByteArray readFile(const QString &path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) && file.size() <= LargestProfile ? file.readAll() : QByteArray();
}

QString key(const QString &name)
{
    static const QRegularExpression others(QStringLiteral("[^\\p{L}\\p{N}]+"));
    return name.toCaseFolded().remove(others);
}

bool under(const QString &path, const QString &root)
{
    if (root.isEmpty())
        return false;
    const QString place = QDir::cleanPath(QFileInfo(root).absoluteFilePath()) + QLatin1Char('/');
    return QDir::cleanPath(QFileInfo(path).absoluteFilePath()).startsWith(place, Qt::CaseInsensitive);
}

QString cameraName(const QString &make, const QString &model)
{
    return key(model).startsWith(key(make)) ? model.trimmed() : (make + QLatin1Char(' ') + model).trimmed();
}

// What a file says of itself, read once per version of the file: the panel asks at every change.
struct Said
{
    QString name, camera;
    bool style = false;
};

Said said(const QString &path)
{
    static QMutex mutex;
    static QHash<QString, Said> known;
    const QFileInfo file(path);
    const QString version = path + QLatin1Char('|') + QString::number(file.size()) + QLatin1Char('|') + QString::number(file.lastModified().toMSecsSinceEpoch());
    QMutexLocker locker(&mutex);
    if (const auto found = known.constFind(version); found != known.constEnd())
        return *found;
    Said result;
    if (const std::optional<Tags> tags = readTags(readFile(path))) {
        result.name = text(*tags, ProfileName);
        result.camera = text(*tags, UniqueCameraModel);
        result.style = tags->value(Copyright).bytes.startsWith(IprNotice);
    }
    if (result.name.isEmpty()) {
        result.name = file.completeBaseName();
        if (!result.camera.isEmpty() && result.name.startsWith(result.camera, Qt::CaseInsensitive) && result.name.size() > result.camera.size())
            result.name = result.name.mid(result.camera.size()).trimmed();
    }
    known.insert(version, result);
    return result;
}

// Writes a profile of this camera among the user's own, under a name that says the camera, as the
// search of the folders asks; checked as the engine will read it.
QString keep(const QByteArray &bytes, const QString &name, const QString &make, const QString &model, QString *error)
{
    const auto fail = [error](const QString &reason) {
        if (error) *error = reason;
        return QString();
    };
    static const QRegularExpression refused(QStringLiteral("[^\\p{L}\\p{N} .,()+-]+"));
    const QString digest = QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex().first(8));
    const QString base = QStringLiteral("%1 %2 (%3)").arg(cameraName(make, model), QString(name).replace(refused, QStringLiteral(" ")).simplified().left(80), digest);
    const QDir place(folder());
    const QString path = place.filePath(base + QStringLiteral(".dcp"));
    if (folder().isEmpty() || !QDir().mkpath(place.path()))
        return fail(QCoreApplication::translate("CameraProfileLibrary", "IPR ne peut pas écrire dans son dossier de profils. Vérifiez l’espace libre et les droits du dossier."));
    if (readFile(path) != bytes) {
        QSaveFile file(path);
        if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() || !file.commit())
            return fail(QCoreApplication::translate("CameraProfileLibrary", "IPR ne peut pas écrire dans son dossier de profils. Vérifiez l’espace libre et les droits du dossier."));
    }
    if (!CameraProfileEngine::dcpMatchesCamera(path, make, model)) {
        QFile::remove(path);
        return fail(QCoreApplication::translate("CameraProfileLibrary", "IPR ne prend pas en charge ce profil."));
    }
    CameraProfileEngine::forgetDcpProfiles();
    return QFileInfo(path).canonicalFilePath();
}

} // namespace

QString folder()
{
    const QString data = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    return data.isEmpty() ? QString() : QDir(data).filePath(QStringLiteral("profiles/dcp"));
}

std::vector<Profile> described(const QStringList &paths)
{
    std::vector<Profile> profiles;
    QHash<QString, int> uses;
    for (const QString &path : paths) {
        const Said file = said(path);
        Profile profile{path, file.name, Origin::Other, file.style};
        if (under(path, folder())) profile.origin = Origin::Own;
        else if (file.style) profile.origin = Origin::Ipr;
        else if (under(path, CameraProfileEngine::adobeProfileDirectory())) profile.origin = Origin::Adobe;
        ++uses[profile.name.toCaseFolded()];
        profiles.push_back(profile);
    }
    // Two of one name are told apart by their files.
    for (Profile &profile : profiles)
        if (uses.value(profile.name.toCaseFolded()) > 1)
            profile.name += QStringLiteral(" — ") + QFileInfo(profile.path).completeBaseName();
    return profiles;
}

QStringList own(const QString &cameraMake, const QString &cameraModel)
{
    QStringList paths;
    for (const QString &path : CameraProfileEngine::availableDcpProfiles(cameraMake, cameraModel))
        if (under(path, folder()) && QFileInfo::exists(path))
            paths.append(path);
    return paths;
}

QString add(const QString &file, const QString &cameraMake, const QString &cameraModel, QString *error)
{
    const auto fail = [error](const QString &reason) {
        if (error) *error = reason;
        return QString();
    };
    const QByteArray bytes = readFile(file);
    const std::optional<Tags> tags = readTags(bytes);
    if (!tags || !(tags->contains(50721) || tags->contains(50964)))
        return fail(QCoreApplication::translate("CameraProfileLibrary", "Ce fichier n’est pas un profil couleur DCP."));
    const QString camera = key(text(*tags, UniqueCameraModel));
    const bool same = camera.isEmpty() ? CameraProfileEngine::dcpMatchesCamera(file, cameraMake, cameraModel)
                                       : camera == key(cameraMake + cameraModel) || camera == key(cameraModel);
    if (!same)
        return fail(QCoreApplication::translate("CameraProfileLibrary", "Ce profil est fait pour un autre boîtier (%1).").arg(
            camera.isEmpty() ? QCoreApplication::translate("CameraProfileLibrary", "inconnu") : text(*tags, UniqueCameraModel)));
    return keep(bytes, said(file).name, cameraMake, cameraModel, error);
}

double contrasted(double value, int contrast)
{
    const double x = std::clamp(value, 0.0, 1.0);
    if (contrast == 0 || x <= 0.0 || x >= 1.0)
        return x;
    // A power in the deep tones and a soft shoulder, as the styles themselves; less contrast is the
    // same curve the other way round.
    const double power = std::exp(std::abs(std::clamp(contrast, -100, 100)) / 100.0 * std::log(1.5));
    const double grey = std::pow(MiddleGrey, power);
    const double k = (1.0 - MiddleGrey) * grey / (MiddleGrey - grey);
    if (contrast > 0)
        return (1.0 + k) * std::pow(x, power) / (std::pow(x, power) + k);
    return std::pow(k * x / (1.0 + k - x), 1.0 / power);
}

QString create(const QString &style, const Variant &variant, const QString &cameraMake, const QString &cameraModel, QString *error)
{
    const auto fail = [error](const QString &reason) {
        if (error) *error = reason;
        return QString();
    };
    // The name is written in the profile, where a text is in Latin letters.
    static const QRegularExpression usable(QStringLiteral("^[A-Za-z\\x{00C0}-\\x{00D6}\\x{00D8}-\\x{00F6}\\x{00F8}-\\x{00FF}0-9 .,()+'-]{1,40}$"));
    const QString name = variant.name.simplified();
    if (!usable.match(name).hasMatch())
        return fail(QCoreApplication::translate("CameraProfileLibrary", "Donnez un nom de 1 à 40 lettres, chiffres ou espaces."));
    for (const Profile &profile : described(CameraProfileEngine::availableDcpProfiles(cameraMake, cameraModel)))
        if (said(profile.path).name.compare(name, Qt::CaseInsensitive) == 0 && QFileInfo::exists(profile.path))
            return fail(QCoreApplication::translate("CameraProfileLibrary", "Un profil porte déjà ce nom. Choisissez-en un autre."));

    bool littleEndian = false;
    std::optional<Tags> tags = readTags(readFile(style), &littleEndian);
    std::vector<float> curve = tags ? floats(*tags, ToneCurve) : std::vector<float>();
    if (!tags || !littleEndian || !said(style).style || curve.size() < 4 || curve.size() % 2)
        return fail(QCoreApplication::translate("CameraProfileLibrary", "Choisissez un style d’IPR comme point de départ."));
    for (size_t i = 1; i < curve.size(); i += 2)
        curve[i] = float(contrasted(curve[i], variant.contrast));
    tags->insert(ToneCurve, asFloats(curve));

    if (variant.saturation != 0) {
        // Factors from a grey to a pure colour. More saturation spares the colours already pure; less
        // of it is the same for all.
        std::vector<float> table = floats(*tags, LookTableData);
        if (table.empty())
            table = {0, 1, 1, 0, 1, 1, 0, 1, 1, 0, 1, 1};
        if (table.size() != 12)
            return fail(QCoreApplication::translate("CameraProfileLibrary", "Choisissez un style d’IPR comme point de départ."));
        constexpr std::array<double, 4> share{1.0, 0.8, 0.43, 0.0};
        const double amount = std::clamp(variant.saturation, -100, 100) / 100.0;
        for (size_t i = 0; i < share.size(); ++i)
            table[3 * i + 1] = float(table[3 * i + 1] * (amount > 0 ? 1.0 + 0.6 * amount * share[i] : 1.0 + amount));
        QByteArray dims(12, Qt::Uninitialized);
        for (int i = 0; i < 3; ++i)
            qToLittleEndian(quint32(i == 1 ? share.size() : 1), dims.data() + 4 * i);
        tags->insert(LookTableDims, {Long, 3, dims});
        tags->insert(LookTableData, asFloats(table));
    }
    tags->insert(ProfileName, asText(name));
    return keep(writeTags(*tags), name, cameraMake, cameraModel, error);
}

bool remove(const QString &path)
{
    if (!under(path, folder()) || !QFileInfo(path).isFile() || !QFile::moveToTrash(path))
        return false;
    CameraProfileEngine::forgetDcpProfiles();
    return true;
}

} // namespace CameraProfileLibrary
