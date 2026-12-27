#ifndef IPR_PROFILES_CAMERAPROFILELIBRARY_H
#define IPR_PROFILES_CAMERAPROFILELIBRARY_H

#include <QString>
#include <QStringList>

#include <vector>

// The camera profiles a photo can use, as the user knows them, and the user's own: imported .dcp
// files and variants made from a style of IPR. They are kept in the application's data folder, which
// CameraProfileEngine also searches. A file there never changes once written: the photos that use it
// hold its fingerprint.
namespace CameraProfileLibrary {

enum class Origin { Own, Ipr, Adobe, Other };

struct Profile
{
    QString path;
    QString name;      // "Camera Neutral", without the camera; unique among the profiles given together
    Origin origin = Origin::Other;
    bool style = false;   // one a variant can be made from: of IPR, or a variant itself
};
std::vector<Profile> described(const QStringList &paths);

// Where the user's own are written.
QString folder();
// The user's own for this camera.
QStringList own(const QString &cameraMake, const QString &cameraModel);

// Copies a .dcp file of this camera among the user's own and gives its path there; the path of the
// one already there when it is the same. Empty, with the reason, when it is not usable.
QString add(const QString &file, const QString &cameraMake, const QString &cameraModel, QString *error);

struct Variant
{
    QString name;
    int contrast = 0;     // [-100, 100], around the middle grey
    int saturation = 0;   // [-100, 100]; -100 is black and white
};
// Writes a variant of a style for the same camera and gives its path; empty, with the reason, when
// the name or the style cannot be used.
QString create(const QString &style, const Variant &variant, const QString &cameraMake, const QString &cameraModel, QString *error);

// Puts one of the user's own in the system's bin. Nothing else is ever removed.
bool remove(const QString &path);

// The curve of a variant on display values in [0, 1]: 0, the middle grey and 1 stay where they are.
double contrasted(double value, int contrast);

} // namespace CameraProfileLibrary

#endif // IPR_PROFILES_CAMERAPROFILELIBRARY_H
