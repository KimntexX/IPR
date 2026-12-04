#ifndef IPR_PROFILES_LENSFUNCALIBRATION_H
#define IPR_PROFILES_LENSFUNCALIBRATION_H

#include <QByteArray>
#include <QHash>
#include <QSet>
#include <QSize>
#include <QString>
#include <QStringList>

#include <array>
#include <optional>
#include <vector>

// Lensfun's data and its arithmetic, after its public documentation of the database format and of
// its correction models; tests/lensfun_reference.py is the reference, itself checked against the
// library. Radii are in pixels of the photo, from the optical centre.
namespace LensfunCalibration {

enum class Kind { Distortion, Vignetting, Fringes };
enum class Model { Poly3, Poly5, PtLens, Pa, Linear };

struct Row
{
    Kind kind = Kind::Distortion;
    Model model = Model::Poly3;
    double focal = 0.0, aperture = 0.0, distance = 0.0;
    std::array<double, 6> terms{};
};

// The rows measured on one sensor; a lens may have several sets.
struct Group
{
    double crop = 1.0;
    double aspect = 1.5;
    std::vector<Row> rows;
};

struct Camera
{
    QString maker, mount;
    QStringList names;
    double crop = 1.0;
};

struct Lens
{
    QString maker;
    QStringList names, mounts;
    double crop = 1.0;
    double focalSpan = 0.0;              // of a zoom
    double centreX = 0.0, centreY = 0.0; // in half short sides
    bool rectilinear = true;
    std::vector<Group> groups;
    // Where the lens stands in its file, to copy it.
    int file = 0, index = 0;
};

struct Database
{
    QHash<QString, QSet<QString>> compatibleMounts;
    std::vector<Camera> cameras;
    std::vector<Lens> lenses;
};

// Adds the mounts, cameras and lenses of one file. False when it is not a Lensfun database; a row
// whose model or numbers are not understood is left out.
bool read(const QByteArray &xml, int file, Database &database);

struct Match
{
    const Camera *camera = nullptr;
    // The entries of the lens, the one measured on the sensor nearest to the camera's first. A lens
    // measured on a small sensor is often known in full on a large one only.
    std::vector<const Lens *> lenses;
    explicit operator bool() const { return camera && !lenses.empty(); }
};
// The camera and the lens a photo names; nothing rather than a guess between two.
Match match(const Database &database, const QString &cameraMake, const QString &cameraModel,
            const QString &lensMake, const QString &lensModel);

// Entries of one lens as one: each correction then comes from the nearest sensor it was measured on.
Lens combined(const std::vector<const Lens *> &lenses);

struct Capture
{
    double focal = 0.0;       // mm
    double aperture = 0.0;    // f-number
    double distance = 0.0;    // m; 0 when unknown, taken as far
};

// The corrections of one photo: where each radius of the corrected image is read.
class Optics
{
public:
    Optics(const Lens &lens, const Camera &camera, const Capture &capture, QSize image);

    bool distortion() const { return m_distortion.has_value(); }
    bool fringes() const { return m_fringes.has_value(); }
    bool vignetting() const { return m_vignetting.has_value(); }
    double centreX() const { return m_centreX; }
    double centreY() const { return m_centreY; }

    // The radius of the photo for a radius of the corrected image; the same without distortion data.
    double source(double radius) const;
    // The radius of red (0) or blue (1) for a radius of the photo.
    double fringe(double sourceRadius, int channel) const;
    // The light that reaches a radius of the photo, 1 in the centre.
    double transmission(double sourceRadius) const;

private:
    struct Applied
    {
        Model model = Model::Poly3;
        std::array<double, 6> terms{};
        double unit = 1.0;   // the radius, in pixels, that the model calls 1
    };
    std::optional<Applied> m_distortion, m_fringes, m_vignetting;
    double m_centreX = 0.0, m_centreY = 0.0;
};

} // namespace LensfunCalibration

#endif // IPR_PROFILES_LENSFUNCALIBRATION_H
