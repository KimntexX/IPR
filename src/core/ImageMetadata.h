#ifndef IPR_CORE_IMAGEMETADATA_H
#define IPR_CORE_IMAGEMETADATA_H

#include <QDateTime>
#include <QString>
#include <QStringList>

// Source metadata shared by camera RAW and already-developed raster imports.
struct ImageMetadata
{
    QString format;
    QString cameraMake;
    QString cameraModel;
    QString rawMode = QStringLiteral("raw");   // "c-raw" for a Canon CRAW, the mode of its noise law
    QString lensMake;
    QString lensModel;
    QString embeddedColorProfile;
    QString dcpProfile;
    QString lcpProfile;
    QString lcpPath;
    QString lcpSha256;
    bool lensGeometryApplied = false;
    double lensZoom = 1.0;   // the enlargement that fills the frame after that correction
    bool lensVignettingApplied = false;
    bool chromaticAberrationApplied = false;
    QDateTime captureDate;
    QString location;
    int iso = 0;
    double focalLengthMm = 0.0;
    double sensorWidthMm = 0.0;     // long side, 0 when unknown; the format's, not a measure of this body
    double exposureSeconds = 0.0;
    double aperture = 0.0;          // f-number, 0 when unknown
    int rating = 0;
    QString colorLabel;
    bool opticalBlackLevelEstimated = false;
    bool rawNormalizationApplied = false;
    unsigned normalizationWhiteLevel = 0;
    double normalizationBaselineExposureEv = 0.0;
    double profileExposureCompensationEv = 0.0;
    QString profileRenderingProvenance;
    QString normalizationProvenance;
    QString normalizationReason;
    QStringList availableDcpProfiles;
    QString developmentWarning;
    QString decoderId;
    QString decoderVersion;
    bool cameraRaw = false;
    bool hasEmbeddedColorProfile = false;
};

#endif // IPR_CORE_IMAGEMETADATA_H
