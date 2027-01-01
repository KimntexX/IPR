#include "CameraProfileEngine.h"
#include "LensfunProfiles.h"
#include "UserMessage.h"
#include "LocalValues.h"
#include "WorkingColorSpace.h"

#include "Parallel.h"
#include "Pixels.h"
#include "Warp.h"

#include <QDir>
#include <QCoreApplication>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMutex>
#include <QMutexLocker>
#include <QCryptographicHash>
#include <QSettings>
#include <QStandardPaths>
#include <QRegularExpression>
#include <QXmlStreamReader>



#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <limits>
#include <vector>

namespace CameraProfileEngine {
namespace {

QString normalized(QString value);

bool sameNormalized(const QString &first, const QString &second)
{
    return !first.isEmpty() && normalized(first) == normalized(second);
}

bool manifestFieldMatches(const QJsonObject &entry, const char *name,
                          const QString &actual)
{
    const QJsonValue expectedValue = entry.value(QLatin1String(name));
    if (expectedValue.isUndefined())
        return true;
    return expectedValue.isString() && sameNormalized(expectedValue.toString(), actual);
}

QString manifestProfilePath(const QString &root, const QJsonObject &entry,
                            const char *name)
{
    const QJsonValue value = entry.value(QLatin1String(name));
    if (!value.isString() || value.toString().isEmpty())
        return {};
    const QFileInfo rootInfo(root);
    const QString canonicalRoot = rootInfo.canonicalFilePath();
    const QFileInfo candidate(QDir(root).filePath(value.toString()));
    const QString canonicalCandidate = candidate.canonicalFilePath();
    if (canonicalRoot.isEmpty() || canonicalCandidate.isEmpty())
        return {};
    const QString rootPrefix = QDir::fromNativeSeparators(canonicalRoot) +
        QLatin1Char('/');
    const QString candidatePath = QDir::fromNativeSeparators(canonicalCandidate);
#ifdef Q_OS_WIN
    constexpr Qt::CaseSensitivity caseSensitivity = Qt::CaseInsensitive;
#else
    constexpr Qt::CaseSensitivity caseSensitivity = Qt::CaseSensitive;
#endif
    if (!candidatePath.startsWith(rootPrefix, caseSensitivity))
        return {};
    return canonicalCandidate;
}

Selection selectionFromManifest(const QString &root, const QString &cameraMake,
                                const QString &cameraModel,
                                const QString &lensMake,
                                const QString &lensModel)
{
    Selection selection;
    QFile manifest(QDir(root).filePath(QStringLiteral("index.json")));
    if (!manifest.open(QIODevice::ReadOnly))
        return selection;
    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(manifest.readAll(),
                                                             &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject())
        return selection;
    const QJsonObject rootObject = document.object();
    if (rootObject.value(QStringLiteral("version")).toInt() != 1)
        return selection;
    const QJsonArray entries = rootObject.value(QStringLiteral("entries")).toArray();
    for (const QJsonValue &value : entries) {
        if (!value.isObject())
            continue;
        const QJsonObject entry = value.toObject();
        const bool cameraMatches =
            manifestFieldMatches(entry, "cameraMake", cameraMake) &&
            manifestFieldMatches(entry, "cameraModel", cameraModel);
        const bool lensMatches =
            manifestFieldMatches(entry, "lensMake", lensMake) &&
            manifestFieldMatches(entry, "lensModel", lensModel);
        if (selection.dcpPath.isEmpty() && cameraMatches &&
            entry.value(QStringLiteral("cameraModel")).isString()) {
            selection.dcpPath = manifestProfilePath(root, entry, "dcp");
        }
        if (selection.lcpPath.isEmpty() && cameraMatches && lensMatches &&
            entry.value(QStringLiteral("lensModel")).isString()) {
            selection.lcpPath = manifestProfilePath(root, entry, "lcp");
        }
        if (!selection.dcpPath.isEmpty() && !selection.lcpPath.isEmpty())
            break;
    }
    return selection;
}

Selection selectionFromManifests(const QStringList &roots,
                                 const QString &cameraMake,
                                 const QString &cameraModel,
                                 const QString &lensMake,
                                 const QString &lensModel)
{
    Selection selection;
    for (const QString &root : roots) {
        const Selection manifestSelection = selectionFromManifest(
            root, cameraMake, cameraModel, lensMake, lensModel);
        if (selection.dcpPath.isEmpty())
            selection.dcpPath = manifestSelection.dcpPath;
        if (selection.lcpPath.isEmpty())
            selection.lcpPath = manifestSelection.lcpPath;
        if (!selection.dcpPath.isEmpty() && !selection.lcpPath.isEmpty())
            break;
    }
    return selection;
}

QString persistentSelectionCacheFile()
{
    QString cacheRoot = QStandardPaths::writableLocation(
        QStandardPaths::GenericCacheLocation);
    if (cacheRoot.isEmpty()) {
        cacheRoot = QStandardPaths::writableLocation(
            QStandardPaths::AppLocalDataLocation);
    }
    if (cacheRoot.isEmpty())
        return {};
    QDir cacheDirectory(cacheRoot);
    if (!cacheDirectory.exists() && !QDir().mkpath(cacheRoot))
        return {};
    return cacheDirectory.filePath(QStringLiteral("IPR-profile-selection-v3.ini"));
}

QString persistentSelectionKey(const QString &cameraMake,
                               const QString &cameraModel,
                               const QString &lensMake,
                               const QString &lensModel,
                               const QStringList &roots)
{
    QStringList rootIdentities;
    rootIdentities.reserve(roots.size());
    for (const QString &root : roots) {
        const QFileInfo manifest(QDir(root).filePath(QStringLiteral("index.json")));
        rootIdentities.append(QDir::cleanPath(root) + QLatin1Char(':') +
                              (QFileInfo::exists(root) ? QStringLiteral("there:") : QStringLiteral("absent:")) +
                              QString::number(manifest.size()) + QLatin1Char(':') +
                              QString::number(manifest.lastModified().toMSecsSinceEpoch()));
    }
    const QString source = normalized(cameraMake) + QLatin1Char('|') +
        normalized(cameraModel) + QLatin1Char('|') + normalized(lensMake) +
        QLatin1Char('|') + normalized(lensModel) + QLatin1Char('|') +
        rootIdentities.join(QLatin1Char('|'));
    return QString::fromLatin1(QCryptographicHash::hash(
        source.toUtf8(), QCryptographicHash::Sha256).toHex());
}

bool restoreProfilePath(QSettings &settings, const QString &group,
                        const QString &name, QString *path)
{
    const QString prefix = group + QLatin1Char('/') + name + QLatin1Char('/');
    if (!settings.contains(prefix + QStringLiteral("path")))
        return false;
    const QString cachedPath = settings.value(prefix + QStringLiteral("path")).toString();
    if (cachedPath.isEmpty()) {
        *path = {};
        return true;
    }
    const QFileInfo fileInfo(cachedPath);
    bool sizeOk = false;
    bool modifiedOk = false;
    const qint64 size = settings.value(prefix + QStringLiteral("size")).toLongLong(&sizeOk);
    const qint64 modified = settings.value(prefix + QStringLiteral("modified")).toLongLong(&modifiedOk);
    if (!fileInfo.isFile() || !sizeOk || !modifiedOk || fileInfo.size() != size ||
        fileInfo.lastModified().toMSecsSinceEpoch() != modified)
        return false;
    *path = cachedPath;
    return true;
}

void storeProfilePath(QSettings &settings, const QString &group,
                      const QString &name, const QString &path)
{
    const QString prefix = group + QLatin1Char('/') + name + QLatin1Char('/');
    settings.setValue(prefix + QStringLiteral("path"), path);
    if (path.isEmpty()) {
        settings.remove(prefix + QStringLiteral("size"));
        settings.remove(prefix + QStringLiteral("modified"));
        return;
    }
    const QFileInfo fileInfo(path);
    settings.setValue(prefix + QStringLiteral("size"), fileInfo.size());
    settings.setValue(prefix + QStringLiteral("modified"),
                      fileInfo.lastModified().toMSecsSinceEpoch());
}

bool restorePersistentSelection(const QString &cacheKey, Selection *selection)
{
    const QString fileName = persistentSelectionCacheFile();
    if (fileName.isEmpty())
        return false;
    QSettings settings(fileName, QSettings::IniFormat);
    QString dcpPath;
    QString lcpPath;
    if (!restoreProfilePath(settings, cacheKey, QStringLiteral("dcp"), &dcpPath) ||
        !restoreProfilePath(settings, cacheKey, QStringLiteral("lcp"), &lcpPath) ||
        (dcpPath.isEmpty() && lcpPath.isEmpty()))
        return false;
    selection->dcpPath = dcpPath;
    selection->lcpPath = lcpPath;
    return true;
}

void storePersistentSelection(const QString &cacheKey, const Selection &selection)
{
    if (selection.dcpPath.isEmpty() && selection.lcpPath.isEmpty())
        return;
    const QString fileName = persistentSelectionCacheFile();
    if (fileName.isEmpty())
        return;
    QSettings settings(fileName, QSettings::IniFormat);
    storeProfilePath(settings, cacheKey, QStringLiteral("dcp"), selection.dcpPath);
    storeProfilePath(settings, cacheKey, QStringLiteral("lcp"), selection.lcpPath);
    settings.sync();
    if (qEnvironmentVariableIsSet("IPR_LOG_RAW_TIMING")) {
        qInfo().noquote()
            << QStringLiteral("IPR profile selection cache | file=%1 | status=%2")
                   .arg(fileName)
                   .arg(settings.status());
    }
}

constexpr qint64 MaxProfileSize = 64 * 1024 * 1024;

QString normalized(QString value)
{
    static const QRegularExpression nonAlphaNumeric(
        QStringLiteral("[^\\p{L}\\p{N}]"));
    value = value.toCaseFolded();
    value.remove(nonAlphaNumeric);
    return value;
}

bool readU16(const QByteArray &bytes, quint64 offset, bool littleEndian,
             quint16 *value)
{
    if (!value || offset > quint64(bytes.size()) ||
        quint64(bytes.size()) - offset < 2)
        return false;
    const auto *p = reinterpret_cast<const uchar *>(bytes.constData() + offset);
    *value = littleEndian ? quint16(p[0] | (quint16(p[1]) << 8))
                          : quint16((quint16(p[0]) << 8) | p[1]);
    return true;
}

bool readU32(const QByteArray &bytes, quint64 offset, bool littleEndian,
             quint32 *value)
{
    if (!value || offset > quint64(bytes.size()) ||
        quint64(bytes.size()) - offset < 4)
        return false;
    const auto *p = reinterpret_cast<const uchar *>(bytes.constData() + offset);
    if (littleEndian) {
        *value = quint32(p[0]) | (quint32(p[1]) << 8) |
                 (quint32(p[2]) << 16) | (quint32(p[3]) << 24);
    } else {
        *value = (quint32(p[0]) << 24) | (quint32(p[1]) << 16) |
                 (quint32(p[2]) << 8) | quint32(p[3]);
    }
    return true;
}

bool readU64(const QByteArray &bytes, quint64 offset, bool littleEndian,
             quint64 *value)
{
    quint32 low = 0;
    quint32 high = 0;
    if (!value || !readU32(bytes, offset + (littleEndian ? 0 : 4),
                           littleEndian, &low) ||
        !readU32(bytes, offset + (littleEndian ? 4 : 0),
                 littleEndian, &high))
        return false;
    *value = (quint64(high) << 32) | low;
    return true;
}

double readReal(const QByteArray &bytes, quint64 offset, quint16 type,
                bool littleEndian, bool *ok)
{
    quint32 numerator = 0;
    quint32 denominator = 0;
    quint64 bits64 = 0;
    quint32 bits32 = 0;
    *ok = false;
    switch (type) {
    case 3: {
        quint16 value = 0;
        if (!readU16(bytes, offset, littleEndian, &value))
            return 0.0;
        *ok = true;
        return value;
    }
    case 4:
        if (!readU32(bytes, offset, littleEndian, &numerator))
            return 0.0;
        *ok = true;
        return numerator;
    case 9: {
        if (!readU32(bytes, offset, littleEndian, &numerator))
            return 0.0;
        *ok = true;
        return qint32(numerator);
    }
    case 5:
        if (!readU32(bytes, offset, littleEndian, &numerator) ||
            !readU32(bytes, offset + 4, littleEndian, &denominator) ||
            denominator == 0)
            return 0.0;
        *ok = true;
        return double(numerator) / double(denominator);
    case 10: {
        quint32 denominatorSigned = 0;
        if (!readU32(bytes, offset, littleEndian, &numerator) ||
            !readU32(bytes, offset + 4, littleEndian, &denominatorSigned) ||
            qint32(denominatorSigned) == 0)
            return 0.0;
        *ok = true;
        return double(qint32(numerator)) / double(qint32(denominatorSigned));
    }
    case 11:
        if (!readU32(bytes, offset, littleEndian, &bits32))
            return 0.0;
        {
            float value = 0.0f;
            std::memcpy(&value, &bits32, sizeof(value));
            *ok = std::isfinite(value);
            return value;
        }
    case 12:
        if (!readU64(bytes, offset, littleEndian, &bits64))
            return 0.0;
        {
            double value = 0.0;
            std::memcpy(&value, &bits64, sizeof(value));
            *ok = std::isfinite(value);
            return value;
        }
    default:
        return 0.0;
    }
}

struct TiffEntry
{
    quint16 type = 0;
    quint32 count = 0;
    quint32 valueOffset = 0;
};

struct HueSatTable
{
    QVector<double> values;
    int hueDivisions = 0;
    int satDivisions = 0;
    int valDivisions = 0;

    bool isEmpty() const { return values.isEmpty(); }
};

class DcpProfile
{
public:
    bool load(const QByteArray &bytes, QString *error)
    {
        if (bytes.size() < 8) {
            if (error)
                *error = UserMessage::logged(QCoreApplication::translate("CameraProfileEngine", "IPR ne peut pas utiliser ce profil couleur. Choisissez un profil compatible avec le boîtier."), "En-tête TIFF/DCP incomplet.");
            return false;
        }

        const QByteArray order = bytes.left(2);
        if (order != QByteArrayLiteral("II") && order != QByteArrayLiteral("MM")) {
            if (error)
                *error = QCoreApplication::translate("CameraProfileEngine", "Ordre des octets TIFF invalide.");
            return false;
        }
        littleEndian = order == QByteArrayLiteral("II");
        quint16 magic = 0;
        quint32 ifdOffset = 0;
        if (!readU16(bytes, 2, littleEndian, &magic) || magic != 0x4352 ||
            !readU32(bytes, 4, littleEndian, &ifdOffset)) {
            if (error)
                *error = UserMessage::logged(QCoreApplication::translate("CameraProfileEngine", "IPR ne peut pas utiliser ce profil couleur. Choisissez un profil compatible avec le boîtier."), "Le fichier n'est pas un profil DCP TIFF.");
            return false;
        }

        quint16 entryCount = 0;
        if (!readU16(bytes, ifdOffset, littleEndian, &entryCount) ||
            entryCount > 4096) {
            if (error)
                *error = UserMessage::logged(QCoreApplication::translate("CameraProfileEngine", "IPR ne peut pas utiliser ce profil couleur. Choisissez un profil compatible avec le boîtier."), "Répertoire TIFF DCP invalide.");
            return false;
        }

        for (quint16 i = 0; i < entryCount; ++i) {
            const quint64 entryOffset = quint64(ifdOffset) + 2 + quint64(i) * 12;
            quint16 tag = 0;
            TiffEntry entry;
            if (!readU16(bytes, entryOffset, littleEndian, &tag) ||
                !readU16(bytes, entryOffset + 2, littleEndian, &entry.type) ||
                !readU32(bytes, entryOffset + 4, littleEndian, &entry.count) ||
                !readU32(bytes, entryOffset + 8, littleEndian, &entry.valueOffset)) {
                if (error)
                    *error = UserMessage::logged(QCoreApplication::translate("CameraProfileEngine", "IPR ne peut pas utiliser ce profil couleur. Choisissez un profil compatible avec le boîtier."), "Entrée TIFF DCP tronquée.");
                return false;
            }
            tags.insert(tag, entry);
            entryOffsets.insert(tag, entryOffset);
        }

        cameraRestriction = xmpCameraRestriction(bytes);
        uniqueCamera = stringValue(bytes, 50708).remove(QChar(0)).trimmed();
        colorMatrix1 = matrixFromTag(bytes, 50721);
        colorMatrix2 = matrixFromTag(bytes, 50722);
        forwardMatrix1 = matrixFromTag(bytes, 50964);
        forwardMatrix2 = matrixFromTag(bytes, 50965);
        // Optional means absent, not present with malformed numeric data.
        // Validate the numeric domain before any floating-to-integer cast.
        const auto enumeration = [&](quint16 tag, int maximum, double &target) {
            target = 0.0;
            if (!tags.contains(tag)) return true;
            const auto values = numericValues(bytes, tag);
            if (values.size() != 1 || values[0] < 0 || values[0] > maximum ||
                std::floor(values[0]) != values[0]) return false;
            target = values[0];
            return true;
        };
        double hueEncoding = 0, lookEncoding = 0;
        if (!enumeration(50778, 65535, illuminant1) ||
            !enumeration(50779, 65535, illuminant2) ||
            !enumeration(51107, 1, hueEncoding) || !enumeration(51108, 1, lookEncoding)) {
            if (error)
                *error = UserMessage::logged(QCoreApplication::translate("CameraProfileEngine", "IPR ne peut pas utiliser ce profil couleur. Choisissez un profil compatible avec le boîtier."), "Énumération DCP invalide ou non prise en charge.");
            return false;
        }
        hueSatEncoding = int(hueEncoding);
        lookTableEncoding = int(lookEncoding);
        const auto dimensions = [&](quint16 tag, bool hasData, QVector<double> &values) {
            values = numericValues(bytes, tag);
            return tags.contains(tag) ? values.size() == 3 : !hasData;
        };
        QVector<double> mapDimensions;
        if (!dimensions(50937, tags.contains(50938) || tags.contains(50939), mapDimensions)) {
            if (error) *error = UserMessage::logged(QCoreApplication::translate("CameraProfileEngine", "IPR ne peut pas utiliser ce profil couleur. Choisissez un profil compatible avec le boîtier."), "Dimensions de table DCP absentes ou invalides.");
            return false;
        }
        if (mapDimensions.size() == 3 &&
            (!loadHueSatMap(bytes, mapDimensions, 50938, &hueSatMap1, error) ||
             !loadHueSatMap(bytes, mapDimensions, 50939, &hueSatMap2, error))) return false;
        if (!dimensions(50981, tags.contains(50982), mapDimensions)) {
            if (error) *error = UserMessage::logged(QCoreApplication::translate("CameraProfileEngine", "IPR ne peut pas utiliser ce profil couleur. Choisissez un profil compatible avec le boîtier."), "Dimensions de table DCP absentes ou invalides.");
            return false;
        }
        if (mapDimensions.size() == 3 &&
            !loadHueSatMap(bytes, mapDimensions, 50982, &lookTable, error)) return false;
        toneCurve = numericValues(bytes, 50940);
        if (!validateToneCurve(error))
            return false;

        const bool hasForward1 = forwardMatrix1.size() == 9;
        const bool hasForward2 = forwardMatrix2.size() == 9;
        const bool hasColor1 = colorMatrix1.size() == 9;
        const bool hasColor2 = colorMatrix2.size() == 9;
        if (!hasForward1 && !hasForward2 && !hasColor1 && !hasColor2) {
            if (error)
                *error = UserMessage::logged(QCoreApplication::translate("CameraProfileEngine", "IPR ne peut pas utiliser ce profil couleur. Choisissez un profil compatible avec le boîtier."), "Le DCP ne contient aucune matrice 3×3 exploitable.");
            return false;
        }
        // DefaultBlackRender: 0 (Auto, also when absent) or 1 (None); other values are reserved.
        const double blackRender = numericValues(bytes, 51110).value(0, 0.0);
        autoBlackRender = blackRender == 0.0;
        baselineExposure = numericValues(bytes, 51109).value(0, 0.0);
        if (!std::isfinite(baselineExposure) ||
            std::abs(baselineExposure) > 16.0) {
            if (error)
                *error = UserMessage::logged(QCoreApplication::translate("CameraProfileEngine", "IPR ne peut pas utiliser ce profil couleur. Choisissez un profil compatible avec le boîtier."), "Compensation d'exposition DCP hors limites.");
            return false;
        }
        profileName = stringValue(bytes, 50936);
        return true;
    }

    quint64 accountedBytes() const
    {
        quint64 bytes = sizeof(DcpProfile) + 8192 +
            quint64(cameraRestriction.capacity() + uniqueCamera.capacity() + profileName.capacity()) * sizeof(QChar);
        for (const auto *v : {&colorMatrix1, &colorMatrix2, &forwardMatrix1, &forwardMatrix2,
             &toneCurve, &hueSatMap1.values, &hueSatMap2.values, &lookTable.values})
            bytes += quint64(v->capacity()) * sizeof(double);
        return bytes + quint64(tags.size() + entryOffsets.size()) * 128;
    }

    bool matches(const QString &make, const QString &model,
                 const QString &fileName) const
    {
        // Adobe Standard is not offered, selected nor restored (user's decision of 15 November
        // 2026): IPR renders it without the default curve Lightroom gives it, and the stable
        // version is to bring IPR's own profiles. Camera Matching profiles stay.
        const QString adobeStandard = QStringLiteral("adobe standard");
        if (profileName.trimmed().toCaseFolded() == adobeStandard ||
            QFileInfo(fileName).completeBaseName().toCaseFolded().endsWith(adobeStandard))
            return false;
        const QString restriction = normalized(cameraRestriction);
        const QString camera = normalized(make + QLatin1Char(' ') + model);
        const QString modelKey = normalized(model);
        if (!restriction.isEmpty())
            return restriction == camera || restriction == modelKey ||
                   camera.contains(restriction);
        // A "Canon EOS 60Da" begins as a "Canon EOS 60D": what the profile says of itself goes first.
        if (const QString own = normalized(uniqueCamera); !own.isEmpty())
            return own == camera || own == modelKey;
        const QString fileKey =
            normalized(QFileInfo(fileName).completeBaseName());
        const QString makeModelKey = normalized(make + QLatin1Char(' ') + model);
        return !modelKey.isEmpty() &&
               ((!makeModelKey.isEmpty() && fileKey.startsWith(makeModelKey)) ||
                fileKey.startsWith(modelKey));
    }

    // What depends on the illuminant in apply().
    struct Illuminant
    {
        std::array<double, 9> cameraToXyz{};
        HueSatTable hueMap;
    };

    bool prepareIlluminant(double whiteBalanceKelvin, Illuminant &illuminant, QString *error) const
    {
        const double matrixWeight = illuminantWeight(whiteBalanceKelvin);
        if (!cameraToXyzMatrix(matrixWeight, illuminant.cameraToXyz)) {
            if (error)
                *error = UserMessage::logged(QCoreApplication::translate("CameraProfileEngine", "IPR ne peut pas utiliser ce profil couleur. Choisissez un profil compatible avec le boîtier."), "Impossible de construire la matrice DCP.");
            return false;
        }
        illuminant.hueMap = interpolateTables(hueSatMap1, hueSatMap2, matrixWeight);
        return true;
    }

    // Median Y of the camera signal under this profile's matrix, on a 1/8 grid; only for an
    // Auto black render, the one statistic its black adapts to.
    std::optional<double> sceneLuminance(const ipr::Image &cameraRgb, double whiteBalanceKelvin) const
    {
        if (!autoBlackRender || cameraRgb.empty() || cameraRgb.depth() != ipr::Depth::F32 ||
            cameraRgb.channels() != 3)
            return std::nullopt;
        std::array<double, 9> cameraToXyz{};
        if (!cameraToXyzMatrix(illuminantWeight(whiteBalanceKelvin), cameraToXyz))
            return std::nullopt;
        constexpr int step = 8;
        std::vector<float> luminance;
        luminance.reserve(size_t((cameraRgb.width() + step - 1) / step) * size_t((cameraRgb.height() + step - 1) / step));
        for (int y = 0; y < cameraRgb.height(); y += step) {
            const ipr::Vec3f *row = cameraRgb.row<ipr::Vec3f>(y);
            for (int x = 0; x < cameraRgb.width(); x += step) {
                const double value = cameraToXyz[3] * row[x][0] + cameraToXyz[4] * row[x][1] +
                                     cameraToXyz[5] * row[x][2];
                if (std::isfinite(value))
                    luminance.push_back(float(value));
            }
        }
        if (luminance.empty())
            return std::nullopt;
        const auto middle = luminance.begin() + std::ptrdiff_t(luminance.size() / 2);
        std::nth_element(luminance.begin(), middle, luminance.end());
        return double(*middle);
    }

    bool apply(ipr::Image &rgb, double whiteBalanceKelvin, QString *error,
               const DcpRenderOptions &options) const
    {
        Illuminant illuminant;
        if (!prepareIlluminant(whiteBalanceKelvin, illuminant, error))
            return false;
        return apply(rgb, [&](int) { return [&](int) -> const Illuminant & { return illuminant; }; }, error, options);
    }

    // illuminants(y) gives, for row y, the function that reads the illuminant of a column.
    template <typename RowIlluminants>
    bool apply(ipr::Image &rgb, const RowIlluminants &illuminants, QString *error,
               const DcpRenderOptions &options) const
    {
        if (!std::isfinite(options.cameraBaselineExposureEv) ||
            std::abs(options.cameraBaselineExposureEv) > 4.0 ||
            !std::isfinite(options.profileExposureCompensationEv) ||
            std::abs(options.profileExposureCompensationEv) > 2.0) {
            if (error)
                *error = UserMessage::logged(QCoreApplication::translate("CameraProfileEngine", "IPR ne peut pas utiliser ce profil couleur. Choisissez un profil compatible avec le boîtier."), "Exposition de base caméra DCP invalide.");
            return false;
        }
        if (rgb.empty() || rgb.depth() != ipr::Depth::F32 || rgb.channels() != 3) {
            if (error)
                *error = UserMessage::logged(QCoreApplication::translate("CameraProfileEngine", "IPR ne peut pas utiliser ce profil couleur. Choisissez un profil compatible avec le boîtier."), "L'image caméra DCP doit être RGB flottante.");
            return false;
        }
        // In place, on pixels of its own: shared ones are copied first, never written.
        if (rgb.frozen())
            rgb = rgb.clone();

        // XYZ D50 -> linear Rec.2020 D65, adaptation exactly once.
        const ipr::Matrix33d &xyzToWorking = WorkingColor::fromXyzD50();
        // DCP HSV tables and profile tone curves operate in linear ProPhoto
        // (D50), NOT in our final Rec.2020 working space. These are color-space
        // definitions, not empirical camera calibration coefficients.
        const ipr::Matrix33d proPhotoToXyz(
            0.7976749, 0.1351917, 0.0313534,
            0.2880402, 0.7118741, 0.0000857,
            0.0,       0.0,       0.8252100);
        const ipr::Matrix33d xyzToProPhoto = proPhotoToXyz.inv();
        const ipr::Matrix33d proPhotoToWorking = xyzToWorking * proPhotoToXyz;
        const double exposureScale = std::exp2(
            baselineExposure + options.cameraBaselineExposureEv + options.profileExposureCompensationEv);
        // Auto black render: (x - black) / (white - black) on the scene values, written after the
        // gain, joined to zero by a quadratic toe from 0 to twice the black (same value and slope
        // at both ends): the deep shadows keep part of their noise and its colour. A toe over
        // black +/- black/2 cut them flat (night scenes of the 60D, 15 November 2026). The
        // black itself is the scene's, read once on the whole signal (autoBlackSceneLuminance).
        const double black = autoBlackRender
            ? autoBlackLevel(options.autoBlackSceneLuminance) * exposureScale : 0.0;
        const double slope = 1.0 / (1.0 - black), toe = black;
        const auto subtractBlack = [black, slope, toe](ipr::Vec3f &proPhoto) {
            for (int c = 0; c < 3; ++c) {
                const double x = proPhoto[c];
                const double fromFoot = x - (black - toe);
                proPhoto[c] = float(x >= black + toe ? (x - black) * slope
                                    : fromFoot <= 0.0 ? 0.0 : slope / (4.0 * toe) * fromFoot * fromFoot);
            }
        };
        // Extrema interpolation preserves HSV hue, not Lab hue or saturation.
        // Bounded curves may contain small descending segments (Camera Neutral
        // does). Guard inverted mapped extrema per pixel, not by rejecting the
        // entire curve. Unbounded/non-covering curves retain legacy behavior.
        bool hueStable = options.preserveToneCurveHue && toneCurve.size() >= 4 &&
                         toneCurve.first() == 0.0 &&
                         toneCurve[toneCurve.size() - 2] == 1.0;
        for (qsizetype i = 1; hueStable && i < toneCurve.size(); i += 2)
            hueStable = toneCurve[i] >= 0.0 && toneCurve[i] <= 1.0;
        ipr::parallelRows(rgb.height(), [&](int first, int last) {
            for (int y = first; y < last; ++y) {
                ipr::Vec3f *row = rgb.mutableRow<ipr::Vec3f>(y);
                auto illuminantAt = illuminants(y);
                for (int x = 0; x < rgb.width(); ++x) {
                    const Illuminant &illuminant = illuminantAt(x);
                    const std::array<double, 9> &cameraToXyz = illuminant.cameraToXyz;
                    const HueSatTable &hueMap = illuminant.hueMap;
                    const ipr::Vec3f in = row[x];
                    const double x2 =
                        cameraToXyz[0] * in[0] + cameraToXyz[1] * in[1] +
                        cameraToXyz[2] * in[2];
                    const double y2 =
                        cameraToXyz[3] * in[0] + cameraToXyz[4] * in[1] +
                        cameraToXyz[5] * in[2];
                    const double z2 =
                        cameraToXyz[6] * in[0] + cameraToXyz[7] * in[1] +
                        cameraToXyz[8] * in[2];
                    const ipr::Vec3d xyz(x2, y2, z2);
                    // Preserve the matrix-only path, including extended range.
                    if (hueMap.isEmpty() && lookTable.isEmpty() && toneCurve.isEmpty()) {
                        if (black == 0.0) {
                            row[x] = ipr::Vec3f(xyzToWorking * (xyz * exposureScale));
                        } else {
                            ipr::Vec3f linear(xyzToProPhoto * (xyz * exposureScale));
                            subtractBlack(linear);
                            row[x] = ipr::Vec3f(proPhotoToWorking * ipr::Vec3d(linear));
                        }
                        continue;
                    }
                    ipr::Vec3f out(xyzToProPhoto * (xyz * exposureScale));
                    if (!hueMap.isEmpty())
                        out = applyHueSatMap(out, hueMap, hueSatEncoding);
                    if (black != 0.0)
                        subtractBlack(out);
                    if (!lookTable.isEmpty())
                        out = applyHueSatMap(out, lookTable, lookTableEncoding);
                    if (toneCurve.size() >= 4 && toneCurve.size() % 2 == 0) {
                        if (hueStable) {
                            const ipr::Vec3f bounded(std::clamp(out[0], 0.f, 1.f),
                                                    std::clamp(out[1], 0.f, 1.f),
                                                    std::clamp(out[2], 0.f, 1.f));
                            const float low = std::min({bounded[0], bounded[1], bounded[2]});
                            const float high = std::max({bounded[0], bounded[1], bounded[2]});
                            const float a = applyCurve(low), b = applyCurve(high);
                            for (int c = 0; c < 3; ++c)
                                out[c] = b < a ? applyCurve(bounded[c]) :
                                    (high > low ? a + (bounded[c] - low) /
                                                     (high - low) * (b - a) : a);
                        } else {
                            for (int c = 0; c < 3; ++c)
                                out[c] = applyCurve(out[c]);
                        }
                    }
                    // Do not clip to the smaller sRGB gamut here.
                    row[x] = ipr::Vec3f(proPhotoToWorking * ipr::Vec3d(out));
                }
            }
        });
        return true;
    }

    QString profileName;

    DcpCameraData cameraData() const
    {
        DcpCameraData data;
        const bool first = colorMatrix1.size() == 9;
        const QVector<double> &matrix = first ? colorMatrix1 : colorMatrix2;
        if (matrix.size() != 9)
            return data;
        for (int i = 0; i < 9; ++i)
            data.colorMatrix[size_t(i)] = matrix[i];
        const double illuminant = first ? illuminant1 : illuminant2;
        if (illuminant > 0.0)
            data.illuminant = int(illuminant);
        return data;
    }

    bool whiteBalanceGains(double sourceKelvin, const ipr::Vec3d &neutral,
                            int temperature, int tint, ipr::Vec3d &gains,
                            QString *error) const
    {
        const auto fail = [error] {
            if (error) *error = UserMessage::logged(QCoreApplication::translate("CameraProfileEngine", "IPR ne peut pas utiliser ce profil couleur. Choisissez un profil compatible avec le boîtier."), "Balance DCP : matrices ou blanc capteur invalides.");
            return false;
        };
        if (!std::isfinite(sourceKelvin) || sourceKelvin < 2000 || sourceKelvin > 50000 ||
            temperature < 2000 || temperature > 50000 || tint < -150 || tint > 150)
            return fail();
        gains = ipr::Vec3d(1, 1, 1);
        if (temperature == int(std::lround(sourceKelvin)) && tint == 0)
            return true;
        const QVector<double> &a = colorMatrix1.size() == 9 ? colorMatrix1 : colorMatrix2;
        const QVector<double> &b = colorMatrix2.size() == 9 ? colorMatrix2 : a;
        if (a.size() != 9 || !ipr::allFinite(neutral) ||
            neutral[0] <= 0 || neutral[1] <= 0 || neutral[2] <= 0)
            return fail();
        const auto matrix = [&](double kelvin) {
            ipr::Matrix33d result;
            const double w = illuminantWeight(kelvin);
            for (int i = 0; i < 9; ++i) result.values[i] = a[i] * (1-w) + b[i] * w;
            return result;
        };
        const auto planckUv = [](double kelvin) {
            // Krystek rational approximation in CIE 1960 UCS (not CIE 1976).
            const double t2 = kelvin * kelvin;
            return ipr::Vec2d(
                (.860117757 + 1.54118254e-4*kelvin + 1.28641212e-7*t2) /
                    (1 + 8.42420235e-4*kelvin + 7.08145163e-7*t2),
                (.317398726 + 4.22806245e-5*kelvin + 4.20481691e-8*t2) /
                    (1 - 2.89741816e-5*kelvin + 1.61456053e-7*t2));
        };
        const ipr::Matrix33d sourceMatrix = matrix(sourceKelvin);
        if (std::abs(ipr::determinant(sourceMatrix)) < 1e-10) return fail();
        const ipr::Vec3d white = sourceMatrix.inv() * neutral;
        const double d = white[0] + 15*white[1] + 3*white[2];
        if (!std::isfinite(d) || d <= 0 || white[1] <= 0) return fail();
        // Carry the measured off-locus As Shot white, not a universal +5 tint.
        const ipr::Vec2d offset = ipr::Vec2d(4*white[0]/d, 6*white[1]/d) - planckUv(sourceKelvin);
        ipr::Vec2d target = planckUv(temperature) + offset;
        const ipr::Vec2d tangent = planckUv(temperature + 1.0) - planckUv(temperature - 1.0);
        const double length = ipr::length(tangent);
        if (length <= 0) return fail();
        // Normal to the locus, Adobe DNG's tint distance convention (-3000).
        // This is a continuous-locus approximation, not Lightroom's private model.
        target += ipr::Vec2d(-tangent[1], tangent[0]) * (-double(tint)/3000.0/length);
        if (target[1] <= 0) return fail();
        const ipr::Vec3d xyz(1.5*target[0]/target[1], 1,
                            (4-target[0]-10*target[1])/(2*target[1]));
        const ipr::Vec3d targetNeutral = matrix(temperature) * xyz;
        for (int c = 0; c < 3; ++c) {
            if (!std::isfinite(targetNeutral[c]) || targetNeutral[c] <= 1e-10) return fail();
            gains[c] = neutral[c] / targetNeutral[c];
        }
        gains /= gains[1]; // Green anchor: no arbitrary exposure/profile-name weight.
        return ipr::allFinite(gains);
    }

private:
    static HueSatTable interpolateTables(const HueSatTable &first,
                                         const HueSatTable &second,
                                         double weight)
    {
        if (first.isEmpty())
            return second;
        if (second.isEmpty() || weight <= 0.0)
            return first;
        if (weight >= 1.0)
            return second;
        if (first.hueDivisions != second.hueDivisions ||
            first.satDivisions != second.satDivisions ||
            first.valDivisions != second.valDivisions)
            return weight < 0.5 ? first : second;
        HueSatTable result = first;
        for (qsizetype i = 0; i < result.values.size(); ++i) {
            const double firstValue = first.values[i];
            double difference = second.values[i] - firstValue;
            if (i % 3 == 0) {
                difference = std::fmod(difference + 540.0, 360.0) - 180.0;
            }
            result.values[i] = firstValue + difference * weight;
        }
        return result;
    }

    QVector<double> matrixFromTag(const QByteArray &bytes, quint16 tag) const
    {
        return numericValues(bytes, tag);
    }

    bool loadHueSatMap(const QByteArray &bytes, const QVector<double> &dimensions,
                       quint16 dataTag, HueSatTable *table, QString *error)
    {
        if (std::any_of(dimensions.cbegin(), dimensions.cend(),
                        [](double value) { return std::floor(value) != value; }) ||
            dimensions[0] < 1 || dimensions[1] < 2 || dimensions[2] < 1 ||
            dimensions[0] > 360 || dimensions[1] > 64 || dimensions[2] > 64) {
            if (error)
                *error = UserMessage::logged(QCoreApplication::translate("CameraProfileEngine", "IPR ne peut pas utiliser ce profil couleur. Choisissez un profil compatible avec le boîtier."), "Dimensions de table DCP invalides.");
            return false;
        }
        if (!tags.contains(dataTag)) return true;
        QVector<double> values = numericValues(bytes, dataTag);
        const qsizetype expected = qsizetype(dimensions[0]) *
                                   qsizetype(dimensions[1]) *
                                   qsizetype(dimensions[2]) * 3;
        if (values.size() != expected) {
            if (error)
                *error = UserMessage::logged(QCoreApplication::translate("CameraProfileEngine", "IPR ne peut pas utiliser ce profil couleur. Choisissez un profil compatible avec le boîtier."), "Données de table DCP tronquées.");
            return false;
        }
        for (double value : values) {
            if (!std::isfinite(value) || std::abs(value) > 3600.0) {
                if (error)
                    *error = UserMessage::logged(QCoreApplication::translate("CameraProfileEngine", "IPR ne peut pas utiliser ce profil couleur. Choisissez un profil compatible avec le boîtier."), "Valeur de table DCP invalide.");
                return false;
            }
        }
        table->hueDivisions = int(dimensions[0]);
        table->satDivisions = int(dimensions[1]);
        table->valDivisions = int(dimensions[2]);
        table->values = std::move(values);
        return true;
    }

    bool validateToneCurve(QString *error) const
    {
        if (toneCurve.isEmpty())
            return true;
        if (toneCurve.size() % 2 != 0) {
            if (error)
                *error = UserMessage::logged(QCoreApplication::translate("CameraProfileEngine", "IPR ne peut pas utiliser ce profil couleur. Choisissez un profil compatible avec le boîtier."), "Courbe tonale DCP invalide.");
            return false;
        }
        for (qsizetype i = 0; i < toneCurve.size(); ++i) {
            if (!std::isfinite(toneCurve[i]) || toneCurve[i] < -0.1 ||
                toneCurve[i] > 4.0 ||
                (i >= 2 && (i % 2 == 0) && toneCurve[i] <= toneCurve[i - 2])) {
                if (error)
                    *error = UserMessage::logged(QCoreApplication::translate("CameraProfileEngine", "IPR ne peut pas utiliser ce profil couleur. Choisissez un profil compatible avec le boîtier."), "Courbe tonale DCP invalide.");
                return false;
            }
        }
        return true;
    }

    static double illuminantKelvin(double illuminant)
    {
        switch (int(illuminant)) {
        case 17: return 2856.0;
        case 18: return 4874.0;
        case 19: return 6774.0;
        case 20: return 5500.0;
        case 21: return 6500.0;
        case 22: return 7500.0;
        case 23: return 5000.0;
        case 24: return 3200.0;
        case 25: return 5000.0;
        case 26: return 6500.0;
        case 1: return 5500.0;
        default: return 0.0;
        }
    }

    double illuminantWeight(double kelvin) const
    {
        if (forwardMatrix2.size() != 9 && colorMatrix2.size() != 9)
            return 0.0;
        if (forwardMatrix1.size() != 9 && colorMatrix1.size() != 9)
            return 1.0;
        const double first = illuminantKelvin(illuminant1);
        const double second = illuminantKelvin(illuminant2);
        if (first <= 0.0 || second <= 0.0 || std::abs(first - second) < 1.0)
            return kelvin <= first ? 0.0 : 1.0;
        const double reciprocal = 1.0 / qBound(1500.0, kelvin, 50000.0);
        const double w = (reciprocal - 1.0 / first) /
                         (1.0 / second - 1.0 / first);
        return qBound(0.0, w, 1.0);
    }

    bool cameraToXyzMatrix(double weight, std::array<double, 9> &result) const
    {
        const QVector<double> &forwardA =
            forwardMatrix1.size() == 9 ? forwardMatrix1 : forwardMatrix2;
        const QVector<double> &forwardB =
            forwardMatrix2.size() == 9 ? forwardMatrix2 : forwardA;
        if (forwardA.size() == 9) {
            for (int i = 0; i < 9; ++i)
                result[i] = forwardA[i] * (1.0 - weight) + forwardB[i] * weight;
            return true;
        }

        const QVector<double> &colorA =
            colorMatrix1.size() == 9 ? colorMatrix1 : colorMatrix2;
        const QVector<double> &colorB =
            colorMatrix2.size() == 9 ? colorMatrix2 : colorA;
        if (colorA.size() != 9)
            return false;
        double matrix[9];
        for (int i = 0; i < 9; ++i)
            matrix[i] = colorA[i] * (1.0 - weight) + colorB[i] * weight;
        const double det =
            matrix[0] * (matrix[4] * matrix[8] - matrix[5] * matrix[7]) -
            matrix[1] * (matrix[3] * matrix[8] - matrix[5] * matrix[6]) +
            matrix[2] * (matrix[3] * matrix[7] - matrix[4] * matrix[6]);
        if (!std::isfinite(det) || std::abs(det) < 1e-10)
            return false;
        const double inv[9] = {
            (matrix[4] * matrix[8] - matrix[5] * matrix[7]) / det,
            (matrix[2] * matrix[7] - matrix[1] * matrix[8]) / det,
            (matrix[1] * matrix[5] - matrix[2] * matrix[4]) / det,
            (matrix[5] * matrix[6] - matrix[3] * matrix[8]) / det,
            (matrix[0] * matrix[8] - matrix[2] * matrix[6]) / det,
            (matrix[2] * matrix[3] - matrix[0] * matrix[5]) / det,
            (matrix[3] * matrix[7] - matrix[4] * matrix[6]) / det,
            (matrix[1] * matrix[6] - matrix[0] * matrix[7]) / det,
            (matrix[0] * matrix[4] - matrix[1] * matrix[3]) / det
        };
        const double sourceWhite[3] = {
            inv[0] + inv[1] + inv[2],
            inv[3] + inv[4] + inv[5],
            inv[6] + inv[7] + inv[8]
        };
        const double bradford[9] = {
            0.8951, 0.2664, -0.1614,
            -0.7502, 1.7135, 0.0367,
            0.0389, -0.0685, 1.0296
        };
        const double inverseBradford[9] = {
            0.9869929, -0.1470543, 0.1599627,
            0.4323053, 0.5183603, 0.0492912,
            -0.0085287, 0.0400428, 0.9684867
        };
        const double targetWhite[3] = {0.96422, 1.0, 0.82521};
        double sourceCone[3] = {};
        double targetCone[3] = {};
        for (int r = 0; r < 3; ++r) {
            for (int c = 0; c < 3; ++c) {
                sourceCone[r] += bradford[r * 3 + c] * sourceWhite[c];
                targetCone[r] += bradford[r * 3 + c] * targetWhite[c];
            }
            if (std::abs(sourceCone[r]) < 1e-10)
                return false;
        }
        double adaptation[9] = {};
        for (int r = 0; r < 3; ++r) {
            for (int c = 0; c < 3; ++c) {
                for (int k = 0; k < 3; ++k) {
                    adaptation[r * 3 + c] +=
                        inverseBradford[r * 3 + k] *
                        (targetCone[k] / sourceCone[k]) *
                        bradford[k * 3 + c];
                }
            }
        }
        for (int r = 0; r < 3; ++r) {
            for (int c = 0; c < 3; ++c) {
                for (int k = 0; k < 3; ++k)
                    result[r * 3 + c] += adaptation[r * 3 + k] * inv[k * 3 + c];
            }
        }
        return true;
    }

    QString stringValue(const QByteArray &bytes, quint16 tag) const
    {
        const auto it = tags.constFind(tag);
        if (it == tags.cend() || it->type != 2 || it->count == 0 ||
            it->count > 4096)
            return {};
        const quint64 offset = it->count <= 4
                                   ? quint64(it->valueOffset) >> 16
                                   : it->valueOffset;
        // For inline ASCII the entry's value bytes are stored in file order.
        quint64 actualOffset = offset;
        if (it->count <= 4) {
            const quint64 entryOffset =
                findEntryOffset(tag);
            actualOffset = entryOffset + 8;
        }
        if (actualOffset > quint64(bytes.size()) ||
            quint64(bytes.size()) - actualOffset < it->count)
            return {};
        return QString::fromLatin1(bytes.constData() + actualOffset,
                                   int(it->count)).trimmed();
    }

    QString xmpCameraRestriction(const QByteArray &bytes) const
    {
        const auto it = tags.constFind(700);
        if (it == tags.cend() || it->count == 0 ||
            it->count > quint32(MaxProfileSize))
            return {};
        const quint64 offset = it->count <= 4
                                   ? findEntryOffset(700) + 8
                                   : it->valueOffset;
        if (offset > quint64(bytes.size()) ||
            quint64(bytes.size()) - offset < it->count)
            return {};
        const QByteArray xmp(bytes.constData() + offset, int(it->count));
        QXmlStreamReader xml(xmp);
        while (!xml.atEnd()) {
            xml.readNext();
            if (!xml.isStartElement())
                continue;
            for (const QXmlStreamAttribute &attribute : xml.attributes()) {
                if (attribute.name().compare(
                        QStringLiteral("CameraModelRestriction"),
                        Qt::CaseInsensitive) == 0)
                    return attribute.value().toString().trimmed();
            }
        }
        return {};
    }

    quint64 findEntryOffset(quint16 tag) const
    {
        return entryOffsets.value(tag, std::numeric_limits<quint64>::max());
    }

    QVector<double> numericValues(const QByteArray &bytes, quint16 tag) const
    {
        const auto it = tags.constFind(tag);
        if (it == tags.cend() || it->count == 0 ||
            it->count > quint32(MaxProfileSize / sizeof(double)))
            return {};
        quint32 unitSize = 0;
        switch (it->type) {
        case 3: unitSize = 2; break;
        case 4:
        case 9: unitSize = 4; break;
        case 5:
        case 10: unitSize = 8; break;
        case 11: unitSize = 4; break;
        case 12: unitSize = 8; break;
        default: return {};
        }
        const quint64 bytesNeeded = quint64(unitSize) * it->count;
        const quint64 offset = bytesNeeded <= 4
                                   ? findEntryOffset(tag) + 8
                                   : it->valueOffset;
        if (offset > quint64(bytes.size()) ||
            quint64(bytes.size()) - offset < bytesNeeded)
            return {};
        QVector<double> result;
        result.reserve(int(it->count));
        for (quint32 i = 0; i < it->count; ++i) {
            bool ok = false;
            const double value = readReal(bytes, offset + quint64(i) * unitSize,
                                          it->type, littleEndian, &ok);
            if (!ok)
                return {};
            result.append(value);
        }
        return result;
    }

    float applyCurve(float value) const
    {
        const double x = qBound(0.0, double(value), 1.0);
        for (qsizetype i = 0; i + 3 < toneCurve.size(); i += 2) {
            const double x0 = toneCurve[i];
            const double y0 = toneCurve[i + 1];
            const double x1 = toneCurve[i + 2];
            const double y1 = toneCurve[i + 3];
            if (x <= x1 && x1 > x0) {
                const double t = (x - x0) / (x1 - x0);
                return float(y0 + (y1 - y0) * t);
            }
        }
        return float(toneCurve.last());
    }

    ipr::Vec3f applyHueSatMap(const ipr::Vec3f &input,
                             const HueSatTable &table, int encoding) const
    {
        if (table.isEmpty())
            return input;
        ipr::Vec3f tableInput;
        for (int c = 0; c < 3; ++c)
            tableInput[c] = qBound(0.0f, input[c], 1.0f);
        const float r = tableInput[0];
        const float g = tableInput[1];
        const float b = tableInput[2];
        const float maximum = std::max({r, g, b});
        const float minimum = std::min({r, g, b});
        const float delta = maximum - minimum;
        float hue = 0.0f;
        if (delta > 0.0f) {
            if (maximum == r)
                hue = std::fmod((g - b) / delta, 6.0f);
            else if (maximum == g)
                hue = (b - r) / delta + 2.0f;
            else
                hue = (r - g) / delta + 4.0f;
            hue = std::fmod(hue / 6.0f + 1.0f, 1.0f);
        }
        const float saturation = maximum <= 0.0f ? 0.0f : delta / maximum;
        // Encoding affects only the HSV Value axis, not RGB or H/S.
        // The tag is inapplicable to a 2.5D table (one Value division).
        const bool encodeValue = encoding == 1 && table.valDivisions > 1;
        const float value = encodeValue ? WorkingColor::srgbEncode(maximum) : maximum;

        const float hCoord = hue * table.hueDivisions;
        const float sCoord = saturation * (table.satDivisions - 1);
        const float vCoord = value * (table.valDivisions - 1);
        const int h0 = int(std::floor(hCoord)) % table.hueDivisions;
        const int h1 = (h0 + 1) % table.hueDivisions;
        const int s0 = qBound(0, int(std::floor(sCoord)), table.satDivisions - 1);
        const int s1 = qMin(s0 + 1, table.satDivisions - 1);
        const int v0 = qBound(0, int(std::floor(vCoord)), table.valDivisions - 1);
        const int v1 = qMin(v0 + 1, table.valDivisions - 1);
        const float hf = hCoord - std::floor(hCoord);
        const float sf = sCoord - s0;
        const float vf = vCoord - v0;

        ipr::Vec3f modify(0.0f, 1.0f, 1.0f);
        for (int dv = 0; dv < 2; ++dv) {
            const int vi = dv ? v1 : v0;
            const float vw = dv ? vf : 1.0f - vf;
            for (int dh = 0; dh < 2; ++dh) {
                const int hi = dh ? h1 : h0;
                const float hw = dh ? hf : 1.0f - hf;
                for (int ds = 0; ds < 2; ++ds) {
                    const int si = ds ? s1 : s0;
                    const float sw = ds ? sf : 1.0f - sf;
                    const qsizetype index =
                        ((qsizetype(vi) * table.hueDivisions + hi) * table.satDivisions +
                         si) * 3;
                    const float weight = vw * hw * sw;
                    for (int c = 0; c < 3; ++c)
                        modify[c] += float(table.values[index + c]) * weight -
                                     (c == 0 ? 0.0f : weight);
                }
            }
        }

        float outHue = std::fmod(hue + modify[0] / 360.0f, 1.0f);
        if (outHue < 0.0f)
            outHue += 1.0f;
        const float outSaturation = qBound(0.0f, saturation * modify[1], 1.0f);
        float outValue = qBound(0.0f, value * modify[2], 1.0f);
        if (encodeValue)
            outValue = WorkingColor::srgbDecode(outValue);
        const float sector = outHue * 6.0f;
        const int i = int(std::floor(sector)) % 6;
        const float f = sector - std::floor(sector);
        const float p = outValue * (1.0f - outSaturation);
        const float q = outValue * (1.0f - f * outSaturation);
        const float t = outValue * (1.0f - (1.0f - f) * outSaturation);
        ipr::Vec3f result;
        switch (i) {
        case 0: result = {outValue, t, p}; break;
        case 1: result = {q, outValue, p}; break;
        case 2: result = {p, outValue, t}; break;
        case 3: result = {p, q, outValue}; break;
        case 4: result = {t, p, outValue}; break;
        default: result = {outValue, p, q}; break;
        }
        return result;
    }

    bool littleEndian = true;
    QString cameraRestriction;
    QString uniqueCamera;
    QVector<double> colorMatrix1;
    QVector<double> colorMatrix2;
    QVector<double> forwardMatrix1;
    QVector<double> forwardMatrix2;
    double illuminant1 = 0.0;
    double illuminant2 = 0.0;
    QVector<double> toneCurve;
    HueSatTable hueSatMap1;
    HueSatTable hueSatMap2;
    HueSatTable lookTable;
    int hueSatEncoding = 0;
    int lookTableEncoding = 0;
    double baselineExposure = 0.0;
    bool autoBlackRender = true;
    QHash<quint16, TiffEntry> tags;
    QHash<quint16, quint64> entryOffsets;
};

struct LcpData
{
    QString camera;
    QString lens;
    QString lensPrettyName;
    struct Model
    {
        double focalLength = 0.0;
        double focusDistance = 0.0;
        double aperture = 0.0;
        std::array<double, 5> geometry{};
        std::array<double, 3> vignetting{};
        std::array<double, 5> redGreen{};
        std::array<double, 5> blueGreen{};
        double geometryScale = 1.0;
        double focalLengthX = 0.0;   // of the image's long side, 0 when the profile leaves it out
        double geometryCenterX = 0.5;
        double geometryCenterY = 0.5;
        double vignetteCenterX = 0.5;
        double vignetteCenterY = 0.5;
        double redCenterX = 0.5;
        double redCenterY = 0.5;
        double blueCenterX = 0.5;
        double blueCenterY = 0.5;
        bool hasGeometry = false;
        bool hasVignetting = false;
        bool hasRedGreen = false;
        bool hasBlueGreen = false;
        // Adobe's AutoScale: the corrected image is enlarged until it fills the frame, unless the
        // profile says False.
        bool autoScale = true;
    };
    QVector<Model> models;
};

bool parseLcp(const QByteArray &bytes, LcpData *profile, QString *error)
{
    if (!profile || bytes.size() > MaxProfileSize) {
        if (error)
            *error = UserMessage::logged(QCoreApplication::translate("CameraProfileEngine", "IPR ne peut pas utiliser ce profil d’objectif. Vérifiez qu’il correspond à l’objectif de la photo."), "Profil LCP illisible ou trop volumineux.");
        return false;
    }
    QXmlStreamReader xml(bytes);
    LcpData parsed;
    enum class ModelSection { None, Geometry, Vignette, RedGreen, BlueGreen };
    ModelSection section = ModelSection::None;
    bool insideModel = false;
    LcpData::Model current;
    // Adobe's profiles give an entry's focal length, focus distance and aperture on the
    // rdf:Description around its PerspectiveModel, not on the model: they carry into it.
    LcpData::Model entry;
    auto assignParameters = [](LcpData::Model &model, ModelSection section,
                               const QXmlStreamAttributes &attributes) {
        bool hasRadial1 = false;
        for (const QXmlStreamAttribute &attribute : attributes) {
            const QString key = attribute.name().toString().toCaseFolded();
            bool ok = false;
            const double value = attribute.value().toDouble(&ok);
            if (!ok)
                continue;
            if (key == QStringLiteral("focallength"))
                model.focalLength = value;
            else if (key == QStringLiteral("focusdistance"))
                model.focusDistance = value;
            else if (key == QStringLiteral("aperturevalue"))
                model.aperture = value;
            else if (key == QStringLiteral("imagexcenter")) {
                if (section == ModelSection::Vignette)
                    model.vignetteCenterX = value;
                else if (section == ModelSection::RedGreen)
                    model.redCenterX = value;
                else if (section == ModelSection::BlueGreen)
                    model.blueCenterX = value;
                else
                    model.geometryCenterX = value;
            } else if (key == QStringLiteral("imageycenter")) {
                if (section == ModelSection::Vignette)
                    model.vignetteCenterY = value;
                else if (section == ModelSection::RedGreen)
                    model.redCenterY = value;
                else if (section == ModelSection::BlueGreen)
                    model.blueCenterY = value;
                else
                    model.geometryCenterY = value;
            } else if (key == QStringLiteral("focallengthx") &&
                       section == ModelSection::Geometry) {
                model.focalLengthX = value;
            } else if (key == QStringLiteral("scalefactor") &&
                       section == ModelSection::Geometry)
                model.geometryScale = value;
            else if (section == ModelSection::Geometry) {
                if (key == QStringLiteral("distortiona") ||
                    key == QStringLiteral("radialdistortparam1")) {
                    model.geometry[0] = value;
                    model.hasGeometry = true;
                    hasRadial1 = true;
                } else if (key == QStringLiteral("distortionb") ||
                           key == QStringLiteral("radialdistortparam2"))
                    model.geometry[1] = value;
                else if (key == QStringLiteral("distortionc") ||
                         key == QStringLiteral("radialdistortparam3"))
                    model.geometry[2] = value;
                else if (key == QStringLiteral("tangentialdistortparam1"))
                    model.geometry[3] = value;
                else if (key == QStringLiteral("tangentialdistortparam2"))
                    model.geometry[4] = value;
            } else if (section == ModelSection::Vignette) {
                if (key == QStringLiteral("vignettemodelparam1"))
                    model.vignetting[0] = value;
                else if (key == QStringLiteral("vignettemodelparam2"))
                    model.vignetting[1] = value;
                else if (key == QStringLiteral("vignettemodelparam3"))
                    model.vignetting[2] = value;
            } else if (section == ModelSection::RedGreen) {
                if (key == QStringLiteral("radialdistortparam1"))
                    model.redGreen[0] = value, model.hasRedGreen = true;
                else if (key == QStringLiteral("radialdistortparam2"))
                    model.redGreen[1] = value;
                else if (key == QStringLiteral("radialdistortparam3"))
                    model.redGreen[2] = value;
                else if (key == QStringLiteral("tangentialdistortparam1"))
                    model.redGreen[3] = value;
                else if (key == QStringLiteral("tangentialdistortparam2"))
                    model.redGreen[4] = value;
            } else if (section == ModelSection::BlueGreen) {
                if (key == QStringLiteral("radialdistortparam1"))
                    model.blueGreen[0] = value, model.hasBlueGreen = true;
                else if (key == QStringLiteral("radialdistortparam2"))
                    model.blueGreen[1] = value;
                else if (key == QStringLiteral("radialdistortparam3"))
                    model.blueGreen[2] = value;
                else if (key == QStringLiteral("tangentialdistortparam1"))
                    model.blueGreen[3] = value;
                else if (key == QStringLiteral("tangentialdistortparam2"))
                    model.blueGreen[4] = value;
            }
        }
        if (section == ModelSection::Geometry && hasRadial1)
            model.hasGeometry = true;
        if (section == ModelSection::Vignette)
            model.hasVignetting = true;
        if (section == ModelSection::RedGreen)
            model.hasRedGreen = true;
        if (section == ModelSection::BlueGreen)
            model.hasBlueGreen = true;
    };
    QString textParameter;
    ModelSection textSection = ModelSection::None;
    while (!xml.atEnd()) {
        xml.readNext();
        if (xml.isStartElement()) {
            const QString element = xml.name().toString().toCaseFolded();
            const auto attributes = xml.attributes();
            if (element == QStringLiteral("perspectivemodel") ||
                element == QStringLiteral("fisheyemodel")) {
                if (insideModel && (current.hasGeometry ||
                                    current.hasVignetting ||
                                    current.hasRedGreen ||
                                    current.hasBlueGreen))
                    parsed.models.append(current);
                current = {};
                current.focalLength = entry.focalLength;
                current.focusDistance = entry.focusDistance;
                current.aperture = entry.aperture;
                current.autoScale = entry.autoScale;
                insideModel = true;
                section = ModelSection::Geometry;
                assignParameters(current, section, attributes);
            } else if (insideModel &&
                       element == QStringLiteral("geometrymodel")) {
                section = ModelSection::Geometry;
                assignParameters(current, section, attributes);
            } else if (insideModel &&
                       element == QStringLiteral("vignettemodel")) {
                section = ModelSection::Vignette;
                assignParameters(current, section, attributes);
            } else if (insideModel &&
                       element == QStringLiteral("chromaticredgreenmodel")) {
                section = ModelSection::RedGreen;
                assignParameters(current, section, attributes);
            } else if (insideModel &&
                       element == QStringLiteral("chromaticbluegreenmodel")) {
                section = ModelSection::BlueGreen;
                assignParameters(current, section, attributes);
            } else if (insideModel &&
                       element == QStringLiteral("chromaticgreenmodel")) {
                section = ModelSection::None;
            } else if (insideModel &&
                       element == QStringLiteral("description")) {
                assignParameters(current, section, attributes);
            } else if (insideModel) {
                textParameter = element;
                textSection = section;
            } else if (!insideModel) {
                if (element == QStringLiteral("description"))
                    entry.autoScale = true;   // each entry says it for itself
                for (const QXmlStreamAttribute &attribute : attributes) {
                    const QString key =
                        attribute.name().toString().toCaseFolded();
                    bool number = false;
                    const double value = attribute.value().toDouble(&number);
                    if (number && key == QStringLiteral("focallength"))
                        entry.focalLength = value;
                    else if (number && key == QStringLiteral("focusdistance"))
                        entry.focusDistance = value;
                    else if (number && key == QStringLiteral("aperturevalue"))
                        entry.aperture = value;
                    if (key == QStringLiteral("autoscale"))
                        entry.autoScale = attribute.value().trimmed().compare(QLatin1String("false"), Qt::CaseInsensitive) != 0;
                    if (key == QStringLiteral("cameramodelrestriction") ||
                        key == QStringLiteral("cameramodel")) {
                        parsed.camera = attribute.value().toString();
                    } else if (key == QStringLiteral("lens") ||
                               key == QStringLiteral("lensmodelrestriction")) {
                        parsed.lens = attribute.value().toString();
                    } else if (key == QStringLiteral("lensprettyname")) {
                        parsed.lensPrettyName = attribute.value().toString();
                    }
                }
            }
        } else if (xml.isCharacters() && !xml.isWhitespace() &&
                   insideModel && !textParameter.isEmpty()) {
            bool ok = false;
            const double value = xml.text().toDouble(&ok);
            const QString key = textParameter;
            if (ok) {
                if (key == QStringLiteral("focallength"))
                    current.focalLength = value;
                else if (key == QStringLiteral("focusdistance"))
                    current.focusDistance = value;
                else if (key == QStringLiteral("aperturevalue"))
                    current.aperture = value;
                else if (key == QStringLiteral("imagexcenter")) {
                    if (textSection == ModelSection::Vignette)
                        current.vignetteCenterX = value;
                    else if (textSection == ModelSection::RedGreen)
                        current.redCenterX = value;
                    else if (textSection == ModelSection::BlueGreen)
                        current.blueCenterX = value;
                    else
                        current.geometryCenterX = value;
                } else if (key == QStringLiteral("imageycenter")) {
                    if (textSection == ModelSection::Vignette)
                        current.vignetteCenterY = value;
                    else if (textSection == ModelSection::RedGreen)
                        current.redCenterY = value;
                    else if (textSection == ModelSection::BlueGreen)
                        current.blueCenterY = value;
                    else
                        current.geometryCenterY = value;
                } else if (key == QStringLiteral("focallengthx") &&
                           textSection == ModelSection::Geometry) {
                    current.focalLengthX = value;
                } else if (key == QStringLiteral("scalefactor"))
                    current.geometryScale = value;
                else if (textSection == ModelSection::Geometry) {
                    if (key == QStringLiteral("distortiona") ||
                        key == QStringLiteral("radialdistortparam1")) {
                        current.geometry[0] = value;
                        current.hasGeometry = true;
                    } else if (key == QStringLiteral("distortionb") ||
                               key == QStringLiteral("radialdistortparam2"))
                        current.geometry[1] = value;
                    else if (key == QStringLiteral("distortionc") ||
                             key == QStringLiteral("radialdistortparam3"))
                        current.geometry[2] = value;
                    else if (key == QStringLiteral("tangentialdistortparam1"))
                        current.geometry[3] = value;
                    else if (key == QStringLiteral("tangentialdistortparam2"))
                        current.geometry[4] = value;
                } else if (textSection == ModelSection::Vignette) {
                    if (key == QStringLiteral("vignettemodelparam1"))
                        current.vignetting[0] = value;
                    else if (key == QStringLiteral("vignettemodelparam2"))
                        current.vignetting[1] = value;
                    else if (key == QStringLiteral("vignettemodelparam3"))
                        current.vignetting[2] = value;
                    current.hasVignetting = true;
                } else if (textSection == ModelSection::RedGreen) {
                    if (key == QStringLiteral("radialdistortparam1")) {
                        current.redGreen[0] = value;
                        current.hasRedGreen = true;
                    } else if (key == QStringLiteral("radialdistortparam2"))
                        current.redGreen[1] = value;
                    else if (key == QStringLiteral("radialdistortparam3"))
                        current.redGreen[2] = value;
                    else if (key == QStringLiteral("tangentialdistortparam1"))
                        current.redGreen[3] = value;
                    else if (key == QStringLiteral("tangentialdistortparam2"))
                        current.redGreen[4] = value;
                } else if (textSection == ModelSection::BlueGreen) {
                    if (key == QStringLiteral("radialdistortparam1")) {
                        current.blueGreen[0] = value;
                        current.hasBlueGreen = true;
                    } else if (key == QStringLiteral("radialdistortparam2"))
                        current.blueGreen[1] = value;
                    else if (key == QStringLiteral("radialdistortparam3"))
                        current.blueGreen[2] = value;
                    else if (key == QStringLiteral("tangentialdistortparam1"))
                        current.blueGreen[3] = value;
                    else if (key == QStringLiteral("tangentialdistortparam2"))
                        current.blueGreen[4] = value;
                }
            }
        } else if (xml.isEndElement()) {
            const QString element = xml.name().toString().toCaseFolded();
            if (element == textParameter) {
                textParameter.clear();
                textSection = ModelSection::None;
            }
            if (element == QStringLiteral("geometrymodel") ||
                element == QStringLiteral("vignettemodel") ||
                element == QStringLiteral("chromaticredgreenmodel") ||
                element == QStringLiteral("chromaticbluegreenmodel") ||
                element == QStringLiteral("chromaticgreenmodel")) {
                section = ModelSection::Geometry;
            } else if (element == QStringLiteral("perspectivemodel") ||
                       element == QStringLiteral("fisheyemodel")) {
                if (current.hasGeometry || current.hasVignetting ||
                    current.hasRedGreen || current.hasBlueGreen)
                    parsed.models.append(current);
                current = {};
                section = ModelSection::None;
                insideModel = false;
            }
        }
    }
    if (xml.hasError()) {
        if (error)
            *error = QStringLiteral("XML LCP invalide : %1").arg(xml.errorString());
        return false;
    }
    if (parsed.models.isEmpty()) {
        if (error)
            *error = UserMessage::logged(QCoreApplication::translate("CameraProfileEngine", "IPR ne peut pas utiliser ce profil d’objectif. Vérifiez qu’il correspond à l’objectif de la photo."), "Le profil LCP ne contient pas de modèles optiques pris en charge.");
        return false;
    }
    for (LcpData::Model &model : parsed.models) {
        // Adobe writes "inf" for a lens focused at infinity (18 Hasselblad profiles) where its others say
        // 10,000 m. No distance could be compared with it, and no model was the nearest.
        constexpr double farM = 10000.0;
        model.focusDistance = std::isnan(model.focusDistance) ? 0.0 : std::clamp(model.focusDistance, 0.0, farM);
        model.focalLength = std::isfinite(model.focalLength) ? model.focalLength : 0.0;
        model.aperture = std::isfinite(model.aperture) ? model.aperture : 0.0;
        // In powers of the focal length over the radius: a telephoto's are very large (1e12 for the
        // sixth power at 800 mm), so only their being numbers can be asked.
        const auto validParameters = [](const auto &parameters) {
            return std::all_of(parameters.begin(), parameters.end(), [](double value) { return std::isfinite(value); });
        };
        if (!validParameters(model.geometry) || !validParameters(model.vignetting) ||
            !validParameters(model.redGreen) || !validParameters(model.blueGreen) ||
            !std::isfinite(model.geometryScale) ||
            std::abs(model.geometryScale) > 100.0 ||
            model.geometryCenterX < 0.0 || model.geometryCenterX > 1.0 ||
            model.geometryCenterY < 0.0 || model.geometryCenterY > 1.0 ||
            model.vignetteCenterX < 0.0 || model.vignetteCenterX > 1.0 ||
            model.vignetteCenterY < 0.0 || model.vignetteCenterY > 1.0) {
            if (error)
                *error = UserMessage::logged(QCoreApplication::translate("CameraProfileEngine", "IPR ne peut pas utiliser ce profil d’objectif. Vérifiez qu’il correspond à l’objectif de la photo."), "Paramètres LCP invalides ou hors limites.");
            return false;
        }
    }
    *profile = parsed;
    return true;
}

// What a lens's name says in numbers: "55-250mm" and "f/4-5.6".
const std::array<QRegularExpression, 2> &lensNumbers()
{
    static const std::array<QRegularExpression, 2> numbers{
        QRegularExpression(QStringLiteral("(\\d+(?:[.,]\\d+)?(?:\\s*-\\s*\\d+(?:[.,]\\d+)?)?)\\s*mm"), QRegularExpression::CaseInsensitiveOption),
        QRegularExpression(QStringLiteral("\\bf\\s*/?\\s*(\\d+(?:[.,]\\d+)?(?:\\s*-\\s*\\d+(?:[.,]\\d+)?)?)"), QRegularExpression::CaseInsensitiveOption)};
    return numbers;
}

// Its ends, equal for one number: "2.8-2.8" is "2.8" and "250.0-560.0" is "250-560".
std::optional<std::pair<double, double>> numberIn(const QString &name, const QRegularExpression &number)
{
    const QString text = number.match(name).captured(1).remove(QLatin1Char(' ')).replace(QLatin1Char(','), QLatin1Char('.'));
    if (text.isEmpty())
        return {};
    const qsizetype dash = text.indexOf(QLatin1Char('-'));
    const double low = text.left(dash).toDouble();   // the whole text without a dash
    return std::pair{low, dash < 0 ? low : text.mid(dash + 1).toDouble()};
}

// Two ways of writing one range: with a teleconverter, Adobe gives 550 mm for a lens that says 560.
bool sameRange(const std::pair<double, double> &a, const std::pair<double, double> &b)
{
    constexpr double tolerance = 0.02;
    const auto same = [](double x, double y) { return std::abs(x - y) <= tolerance * std::max(x, y); };
    return same(a.first, b.first) && same(a.second, b.second);
}

int lensMatchScore(const QString &candidate, const QString &lensMake,
                   const QString &lensModel)
{
    const QString lens = normalized(lensMake + QLatin1Char(' ') + lensModel);
    const QString lensKey = normalized(lensModel);
    const QString profileLens = normalized(candidate);
    if (profileLens.isEmpty() || lensKey.isEmpty())
        return 0;
    if (profileLens == lens || profileLens == lensKey)
        return 10000 + profileLens.size();
    // Another focal range or another aperture is another lens, however alike the names.
    for (const QRegularExpression &number : lensNumbers()) {
        const auto own = numberIn(lensModel, number), theirs = numberIn(candidate, number);
        if (own && theirs && !sameRange(*own, *theirs))
            return 0;
    }

    static const QRegularExpression tokenPattern(
        QStringLiteral("\\p{L}+|\\d+(?:[.,]\\d+)?"));
    const auto tokens = [](const QString &value, bool numeric) {
        QSet<QString> result;
        QRegularExpressionMatchIterator matches =
            tokenPattern.globalMatch(value.toCaseFolded());
        while (matches.hasNext()) {
            const QString token = matches.next().captured(0);
            const bool isNumeric = token.at(0).isDigit();
            if (isNumeric == numeric &&
                (numeric || (token != QStringLiteral("mm") &&
                             token != QStringLiteral("f") &&
                             token.size() >= 2))) {
                result.insert(token);
            }
        }
        return result;
    };

    const QSet<QString> rawWords = tokens(lensMake + QLatin1Char(' ') +
                                              lensModel,
                                          false);
    const QSet<QString> profileWords = tokens(candidate, false);
    const QSet<QString> rawNumbers = tokens(lensMake + QLatin1Char(' ') +
                                                lensModel,
                                            true);
    const QSet<QString> profileNumbers = tokens(candidate, true);
    int sharedWords = 0;
    for (const QString &word : rawWords)
        sharedWords += profileWords.contains(word);
    int sharedNumbers = 0;
    for (const QString &number : rawNumbers)
        sharedNumbers += profileNumbers.contains(number);
    if (sharedWords == 0 || sharedNumbers == 0)
        return 0;

    const bool contains = lens.contains(profileLens) ||
                          profileLens.contains(lens);
    return sharedWords * 100 + sharedNumbers * 10 + (contains ? 10 : 0);
}

int lcpMatchScore(const LcpData &profile, const QString &make,
                  const QString &model, const QString &lensMake,
                  const QString &lensModel)
{
    const QString cameraNeedle = normalized(profile.camera);
    const QString camera = normalized(make + QLatin1Char(' ') + model);
    const QString modelKey = normalized(model);
    const bool cameraMatches =
        cameraNeedle.isEmpty() || camera == cameraNeedle ||
        camera.contains(cameraNeedle) || cameraNeedle.contains(camera) ||
        modelKey == cameraNeedle || modelKey.contains(cameraNeedle) ||
        cameraNeedle.contains(modelKey);
    if (!cameraMatches)
        return 0;
    return qMax(lensMatchScore(profile.lens, lensMake, lensModel),
                lensMatchScore(profile.lensPrettyName, lensMake, lensModel));
}

LcpData::Model selectLcpModel(const LcpData &profile,
                              const CaptureSettings &capture)
{
    if (profile.models.size() == 1)
        return profile.models.first();
    // The profile's ApertureValue is in APEX (Av = 2 log2 N: f/8 is 6), the photo's an f-number.
    const double requestedAperture = capture.aperture > 0.0 ? 2.0 * std::log2(capture.aperture) : 0.0;
    // A focus distance the decoder does not give (LibRaw has none for Canon) is taken as the
    // farthest the profile describes: infinity in practice. Ignoring it made every distance of
    // a focal length and aperture tie, the file's order then blending infinity with 1.2 m.
    double requestedDistance = capture.focusDistanceM;
    if (requestedDistance <= 0.0)
        for (const LcpData::Model &model : profile.models)
            requestedDistance = std::max(requestedDistance, model.focusDistance);
    const auto distance = [&capture, requestedAperture, requestedDistance](const LcpData::Model &model) {
        double result = 0.0;
        int dimensions = 0;
        const auto add = [&result, &dimensions](double actual, double requested,
                                                double scale) {
            if (actual > 0.0 && requested > 0.0) {
                const double d = (actual - requested) / scale;
                result += d * d;
                ++dimensions;
            }
        };
        add(model.focalLength, capture.focalLengthMm,
            qMax(1.0, capture.focalLengthMm));
        add(model.focusDistance, requestedDistance, qMax(1.0, requestedDistance));
        add(model.aperture, requestedAperture, qMax(1.0, requestedAperture));
        return dimensions == 0 ? 0.0 : std::sqrt(result / dimensions);
    };

    int first = -1;
    int second = -1;
    double firstDistance = std::numeric_limits<double>::max();
    double secondDistance = std::numeric_limits<double>::max();
    for (int i = 0; i < profile.models.size(); ++i) {
        const double d = distance(profile.models[i]);
        if (d < firstDistance) {
            second = first;
            secondDistance = firstDistance;
            first = i;
            firstDistance = d;
        } else if (d < secondDistance) {
            second = i;
            secondDistance = d;
        }
    }
    LcpData::Model selected = profile.models[std::max(first, 0)];
    if (firstDistance == 0.0 || second < 0)
        return selected;
    const LcpData::Model &other = profile.models[second];
    // Inverse distance: the nearer model weighs more; other's share is the first's distance.
    const double denom = firstDistance + secondDistance;
    const double weight = denom > 0.0 ? firstDistance / denom : 0.0;
    const auto blend = [weight](auto &destination, const auto &source) {
        for (size_t i = 0; i < destination.size(); ++i)
            destination[i] = destination[i] * (1.0 - weight) +
                             source[i] * weight;
    };
    if (selected.hasGeometry && other.hasGeometry) {
        blend(selected.geometry, other.geometry);
        selected.geometryScale =
            selected.geometryScale * (1.0 - weight) + other.geometryScale * weight;
        selected.focalLengthX =
            selected.focalLengthX * (1.0 - weight) + other.focalLengthX * weight;
        selected.geometryCenterX =
            selected.geometryCenterX * (1.0 - weight) + other.geometryCenterX * weight;
        selected.geometryCenterY =
            selected.geometryCenterY * (1.0 - weight) + other.geometryCenterY * weight;
    } else if (other.hasGeometry) {
        selected.geometry = other.geometry;
        selected.hasGeometry = true;
    }
    if (selected.hasVignetting && other.hasVignetting) {
        blend(selected.vignetting, other.vignetting);
        selected.vignetteCenterX =
            selected.vignetteCenterX * (1.0 - weight) +
            other.vignetteCenterX * weight;
        selected.vignetteCenterY =
            selected.vignetteCenterY * (1.0 - weight) +
            other.vignetteCenterY * weight;
    } else if (other.hasVignetting) {
        selected.vignetting = other.vignetting;
        selected.vignetteCenterX = other.vignetteCenterX;
        selected.vignetteCenterY = other.vignetteCenterY;
        selected.hasVignetting = true;
    }
    if (selected.hasRedGreen && other.hasRedGreen) {
        blend(selected.redGreen, other.redGreen);
        selected.redCenterX =
            selected.redCenterX * (1.0 - weight) + other.redCenterX * weight;
        selected.redCenterY =
            selected.redCenterY * (1.0 - weight) + other.redCenterY * weight;
    } else if (other.hasRedGreen) {
        selected.redGreen = other.redGreen;
        selected.redCenterX = other.redCenterX;
        selected.redCenterY = other.redCenterY;
        selected.hasRedGreen = true;
    }
    if (selected.hasBlueGreen && other.hasBlueGreen) {
        blend(selected.blueGreen, other.blueGreen);
        selected.blueCenterX =
            selected.blueCenterX * (1.0 - weight) + other.blueCenterX * weight;
        selected.blueCenterY =
            selected.blueCenterY * (1.0 - weight) + other.blueCenterY * weight;
    } else if (other.hasBlueGreen) {
        selected.blueGreen = other.blueGreen;
        selected.blueCenterX = other.blueCenterX;
        selected.blueCenterY = other.blueCenterY;
        selected.hasBlueGreen = true;
    }
    return selected;
}

}

namespace {
std::shared_ptr<const DcpProfile> preparedDcp(const QString &path, QString *error)
{
    return std::static_pointer_cast<const DcpProfile>(PreparedProfileCache::acquire(path, "dcp-parser-v2",
        [](const QByteArray &bytes, QString *failure) -> PreparedProfileCache::Loaded {
            auto profile = std::make_shared<DcpProfile>();
            if (!profile->load(bytes, failure)) return {};
            return {profile, profile->accountedBytes()};
        }, error));
}
std::shared_ptr<const LcpData> preparedLcp(const QString &path, QString *error)
{
    return std::static_pointer_cast<const LcpData>(PreparedProfileCache::acquire(path, "lcp-parser-v2",
        [](const QByteArray &bytes, QString *failure) -> PreparedProfileCache::Loaded {
            auto profile = std::make_shared<LcpData>();
            if (!parseLcp(bytes, profile.get(), failure)) return {};
            const quint64 cost = sizeof(LcpData) + 8192 +
                quint64(profile->camera.capacity() + profile->lens.capacity() + profile->lensPrettyName.capacity()) * sizeof(QChar) +
                quint64(profile->models.capacity()) * sizeof(LcpData::Model);
            return {profile, cost};
        }, error));
}
}

PreparedProfileCache::Statistics preparedProfileCacheStats() { return PreparedProfileCache::statistics(); }
void configurePreparedProfileCache(quint64 bytes, int entries) { PreparedProfileCache::configure(bytes, entries); }
void clearPreparedProfileCache() { PreparedProfileCache::clear(); }

QString adobeProfileDirectory()
{
    const QString chosen = qEnvironmentVariable("IPR_ADOBE_CAMERARAW_DIR");
    if (!chosen.isEmpty())
        return chosen;
#ifdef Q_OS_WIN
    return QDir(qEnvironmentVariable("ProgramData", QStringLiteral("C:/ProgramData"))).filePath(QStringLiteral("Adobe/CameraRaw"));
#elif defined(Q_OS_MACOS)
    return QStringLiteral("/Library/Application Support/Adobe/CameraRaw");
#else
    const QString wslAdobeRoot = QStringLiteral("/mnt/c/ProgramData/Adobe/CameraRaw");
    return QDir(wslAdobeRoot).exists() ? wslAdobeRoot : QString();
#endif
}

bool adobeLensProfilesInstalled()
{
    const QString root = adobeProfileDirectory();
    if (root.isEmpty())
        return false;
    QDirIterator lenses(QDir(root).filePath(QStringLiteral("LensProfiles")), {QStringLiteral("*.lcp")},
                        QDir::Files, QDirIterator::Subdirectories);
    return lenses.hasNext();
}

QStringList defaultProfileDirectories()
{
    QStringList roots;
    roots.append(QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("profiles")));
    roots.append(QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("../Resources/profiles")));
    roots.append(QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("../share/IPR/profiles")));
    roots.append(QStandardPaths::locateAll(QStandardPaths::GenericDataLocation,
        QStringLiteral("IPR/profiles"), QStandardPaths::LocateDirectory));
    roots.append(QDir::current().filePath(QStringLiteral("profiles")));
    const QString appData = QStandardPaths::writableLocation(
        QStandardPaths::AppDataLocation);
    if (!appData.isEmpty())
        roots.append(QDir(appData).filePath(QStringLiteral("profiles")));
    const QString adobeRoot = adobeProfileDirectory();
    if (!adobeRoot.isEmpty())
        roots.append(adobeRoot);
    roots.removeDuplicates();
    return roots;
}

DcpCameraData dcpCameraData(const QString &path)
{
    const auto profile = preparedDcp(path, nullptr);
    return profile ? profile->cameraData() : DcpCameraData{};
}

bool dcpMatchesCamera(const QString &path, const QString &make, const QString &model)
{
    const auto profile = preparedDcp(path, nullptr);
    return profile && profile->matches(make, model, path);
}

bool isIprProfile(const QString &path)
{
    const auto profile = preparedDcp(path, nullptr);
    return profile && profile->profileName.startsWith(QStringLiteral("IPR "));
}

namespace {

// What the searches of the profile folders found, until forgetSelections().
template<typename Found>
struct Remembered
{
    QMutex mutex;
    QHash<QString, Found> found;
};

Remembered<Selection> &rememberedSelections()
{
    static Remembered<Selection> remembered;
    return remembered;
}

Remembered<QStringList> &rememberedDcpLists()
{
    static Remembered<QStringList> remembered;
    return remembered;
}

} // namespace

void forgetDcpProfiles()
{
    QMutexLocker locker(&rememberedDcpLists().mutex);
    rememberedDcpLists().found.clear();
}

void forgetSelections()
{
    forgetDcpProfiles();
    QMutexLocker locker(&rememberedSelections().mutex);
    rememberedSelections().found.clear();
    if (const QString fileName = persistentSelectionCacheFile(); !fileName.isEmpty())
        QSettings(fileName, QSettings::IniFormat).clear();
}

QStringList availableDcpProfiles(const QString &make, const QString &model,
                                 const QStringList &directories)
{
    if (model.trimmed().isEmpty())
        return {};
    const auto roots = directories.isEmpty() ? defaultProfileDirectories() : directories;
    const QString key = make + QLatin1Char('|') + model + QLatin1Char('|') + roots.join('|');
    auto &[mutex, cache] = rememberedDcpLists();
    {
        QMutexLocker lock(&mutex);
        if (cache.contains(key))
            return cache.value(key);
    }
    // Listed without the lock, which must not stay held while the folder is read.
    QStringList paths;
    const auto configured = selectionFromManifests(roots, make, model, {}, {});
    if (!configured.dcpPath.isEmpty() && dcpMatchesCamera(configured.dcpPath, make, model))
        paths.append(configured.dcpPath);
    const QString modelKey = normalized(model);
    for (const auto &root : roots) {
        QDirIterator iterator(root, {QStringLiteral("*.dcp"), QStringLiteral("*.DCP")},
                              QDir::Files, QDirIterator::Subdirectories);
        while (iterator.hasNext()) {
            const QString path = iterator.next();
            // Avoid loading thousands of unrelated Adobe profiles.
            if (normalized(QFileInfo(path).completeBaseName()).contains(modelKey) &&
                dcpMatchesCamera(path, make, model))
                paths.append(QFileInfo(path).canonicalFilePath());
        }
    }
    paths.removeDuplicates();
    std::sort(paths.begin(), paths.end());
    QMutexLocker lock(&mutex);
    cache.insert(key, paths);
    return paths;
}

namespace {

// The files whose base name, normalized, contains `key` (none for an empty key).
QStringList namedAfter(const QStringList &files, const QString &key)
{
    QStringList named;
    if (!key.isEmpty())
        for (const QString &path : files)
            if (normalized(QFileInfo(path).completeBaseName()).contains(key))
                named.append(path);
    return named;
}

// What an LCP file name surely shares with the lens model the decoder reports: the
// focal range ("70-200mm" in "70-200mm F2.8 DG OS HSM | Sports 018" and in
// "Canon (SIGMA 70-200mm F2.8 DG OS HSM S018) - RAW"). The whole model otherwise.
// Adobe publishes a corrected profile beside the former, "… Z) v2 - RAW.lcp" after "… Z) - RAW.lcp":
// true for a later version of the same file.
bool newerVersion(const QString &path, const QString &current)
{
    static const QRegularExpression versioned(QStringLiteral("^(.*?)(?: v(\\d+))?((?: - RAW)?\\.lcp)$"),
                                              QRegularExpression::CaseInsensitiveOption);
    const auto a = versioned.match(QFileInfo(path).fileName()), b = versioned.match(QFileInfo(current).fileName());
    return a.hasMatch() && b.hasMatch() && a.captured(1).compare(b.captured(1), Qt::CaseInsensitive) == 0 &&
           a.captured(3).compare(b.captured(3), Qt::CaseInsensitive) == 0 && a.captured(2).toInt() > b.captured(2).toInt();
}

QString lensNameKey(const QString &lensModel)
{
    const auto focal = lensNumbers().front().match(lensModel);
    return normalized(focal.hasMatch() ? focal.captured(0) : lensModel);
}

// Whether the lens names at the beginning of an LCP file can be this lens's; true when they are not
// there, where only the whole file tells.
bool mayBeForLens(const QString &path, const QString &lensMake, const QString &lensModel)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return false;
    const QString head = QString::fromUtf8(file.read(8192));
    static const QRegularExpression names(QStringLiteral("\\b(?:Lens|LensPrettyName|LensModelRestriction)\\s*=\\s*\"([^\"]*)\""),
                                          QRegularExpression::CaseInsensitiveOption);
    auto found = names.globalMatch(head);
    if (!found.hasNext())
        return true;
    while (found.hasNext())
        if (lensMatchScore(found.next().captured(1), lensMake, lensModel) > 0)
            return true;
    return false;
}

// Searches the profile directories: a manifest's choice first, then every DCP and
// LCP file. Stops at the first sign of cancellation and sets *interrupted, so that
// an incomplete search is never cached.
Selection searchProfiles(const QString &cameraMake, const QString &cameraModel,
                         const QString &lensMake, const QString &lensModel,
                         const QStringList &roots, const std::function<bool()> &cancelled,
                         bool *interrupted)
{
    const auto stop = [&] {
        if (!cancelled || !cancelled())
            return false;
        *interrupted = true;
        return true;
    };
    Selection selection = selectionFromManifests(roots, cameraMake, cameraModel,
                                                 lensMake, lensModel);
    if (!selection.dcpPath.isEmpty() || !selection.lcpPath.isEmpty())
        return selection;
    QStringList dcpFiles;
    QStringList lcpFiles;
    for (const QString &root : roots) {
        if (!QDir(root).exists())
            continue;
        QDirIterator iterator(root, QDir::Files, QDirIterator::Subdirectories);
        while (iterator.hasNext()) {
            if (stop())
                return {};
            const QString path = iterator.next();
            const QString suffix = QFileInfo(path).suffix().toCaseFolded();
            if (suffix == QStringLiteral("dcp"))
                dcpFiles.append(path);
            else if (suffix == QStringLiteral("lcp"))
                lcpFiles.append(path);
        }
    }
    dcpFiles.removeDuplicates();
    lcpFiles.removeDuplicates();
    std::sort(dcpFiles.begin(), dcpFiles.end());
    std::sort(lcpFiles.begin(), lcpFiles.end());

    // The files whose name carries the camera model, or the lens's focal range, are
    // read first: the Adobe folder holds thousands of profiles (4,418 DCP and 3,633
    // LCP here, about a minute to parse) and names each after its camera or lens. The
    // others come only when none of those fits: for a camera, those that are not
    // Adobe's; for a lens, those that say at their beginning that they may be its.
    const QStringList namedDcp = namedAfter(dcpFiles, normalized(cameraModel));
    QStringList otherDcp;
    if (!normalized(cameraModel).isEmpty()) {
        const QString adobe = QDir::cleanPath(adobeProfileDirectory()) + QLatin1Char('/');
        for (const QString &path : std::as_const(dcpFiles))
            if (adobe.size() == 1 || !QDir::cleanPath(path).startsWith(adobe, Qt::CaseInsensitive))
                otherDcp.append(path);
    }
    for (const QStringList *candidates : std::initializer_list<const QStringList *>{&namedDcp, &otherDcp}) {
        for (const QString &path : *candidates) {
            if (stop())
                return {};
            const auto profile = preparedDcp(path, nullptr);
            if (profile && profile->matches(cameraMake, cameraModel, path)) {
                selection.dcpPath = path;
                break;
            }
        }
        if (!selection.dcpPath.isEmpty())
            break;
    }
    if (normalized(lensModel).isEmpty())
        return selection;
    const QStringList namedLcp = namedAfter(lcpFiles, lensNameKey(lensModel));
    for (const QStringList *candidates : std::initializer_list<const QStringList *>{&namedLcp, &lcpFiles}) {
        int bestLcpScore = 0;
        for (const QString &path : *candidates) {
            if (stop())
                return {};
            if (candidates == &lcpFiles && !mayBeForLens(path, lensMake, lensModel))
                continue;
            const auto profile = preparedLcp(path, nullptr);
            if (!profile)
                continue;
            const int score = lcpMatchScore(*profile, cameraMake, cameraModel,
                                            lensMake, lensModel);
            if (score > bestLcpScore || (score > 0 && score == bestLcpScore && newerVersion(path, selection.lcpPath))) {
                selection.lcpPath = path;
                bestLcpScore = score;
            }
        }
        if (bestLcpScore > 0)
            break;
    }
    return selection;
}

} // namespace

Selection findProfiles(const QString &cameraMake, const QString &cameraModel,
                       const QString &lensMake, const QString &lensModel,
                       const QStringList &profileDirectories,
                       const std::function<bool()> &cancelled)
{
    bool interrupted = false;
    if (!profileDirectories.isEmpty())
        return searchProfiles(cameraMake, cameraModel, lensMake, lensModel, profileDirectories,
                              cancelled, &interrupted);
    auto &[cacheMutex, selectionCache] = rememberedSelections();
    const QStringList roots = defaultProfileDirectories();
    const QString cacheKey = persistentSelectionKey(
        cameraMake, cameraModel, lensMake, lensModel, roots);
    {
        QMutexLocker locker(&cacheMutex);
        const auto cached = selectionCache.constFind(cacheKey);
        if (cached != selectionCache.cend())
            return cached.value();
        Selection restored;
        if (restorePersistentSelection(cacheKey, &restored)) {
            selectionCache.insert(cacheKey, restored);
            return restored;
        }
    }
    // Searched without the lock: a first search can read thousands of files. It must
    // not hold up the other photos' searches, nor leave a static mutex locked if the
    // program ends meanwhile; two concurrent first searches only repeat the work.
    const Selection selection = searchProfiles(cameraMake, cameraModel, lensMake, lensModel, roots,
                                               cancelled, &interrupted);
    if (interrupted)
        return {};
    if (qEnvironmentVariableIsSet("IPR_LOG_RAW_TIMING")) {
        qInfo().noquote()
            << QStringLiteral("IPR profile selection cache | storing | dcp=%1 | lcp=%2")
                   .arg(selection.dcpPath, selection.lcpPath);
    }
    QMutexLocker locker(&cacheMutex);
    storePersistentSelection(cacheKey, selection);
    selectionCache.insert(cacheKey, selection);
    return selection;
}

DcpWorkingContext sharedCopy(const DcpWorkingContext &context)
{
    DcpWorkingContext copy;
    copy.cameraRgb = context.cameraRgb.share();
    copy.profilePath = context.profilePath;
    copy.sourceKelvin = context.sourceKelvin;
    copy.cameraNeutral = context.cameraNeutral;
    copy.options = context.options;
    copy.preLensCameraRgb = context.preLensCameraRgb.share();
    copy.lcpPath = context.lcpPath;
    copy.capture = context.capture;
    copy.lensOptions = context.lensOptions;
    return copy;
}

double autoBlackLevel(std::optional<double> sceneLuminance)
{
    if (!sceneLuminance || !std::isfinite(*sceneLuminance) || *sceneLuminance < 0.0)
        return AutoBlackRenderLevel;
    return AutoBlackRenderLevel * std::min(1.0, std::sqrt(*sceneLuminance / AutoBlackSceneReference));
}

std::optional<double> autoBlackSceneLuminance(const QString &profilePath, const ipr::Image &cameraRgb,
                                              double whiteBalanceKelvin)
{
    const auto profile = preparedDcp(profilePath, nullptr);
    return profile ? profile->sceneLuminance(cameraRgb, whiteBalanceKelvin) : std::nullopt;
}

bool applyDcp(const QString &fileName, ipr::Image &cameraRgb,
              double whiteBalanceKelvin, QString *error,
              const DcpRenderOptions &options)
{
    const auto profile = preparedDcp(fileName, error);
    if (!profile)
        return false;
    return profile->apply(cameraRgb, whiteBalanceKelvin, error, options);
}

bool whiteBalanceGains(const DcpWorkingContext &source, int temperature, int tint,
                       ipr::Vec3d &gains, QString *error)
{
    const auto profile = preparedDcp(source.profilePath, error);
    return profile &&
        profile->whiteBalanceGains(source.sourceKelvin, source.cameraNeutral,
                                  temperature, tint, gains, error);
}

WhiteBalanceGains whiteBalanceGainsFor(const DcpWorkingContext &source, QString *error)
{
    auto profile = preparedDcp(source.profilePath, error);
    if (!profile)
        return {};
    return [profile = std::move(profile), kelvin = source.sourceKelvin, neutral = source.cameraNeutral](
               int temperature, int tint, ipr::Vec3d &gains) {
        return profile->whiteBalanceGains(kelvin, neutral, temperature, tint, gains, nullptr);
    };
}

bool renderFromCameraSignal(const DcpWorkingContext &source, int temperature, int tint,
                            double exposureEv, ipr::Image &linearRgb, QString *error,
                            const LocalValues::Maps &local)
{
    if (source.cameraRgb.empty() || source.cameraRgb.depth() != ipr::Depth::F32 || source.cameraRgb.channels() != 3) {
        if (error) *error = UserMessage::logged(QCoreApplication::translate("CameraProfileEngine", "IPR ne peut pas utiliser ce profil couleur. Choisissez un profil compatible avec le boîtier."), "Source capteur DCP absente.");
        return false;
    }
    const auto profile = preparedDcp(source.profilePath, error);
    ipr::Vec3d gains;
    if (!profile ||
        !profile->whiteBalanceGains(source.sourceKelvin, source.cameraNeutral,
                                   temperature, tint, gains, error)) return false;
    if (!std::isfinite(exposureEv) || std::abs(exposureEv) > 10.0) {
        if (error) *error = QStringLiteral("Exposition hors domaine.");
        return false;
    }
    const ipr::Image &localExposure = local[LocalValues::Exposure];
    const ipr::Image &localTemperature = local[LocalValues::Temperature];
    const ipr::Image &localTint = local[LocalValues::Tint];
    const ipr::Size size = source.cameraRgb.size();
    if (!LocalValues::fits(localExposure, size) || !LocalValues::fits(localTemperature, size) ||
        !LocalValues::fits(localTint, size)) {
        if (error) *error = QCoreApplication::translate("CameraProfileEngine", "Carte de valeurs locales incompatible avec le signal capteur.");
        return false;
    }
    const auto applyLocalExposure = [&](ipr::Image &signal) {
        if (localExposure.empty()) return;
        // Scene-linear like the global exposure, before the profile's tone curve.
        ipr::parallelRows(signal.height(), [&](int first, int last) {
            for (int y = first; y < last; ++y) {
                auto *row = signal.mutableRow<ipr::Vec3f>(y);
                const float *values = localExposure.row<float>(y);
                for (int x = 0; x < signal.width(); ++x)
                    if (values[x] != 0.0f) row[x] *= static_cast<float>(std::exp2(double(values[x])));
            }
        });
    };
    const auto illuminantKelvin = [&](int kelvin, int tintValue) {
        return kelvin == int(std::lround(source.sourceKelvin)) && tintValue == 0
            ? source.sourceKelvin : double(kelvin);
    };

    // Each illuminant holds the profile's hue table: 512 of them stay small.
    constexpr int MaxLocalIlluminants = 512;
    const LocalValues::Combinations combinations(
        {{float(temperature), &localTemperature, 1.0f, 2000.0f, 50000.0f, 25.0f},
         {float(tint), &localTint, 1.0f, -150.0f, 150.0f, 1.0f}},
        size, MaxLocalIlluminants);
    ipr::Image rgb;
    if (combinations.active()) {
        struct Prepared { ipr::Vec3f gains; DcpProfile::Illuminant illuminant; };
        std::vector<Prepared> prepared(size_t(combinations.count()));
        for (int index = 0; index < combinations.count(); ++index) {
            const LocalValues::Combinations::Values v = combinations.values(index);
            const int kelvin = int(std::lround(v[0])), tintValue = int(std::lround(v[1]));
            ipr::Vec3d pixelGains;
            if (!profile->whiteBalanceGains(source.sourceKelvin, source.cameraNeutral, kelvin, tintValue,
                                            pixelGains, error) ||
                !profile->prepareIlluminant(illuminantKelvin(kelvin, tintValue), prepared[size_t(index)].illuminant, error))
                return false;
            pixelGains *= std::exp2(exposureEv);
            prepared[size_t(index)].gains = ipr::Vec3f(pixelGains);
        }
        rgb = ipr::Image::create(size, ipr::Depth::F32, 3);
        ipr::parallelRows(rgb.height(), [&](int first, int last) {
            for (int y = first; y < last; ++y) {
                const auto *in = source.cameraRgb.row<ipr::Vec3f>(y);
                auto *out = rgb.mutableRow<ipr::Vec3f>(y);
                auto indices = combinations.row(y);
                for (int x = 0; x < rgb.width(); ++x) {
                    const ipr::Vec3f &g = prepared[size_t(indices.at(x))].gains;
                    out[x] = ipr::Vec3f(in[x][0] * g[0], in[x][1] * g[1], in[x][2] * g[2]);
                }
            }
        });
        applyLocalExposure(rgb);
        const auto illuminants = [&](int y) {
            return [&prepared, indices = combinations.row(y)](int x) mutable -> const DcpProfile::Illuminant & {
                return prepared[size_t(indices.at(x))].illuminant;
            };
        };
        if (!profile->apply(rgb, illuminants, error, source.options)) return false;
    } else {
        gains *= std::exp2(exposureEv);
        rgb = ipr::transformed(source.cameraRgb, ipr::Matrix33f(
            float(gains[0]),0,0, 0,float(gains[1]),0, 0,0,float(gains[2])));
        applyLocalExposure(rgb);
        if (!profile->apply(rgb, illuminantKelvin(temperature, tint), error, source.options)) return false;
    }
    linearRgb = std::move(rgb);
    return true;
}

QString laterLcpVersion(const QString &path)
{
    QString latest = path;
    if (!path.isEmpty())
        for (const QFileInfo &file : QFileInfo(path).absoluteDir().entryInfoList({QStringLiteral("*.lcp")}, QDir::Files, QDir::Name))
            if (newerVersion(file.filePath(), latest))
                latest = file.absoluteFilePath();
    return latest == path ? QString() : latest;
}

bool lcpMatchesLens(const QString &path, const QString &cameraMake,
                    const QString &cameraModel, const QString &lensMake,
                    const QString &lensModel)
{
    if (LensfunProfiles::isProfile(path))
        return LensfunProfiles::matchesLens(path, cameraMake, cameraModel, lensMake, lensModel);
    const auto profile = preparedLcp(path, nullptr);
    return profile && lcpMatchScore(*profile, cameraMake, cameraModel, lensMake, lensModel) > 0;
}

namespace {

// Where the distorted photo is read for a pixel at (dx, dy) of the corrected one, both in units
// of the focal length from the geometry centre.
inline void distortedOffset(const LcpData::Model &model, double dx, double dy, double &sx, double &sy)
{
    const double r2 = dx * dx + dy * dy;
    const double radial = 1.0 + r2 * (model.geometry[0] + r2 * (model.geometry[1] + r2 * model.geometry[2]));
    const double tangentialX = model.geometry[3] * dy + model.geometry[4] * dx;
    const double tangentialY = model.geometry[3] * dx + model.geometry[4] * dy;
    sx = model.geometryScale * (radial * dx + 2.0 * tangentialX * dx + model.geometry[4] * r2);
    sy = model.geometryScale * (radial * dy + 2.0 * tangentialY * dy + model.geometry[3] * r2);
}

// What the parameters make of the photo at hand, out to its farthest corner: their size says nothing, a
// telephoto's being huge. A corrected radius must be read further out than the one before, and not far
// from its own place; `reach` is the corner's, in units of the focal length.
bool soundRadial(const std::array<double, 5> &parameters, double factor, double reach, double lowest, double highest)
{
    double before = 0.0;
    for (int step = 1; step <= 64; ++step) {
        const double r = reach * step / 64.0, r2 = r * r;
        const double ratio = factor * (1.0 + r2 * (parameters[0] + r2 * (parameters[1] + r2 * parameters[2])));
        if (!(ratio >= lowest && ratio <= highest && r * ratio > before))
            return false;
        before = r * ratio;
    }
    return true;
}

// The enlargement that leaves no corrected pixel without source, as Lightroom does with a profile
// that does not refuse it (AutoScale): a pincushion correction pulls the edges in, a barrel one
// needs none (1). Every pixel of the frame's border must read inside the photo.
double fillingZoom(const LcpData::Model &model, int width, int height, double cx, double cy, double scale)
{
    const auto inside = [&](double zoom) {
        const auto reads = [&](double x, double y) {
            double sx = 0.0, sy = 0.0;
            distortedOffset(model, (x - cx) / (scale * zoom), (y - cy) / (scale * zoom), sx, sy);
            const double px = cx + sx * scale, py = cy + sy * scale;
            return px >= 0.0 && py >= 0.0 && px <= width - 1.0 && py <= height - 1.0;
        };
        for (int x = 0; x < width; ++x)
            if (!reads(x, 0) || !reads(x, height - 1)) return false;
        for (int y = 0; y < height; ++y)
            if (!reads(0, y) || !reads(width - 1, y)) return false;
        return true;
    };
    if (inside(1.0)) return 1.0;
    double low = 1.0, high = 2.0;
    if (!inside(high)) return high;   // beyond any lens profile: the edges stay replicated
    for (int step = 0; step < 40; ++step) {
        const double middle = 0.5 * (low + high);
        (inside(middle) ? high : low) = middle;
    }
    return high;
}

} // namespace

bool applyLcp(const QString &fileName, ipr::Image &linearRgb,
              const CaptureSettings &capture, QString *error,
              const LcpRenderOptions &options, LcpApplied *applied)
{
    if (LensfunProfiles::isProfile(fileName))
        return LensfunProfiles::apply(fileName, linearRgb, capture, error, options, applied);
    if (applied) *applied = {};
    const auto profile = preparedLcp(fileName, error);
    if (!profile)
        return false;
    if (linearRgb.empty() || linearRgb.depth() != ipr::Depth::F32 || linearRgb.channels() != 3) {
        if (error)
            *error = UserMessage::logged(QCoreApplication::translate("CameraProfileEngine", "IPR ne peut pas utiliser ce profil d’objectif. Vérifiez qu’il correspond à l’objectif de la photo."), "L'image corrigée par LCP doit être RGB flottante.");
        return false;
    }
    const int width = linearRgb.width(), height = linearRgb.height();

    LcpData::Model model = selectLcpModel(*profile, capture);
    // The profile's models work in units of the focal length, in pixels: from the profile
    // when it gives it, else from the lens's 35 mm equivalent, as the format defines it. The
    // same parameters then fit whatever sensor the lens is on.
    const double longSide = double(std::max(width, height));
    const double capturedFocal = capture.focalLengthMm > 0.0 ? capture.focalLengthMm : model.focalLength;
    const double equivalentFocal = capture.sensorWidthMm > 0.0 ? capturedFocal * 36.0 / capture.sensorWidthMm : capturedFocal;
    const double scale = model.focalLengthX > 0.0 ? model.focalLengthX * longSide
                       : equivalentFocal > 0.0 ? equivalentFocal / 35.0 * longSide : longSide;
    const double cx = model.geometryCenterX * width;
    const double cy = model.geometryCenterY * height;
    // A model that would fold the photo, or throw its colours apart, is no correction: it is left out, and
    // told as not applied.
    const double reach = std::hypot(std::max(cx, width - cx), std::max(cy, height - cy)) / scale;
    model.hasGeometry = model.hasGeometry && soundRadial(model.geometry, model.geometryScale, reach, 0.3, 3.0);
    model.hasRedGreen = model.hasRedGreen && soundRadial(model.redGreen, 1.0, reach, 0.3, 3.0);
    model.hasBlueGreen = model.hasBlueGreen && soundRadial(model.blueGreen, 1.0, reach, 0.3, 3.0);
    const bool geometry = options.lensCorrection && model.hasGeometry;
    // The corrected image is enlarged about the geometry centre until it fills the frame; the
    // chromatic and vignetting models are read where the pixel was before that enlargement.
    const double zoom = geometry && model.autoScale ? fillingZoom(model, width, height, cx, cy, scale) : 1.0;
    // Without enlargement, the coordinates are used as they are, to the last bit.
    const auto unzoomedX = [&](double x) { return zoom == 1.0 ? x : cx + (x - cx) / zoom; };
    const auto unzoomedY = [&](double y) { return zoom == 1.0 ? y : cy + (y - cy) / zoom; };
    const auto zoomedX = [&](double x) { return zoom == 1.0 ? x : cx + (x - cx) * zoom; };
    const auto zoomedY = [&](double y) { return zoom == 1.0 ? y : cy + (y - cy) * zoom; };
    ipr::Image mapX = ipr::Image::create(linearRgb.size(), ipr::Depth::F32, 1);
    ipr::Image mapY = ipr::Image::create(linearRgb.size(), ipr::Depth::F32, 1);
    ipr::parallelRows(height, [&](int first, int last) {
        for (int y = first; y < last; ++y) {
            float *mx = mapX.mutableRow<float>(y);
            float *my = mapY.mutableRow<float>(y);
            const double dy = (y - cy) / (scale * zoom);
            for (int x = 0; x < width; ++x) {
                double sx = 0.0, sy = 0.0;
                distortedOffset(model, (x - cx) / (scale * zoom), dy, sx, sy);
                mx[x] = float(cx + sx * scale);
                my[x] = float(cy + sy * scale);
            }
        }
    });

    // New pixels for the geometry; without it, the vignetting changes the given ones in place.
    ipr::Image geometryCorrected = geometry
        ? ipr::remapped(linearRgb, mapX, mapY, ipr::Resampling::Linear, ipr::Outside::LastPixel)
        : std::move(linearRgb);

    if (options.chromaticAberration && (model.hasRedGreen || model.hasBlueGreen)) {
        std::vector<ipr::Image> channels = ipr::splitChannels(geometryCorrected);
        const auto correctChromaticChannel = [&](int channel,
                                                 const std::array<double, 5> &ca,
                                                 double centerX,
                                                 double centerY) {
            ipr::Image caX = ipr::Image::create({width, height}, ipr::Depth::F32, 1);
            ipr::Image caY = ipr::Image::create({width, height}, ipr::Depth::F32, 1);
            const double caCx = centerX * width;
            const double caCy = centerY * height;
            ipr::parallelRows(height, [&](int first, int last) {
                for (int y = first; y < last; ++y) {
                    float *mx = caX.mutableRow<float>(y);
                    float *my = caY.mutableRow<float>(y);
                    for (int x = 0; x < width; ++x) {
                        const double dx = (unzoomedX(x) - caCx) / scale;
                        const double dy = (unzoomedY(y) - caCy) / scale;
                        const double r2 = dx * dx + dy * dy;
                        const double radial = 1.0 + r2 *
                            (ca[0] + r2 * (ca[1] + r2 * ca[2]));
                        const double tx = ca[3] * dy + ca[4] * dx;
                        const double ty = ca[3] * dx + ca[4] * dy;
                        // Read in the enlarged image, where the unzoomed point now lies.
                        mx[x] = float(zoomedX(caCx + (radial * dx + 2.0 * tx * dx + ca[4] * r2) * scale));
                        my[x] = float(zoomedY(caCy + (radial * dy + 2.0 * ty * dy + ca[3] * r2) * scale));
                    }
                }
            });
            const ipr::Image corrected = ipr::remapped(geometryCorrected, caX, caY, ipr::Resampling::Linear, ipr::Outside::LastPixel);
            channels[size_t(channel)] = ipr::channel(corrected, channel);
        };
        if (model.hasRedGreen)
            correctChromaticChannel(0, model.redGreen,
                                    model.redCenterX, model.redCenterY);
        if (model.hasBlueGreen)
            correctChromaticChannel(2, model.blueGreen,
                                    model.blueCenterX, model.blueCenterY);
        geometryCorrected = ipr::merged(channels);
    }

    if (options.lensCorrection && model.hasVignetting) {
        if (geometryCorrected.frozen())   // shared pixels are copied, never written
            geometryCorrected = geometryCorrected.clone();
        const double vignetteCx = model.vignetteCenterX * width;
        const double vignetteCy = model.vignetteCenterY * height;
        ipr::parallelRows(height, [&](int first, int last) {
            for (int y = first; y < last; ++y) {
                ipr::Vec3f *row = geometryCorrected.mutableRow<ipr::Vec3f>(y);
                for (int x = 0; x < width; ++x) {
                    const double dx = (unzoomedX(x) - vignetteCx) / scale;
                    const double dy = (unzoomedY(y) - vignetteCy) / scale;
                const double r2 = dx * dx + dy * dy;
                const double opticalAttenuation =
                    1.0 + r2 *
                              (model.vignetting[0] + r2 *
                               (model.vignetting[1] +
                                r2 * model.vignetting[2]));
                const double correction =
                    opticalAttenuation > 1e-6 ? 1.0 / opticalAttenuation : 4.0;
                const double gain = qBound(
                    0.25, correction, 4.0);
                    row[x] *= float(gain);
                }
            }
        });
    }

    if (applied) {
        applied->geometry = geometry;
        applied->zoom = zoom;
        applied->vignetting = options.lensCorrection && model.hasVignetting;
        applied->chromaticAberration = options.chromaticAberration && (model.hasRedGreen || model.hasBlueGreen);
    }
    linearRgb = std::move(geometryCorrected);
    return true;
}

}
