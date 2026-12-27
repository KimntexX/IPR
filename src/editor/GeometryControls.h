#ifndef IPR_EDITOR_GEOMETRYCONTROLS_H
#define IPR_EDITOR_GEOMETRYCONTROLS_H

#include "PanelHost.h"

#include <QObject>
#include <QString>
#include <QVariantMap>

// The commands of the Geometry panel, exposed to QML as editor.geometryControls: rotation,
// perspective, turns, mirrors, crop and the proposed straightening. Each command builds the
// next geometry and hands it to the editor, which bounds and applies it.
class GeometryControls final : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QVariantMap values READ values NOTIFY changed)

public:
    explicit GeometryControls(PanelHost &host, QObject *parent = nullptr);

    // The recipe's geometry with the canvas it gives on the open photo.
    QVariantMap values() const;

    Q_INVOKABLE void setValue(const QString &name, double value);
    Q_INVOKABLE void turn();
    Q_INVOKABLE void mirror(bool horizontal);
    Q_INVOKABLE void setCrop(double x, double y, double width, double height);
    Q_INVOKABLE void setCropRatio(double ratio);
    Q_INVOKABLE void setConstrain(bool constrain);
    Q_INVOKABLE void resetCrop();
    Q_INVOKABLE void reset();
    // Proposes a straightening from the photo's lines: "level", "vertical" or "full".
    Q_INVOKABLE void proposeStraightening(const QString &mode);

signals:
    // Emitted by the editor whenever the recipe's geometry or the open photo changes.
    void changed();

private:
    PanelHost &m_host;
};

#endif // IPR_EDITOR_GEOMETRYCONTROLS_H
