#ifndef IPR_EDITOR_PHOTOINFO_H
#define IPR_EDITOR_PHOTOINFO_H

#include "ImageImporter.h"
#include "ImageMetadata.h"

#include <QSize>
#include <QString>
#include <QStringList>
#include <QVariantMap>

// What the interface tells of the open photo (palier E8 of plan-imageeditor-orchestrateur): the line
// under the image and the information panel. Free functions of what was read from the file.
namespace PhotoInfo {

// What was read from the open photo, and what the user gave it.
struct Facts
{
    QString file;                  // local path of the photo being opened or open
    QString displayedFile;         // local path of the photo shown
    QSize fullSize;                // empty while no image is developed
    ImageMetadata metadata;
    ImageImport::Provenance provenance;
    QStringList importWarnings;
    QString cameraProfileName;     // the camera profile as the list names it
    QString colorProfile;          // the colour profile embedded in the file
    int rating = 0;
    QString colorLabel;
    bool flagged = false;
};

// "4640 × 6960 px — name — camera / lens — DCP: … — LCP: … — Couleur: …", empty without an image.
QString summary(const Facts &facts);
// The information panel: name, date, place, folder, rating, camera, lens, exposure, format, size.
QVariantMap details(const Facts &facts);

// "70 mm" or "70.5 mm", in the locale; empty when unknown.
QString focalLength(double millimeters);
// "1/250 s", "2 s" or "2.5 s", in the locale; empty when unknown.
QString exposureTime(double seconds);

} // namespace PhotoInfo

#endif // IPR_EDITOR_PHOTOINFO_H
