#include "DisplayColor.h"

#include "ColorPipeline.h"
#include "WorkingColorSpace.h"

#include <QColorTransform>
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QtGui/qrgbafloat.h>

#include <algorithm>
#include <cmath>

namespace DisplayColor {

namespace {

// The monitor's linear RGB to linear Rec.2020, column by column: Qt's conversion of each primary
// at full strength (the monitor's primaries lie inside Rec.2020, nothing is clipped).
ipr::Matrix33d monitorToWorking(const QColorSpace &monitorLinear)
{
    const QColorTransform transform = monitorLinear.transformationToColorSpace(ColorPipeline::workingColorSpace());
    ipr::Matrix33d matrix;
    const QRgbaFloat32 primaries[3] = {{1, 0, 0, 1}, {0, 1, 0, 1}, {0, 0, 1, 1}};
    for (int column = 0; column < 3; ++column) {
        const QRgbaFloat32 working = transform.map(primaries[column]);
        matrix(0, column) = working.r;
        matrix(1, column) = working.g;
        matrix(2, column) = working.b;
    }
    return matrix;
}

bool finite(const ipr::Matrix33d &m)
{
    for (int r = 0; r < 3; ++r)
        for (int c = 0; c < 3; ++c)
            if (!std::isfinite(m(r, c))) return false;
    return true;
}

QString unreadable()
{
    return QCoreApplication::translate("DisplayColor", "Le profil ICC de l’écran est illisible.");
}

} // namespace

std::shared_ptr<const Profile> Profile::srgb()
{
    static const std::shared_ptr<const Profile> profile = fromColorSpace(QColorSpace(QColorSpace::SRgb));
    return profile;
}

std::shared_ptr<const Profile> Profile::fromIcc(const QByteArray &icc, QString *error)
{
    const QColorSpace space = QColorSpace::fromIccProfile(icc);
    if (!space.isValid()) {
        if (error) *error = unreadable();
        return {};
    }
    return fromColorSpace(space, error);
}

std::shared_ptr<const Profile> Profile::fromColorSpace(const QColorSpace &space, QString *error)
{
    if (!space.isValid() || space.colorModel() != QColorSpace::ColorModel::Rgb) {
        if (error) *error = unreadable();
        return {};
    }
    if (!space.isValidTarget()) {
        if (error)
            *error = QCoreApplication::translate("DisplayColor", "Ce profil ICC ne peut pas servir à l’affichage (profil d’entrée seulement).");
        return {};
    }
    std::shared_ptr<Profile> profile(new Profile);
    profile->m_space = space;
    profile->m_identity = QCryptographicHash::hash(space.iccProfile(), QCryptographicHash::Sha256);
    profile->m_matrixBased = space.transformModel() == QColorSpace::TransformModel::ThreeComponentMatrix;
    if (space == QColorSpace(QColorSpace::SRgb)) {
        profile->m_srgb = true;
        return profile;
    }
    if (!profile->m_matrixBased)
        return profile;

    const QColorSpace linear = space.withTransferFunction(QColorSpace::TransferFunction::Linear);
    const ipr::Matrix33d toWorking = monitorToWorking(linear);
    bool invertible = false;
    const ipr::Matrix33d fromWorking = toWorking.inv(&invertible);
    if (!invertible || !finite(fromWorking) || !finite(toWorking)) {
        if (error) *error = unreadable();
        return {};
    }

    // The transfer: Qt's conversion from the same primaries made linear, sampled once per channel.
    const QColorTransform encode = linear.transformationToColorSpace(space);
    float srgbDeviation = 0.0f;
    for (int channel = 0; channel < 3; ++channel)
        profile->m_encode[size_t(channel)].resize(EncodeNodes);
    for (int i = 0; i < EncodeNodes; ++i) {
        const float u = float(i) / float(EncodeNodes - 1);
        const float linear = u * u;
        const QRgbaFloat32 out = encode.map(QRgbaFloat32{linear, linear, linear, 1.0f});
        const float values[3] = {out.r, out.g, out.b};
        for (int channel = 0; channel < 3; ++channel) {
            const float value = std::isfinite(values[channel]) ? std::clamp(values[channel], 0.0f, 1.0f) : 0.0f;
            profile->m_encode[size_t(channel)][size_t(i)] = value;
            srgbDeviation = std::max(srgbDeviation, std::abs(value - WorkingColor::srgbEncode(linear)));
        }
    }
    double matrixDeviation = 0.0;
    for (int r = 0; r < 3; ++r)
        for (int c = 0; c < 3; ++c) {
            profile->m_fromWorking(r, c) = float(fromWorking(r, c));
            matrixDeviation = std::max(matrixDeviation, std::abs(fromWorking(r, c) - WorkingColor::toSrgb()(r, c)));
        }
    // The monitor's Y row: the working space's, through the monitor's primaries.
    const ipr::Matrix33d toXyz = WorkingColor::toXyz() * toWorking;
    profile->m_luminance = ipr::Vec3f(float(toXyz(1, 0)), float(toXyz(1, 1)), float(toXyz(1, 2)));
    // Within a quarter of an 8-bit step and of a matrix rounding: the monitor is sRGB, and its
    // images are IPR's sRGB output unchanged.
    if (srgbDeviation < 1.0f / 1024.0f && matrixDeviation < 2e-3) {
        profile->m_srgb = true;
    }
    return profile;
}

QString Profile::description() const
{
    const QString text = m_space.description();
    if (!text.isEmpty())
        return text;
    return m_srgb ? QStringLiteral("sRGB") : QCoreApplication::translate("DisplayColor", "Profil sans nom");
}

QImage forDisplay(const QImage &image, const Profile *display)
{
    if (!display || image.isNull())
        return image;
    QImage source = image;
    if (!source.colorSpace().isValid())
        source.setColorSpace(QColorSpace(QColorSpace::SRgb));
    const QColorSpace target = display->isSrgb() ? QColorSpace(QColorSpace::SRgb) : display->colorSpace();
    if (source.colorSpace() == target)
        return image;
    const QImage converted = source.convertedToColorSpace(target);
    return converted.isNull() ? image : converted;
}

} // namespace DisplayColor
