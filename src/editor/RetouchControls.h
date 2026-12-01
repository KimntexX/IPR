#ifndef IPR_EDITOR_RETOUCHCONTROLS_H
#define IPR_EDITOR_RETOUCHCONTROLS_H

#include "PanelHost.h"

#include <QObject>
#include <QString>
#include <QVariantList>

// The commands of the Retouch panel, exposed to QML as editor.retouchControls: remove, heal and
// clone zones, their strokes, source and opacity. Coordinates are shares of the normalized
// canvas; a bad index does nothing. Choosing an object by clicks stays on the editor.
class RetouchControls final : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QVariantList items READ items NOTIFY changed)
    // The retouch whose zone shows over the photo, -1 for none.
    Q_PROPERTY(int overlay READ overlay WRITE setOverlay NOTIFY overlayChanged)

public:
    explicit RetouchControls(PanelHost &host, QObject *parent = nullptr);

    // The recipe's retouches, placed on the canvas of the open photo.
    QVariantList items() const;
    int overlay() const { return m_overlay; }
    void setOverlay(int retouch);

    // kind: "remove", "heal" or "clone". Returns its index, -1 when refused.
    Q_INVOKABLE int add(const QString &kind);
    Q_INVOKABLE void remove(int retouch);
    Q_INVOKABLE void setVisible(int retouch, bool visible);
    Q_INVOKABLE void setOpacity(int retouch, double opacity);
    // From a zone's pixel to its source, shares of the canvas's sides.
    Q_INVOKABLE void setSource(int retouch, double shiftX, double shiftY);
    // points: u, v, u, v... A first stroke of a heal or a clone comes with a proposed source.
    Q_INVOKABLE void addStroke(int retouch, const QVariantList &points, double size, double feather);
    // Widening of a retouch's object, a share of the canvas's long side.
    Q_INVOKABLE void setObjectMargin(int retouch, double margin);

signals:
    // Emitted by the editor whenever the recipe's retouches or their canvas change.
    void changed();
    void overlayChanged();

private:
    bool valid(int retouch) const;

    PanelHost &m_host;
    int m_overlay = -1;
};

#endif // IPR_EDITOR_RETOUCHCONTROLS_H
