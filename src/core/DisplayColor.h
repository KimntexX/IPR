#ifndef IPR_CORE_DISPLAYCOLOR_H
#define IPR_CORE_DISPLAYCOLOR_H

#include "GamutMapping.h"
#include "Types.h"

#include <QByteArray>
#include <QColorSpace>
#include <QImage>
#include <QString>

#include <array>
#include <memory>
#include <vector>

// The monitor the screen images are converted for (#94): its colour space and what the
// conversion of the working image needs, prepared once. The master and the exports never
// depend on it.
namespace DisplayColor {

class Profile
{
public:
    // The number of nodes of each transfer table, indexed by the square root of the linear value.
    static constexpr int EncodeNodes = 4096;

    // IPR's sRGB output, the default and the fallback.
    static std::shared_ptr<const Profile> srgb();
    // A monitor's profile. Null, with the reason in error, when Qt cannot read it or when the
    // profile cannot be a destination (an input-only profile).
    static std::shared_ptr<const Profile> fromIcc(const QByteArray &icc, QString *error = nullptr);
    static std::shared_ptr<const Profile> fromColorSpace(const QColorSpace &space, QString *error = nullptr);

    const QColorSpace &colorSpace() const { return m_space; }
    QString description() const;
    // Same conversion as the sRGB output, bit for bit: an sRGB monitor, or one within rounding of it.
    bool isSrgb() const { return m_srgb; }
    // A matrix and transfer profile, which IPR converts to itself with the gamut mapping aimed at
    // the monitor. False for a table (LUT) profile: the image is mapped into sRGB, then Qt
    // converts it through the profile's tables.
    bool matrixBased() const { return m_matrixBased; }
    // Linear Rec.2020 (D65) to the monitor's linear RGB, relative colorimetric (white to white).
    const ipr::Matrix33f &fromWorking() const { return m_fromWorking; }
    // The monitor's gamut, for the mapping of the colours into it (#93); null unless matrixBased().
    const GamutMapping::Gamut *gamut() const { return m_gamut.get(); }
    // Linear to encoded, per channel: EncodeNodes values at linear = (i / (EncodeNodes - 1))².
    const std::array<std::vector<float>, 3> &encodeTables() const { return m_encode; }
    // Changes with the profile: what a rendered screen image depends on.
    const QByteArray &identity() const { return m_identity; }

private:
    Profile() = default;

    QColorSpace m_space;
    bool m_srgb = false;
    bool m_matrixBased = false;
    ipr::Matrix33f m_fromWorking;
    std::shared_ptr<const GamutMapping::Gamut> m_gamut;
    std::array<std::vector<float>, 3> m_encode;
    QByteArray m_identity;
};

// An image already encoded (a thumbnail, a camera preview), converted from its colour space to the
// monitor's; an image without a colour space is taken as sRGB. Returned as is when it already is in
// the monitor's space, or without profile.
QImage forDisplay(const QImage &image, const Profile *display);

} // namespace DisplayColor

#endif // IPR_CORE_DISPLAYCOLOR_H
