#include "PhotoInfo.h"

#include "ColorLabel.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QFileInfo>
#include <QLocale>

#include <cmath>

namespace PhotoInfo {

QString focalLength(double millimeters)
{
    if (!std::isfinite(millimeters) || millimeters <= 0.0)
        return {};
    const int decimals = std::abs(millimeters - std::round(millimeters)) < 0.05 ? 0 : 1;
    return QStringLiteral("%1 mm").arg(QLocale().toString(millimeters, 'f', decimals));
}

QString exposureTime(double seconds)
{
    if (!std::isfinite(seconds) || seconds <= 0.0)
        return {};
    if (seconds >= 1.0) {
        const int decimals = seconds < 10.0 && std::abs(seconds - std::round(seconds)) >= 0.01 ? 1 : 0;
        return QStringLiteral("%1 s").arg(QLocale().toString(seconds, 'f', decimals));
    }
    const int denominator = static_cast<int>(std::lround(1.0 / seconds));
    return denominator > 0 ? QStringLiteral("1/%1 s").arg(denominator) : QString{};
}

QString summary(const Facts &facts)
{
    if (facts.fullSize.isEmpty())
        return {};
    const ImageMetadata &metadata = facts.metadata;
    QString info = QCoreApplication::translate("PhotoInfo", "%1 × %2 px — %3")
                       .arg(facts.fullSize.width())
                       .arg(facts.fullSize.height())
                       .arg(QFileInfo(facts.displayedFile).fileName());   // not a photo still waiting for memory
    if (!metadata.cameraModel.isEmpty())
        info += QStringLiteral(" — ") + metadata.cameraModel;
    if (!metadata.lensModel.isEmpty())
        info += QStringLiteral(" / ") + metadata.lensModel;
    if (!metadata.dcpProfile.isEmpty())
        info += QStringLiteral(" — DCP: ") + facts.cameraProfileName;
    if (!metadata.lcpProfile.isEmpty())
        info += QStringLiteral(" — LCP: ") + metadata.lcpProfile;
    if (!facts.colorProfile.isEmpty())
        info += QStringLiteral(" — Couleur: ") + facts.colorProfile;
    if (metadata.opticalBlackLevelEstimated)
        info += QCoreApplication::translate("PhotoInfo", " — niveau noir estimé");
    return info;
}

QVariantMap details(const Facts &facts)
{
    if (facts.file.isEmpty())
        return {};
    const ImageMetadata &metadata = facts.metadata;
    const QFileInfo fileInfo(facts.file);
    QStringList cameraParts;
    if (!metadata.cameraMake.isEmpty())
        cameraParts.append(metadata.cameraMake);
    if (!metadata.cameraModel.isEmpty())
        cameraParts.append(metadata.cameraModel);
    const QString camera = cameraParts.join(QLatin1Char(' '));
    const QDateTime date = metadata.captureDate.isValid() ? metadata.captureDate : fileInfo.lastModified();
    const QString dimensions = facts.fullSize.isEmpty()
        ? QString()
        : QCoreApplication::translate("PhotoInfo", "%1 × %2 px").arg(facts.fullSize.width()).arg(facts.fullSize.height());
    const auto orUnknown = [](const QString &value, const char *unknown) {
        return value.isEmpty() ? QCoreApplication::translate("PhotoInfo", unknown) : value;
    };
    const QString unknownDate = QCoreApplication::translate("PhotoInfo", "Non renseignée");
    return {
        {QStringLiteral("name"), fileInfo.fileName()},
        {QStringLiteral("importDecoder"), facts.provenance.decoderId},
        {QStringLiteral("importDecoderVersion"), facts.provenance.decoderVersion},
        {QStringLiteral("importColorOrigin"), int(facts.provenance.colorOrigin)},
        {QStringLiteral("importSourceProfile"), facts.provenance.sourceProfile},
        {QStringLiteral("importWarnings"), facts.importWarnings},
        {QStringLiteral("date"), date.isValid() ? QLocale().toString(date, QLocale::ShortFormat) : unknownDate},
        {QStringLiteral("location"), orUnknown(metadata.location, QT_TRANSLATE_NOOP("PhotoInfo", "Non renseigné"))},
        {QStringLiteral("storage"), fileInfo.absolutePath()},
        {QStringLiteral("rating"), facts.rating > 0 ? QString::number(facts.rating) + QStringLiteral(" / 5") : unknownDate},
        {QStringLiteral("colorLabel"), orUnknown(ColorLabel::displayName(facts.colorLabel), QT_TRANSLATE_NOOP("PhotoInfo", "Aucun"))},
        {QStringLiteral("flagged"), facts.flagged},
        {QStringLiteral("brand"), orUnknown(camera, QT_TRANSLATE_NOOP("PhotoInfo", "Non renseignée"))},
        {QStringLiteral("lens"), orUnknown(metadata.lensModel, QT_TRANSLATE_NOOP("PhotoInfo", "Non renseigné"))},
        {QStringLiteral("iso"), metadata.iso > 0 ? QStringLiteral("ISO %1").arg(metadata.iso) : QString{}},
        {QStringLiteral("focalLength"), focalLength(metadata.focalLengthMm)},
        {QStringLiteral("exposureTime"), exposureTime(metadata.exposureSeconds)},
        {QStringLiteral("format"), metadata.format.toUpper()},
        {QStringLiteral("dimensions"), dimensions},
        {QStringLiteral("fileSize"), QLocale().formattedDataSize(fileInfo.size())}
    };
}

} // namespace PhotoInfo
