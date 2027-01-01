#ifndef IPR_EDITOR_MASKCONTROLS_H
#define IPR_EDITOR_MASKCONTROLS_H

#include "PanelHost.h"

#include <QObject>
#include <QString>
#include <QVariantList>
#include <QVariantMap>

// The commands of the Masks panel, exposed to QML as editor.maskControls: masks, their shapes,
// strokes, contours and values. Coordinates: the normalized canvas (LocalAdjustments). Kinds:
// linear, radial, brush, polygon... Combinations: add, subtract, intersect. A bad index does
// nothing. The refinement of a mask and the choice of an object by clicks stay on the editor.
class MaskControls final : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QVariantList items READ items NOTIFY changed)
    // The mask whose zone shows over the photo, -1 for none.
    Q_PROPERTY(int overlay READ overlay WRITE setOverlay NOTIFY overlayChanged)

public:
    explicit MaskControls(PanelHost &host, QObject *parent = nullptr);

    // The recipe's masks, placed on the canvas of the open photo.
    QVariantList items() const;
    // A new mask's name, "Masque N", N after the count and not already in use.
    static QString freshName(const LocalAdjustments::Masks &masks);
    int overlay() const { return m_overlay; }
    void setOverlay(int mask);

    // The index of the new mask, -1 when it could not be added.
    Q_INVOKABLE int add(const QString &kind);
    Q_INVOKABLE void remove(int mask);
    Q_INVOKABLE int duplicate(int mask);
    Q_INVOKABLE bool move(int from, int to);
    Q_INVOKABLE void setName(int mask, const QString &name);
    Q_INVOKABLE void setVisible(int mask, bool visible);
    Q_INVOKABLE void setOpacity(int mask, double opacity);
    Q_INVOKABLE void setValue(int mask, const QString &parameter, double value);
    // The index of the new shape in the mask, -1 when refused.
    Q_INVOKABLE int addShape(int mask, const QString &kind, const QString &combine);
    Q_INVOKABLE void removeShape(int mask, int shape);
    Q_INVOKABLE void setShape(int mask, int shape, const QVariantMap &values);
    // points: [x0, y0, x1, y1, ...] on the normalized canvas, a stroke as one history step.
    Q_INVOKABLE void addStroke(int mask, int shape, const QVariantList &points, double size, double feather,
                               double flow);
    Q_INVOKABLE void setContour(int mask, int shape, const QVariantList &points);

signals:
    // Emitted by the editor whenever the recipe's masks or their canvas change.
    void changed();
    void overlayChanged();

private:
    bool valid(int mask) const;
    bool valid(int mask, int shape) const;

    PanelHost &m_host;
    int m_overlay = -1;
};

#endif // IPR_EDITOR_MASKCONTROLS_H
