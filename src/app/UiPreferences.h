#ifndef IPR_APP_UIPREFERENCES_H
#define IPR_APP_UIPREFERENCES_H

#include <QObject>
#include <QPointer>
#include <QRect>
#include <QSet>
#include <QSettings>
#include <QTimer>
#include <QVariantMap>

class QWindow;

// Global application preferences; never stores photographic adjustments.
class UiPreferences : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QString filePath READ filePath CONSTANT)
    Q_PROPERTY(bool writable READ writable NOTIFY writableChanged)
    Q_PROPERTY(QVariantMap theme READ theme NOTIFY preferencesChanged)
    Q_PROPERTY(QVariantMap layout READ layout NOTIFY preferencesChanged)
    // The keyboard shortcut of each command, by its identifier, in portable text ("Ctrl+Shift+O");
    // empty for a command without one.
    Q_PROPERTY(QVariantMap shortcuts READ shortcuts NOTIFY preferencesChanged)
    // The camera profiles the user took off the list, by their names ("Camera Landscape"), for every
    // camera.
    Q_PROPERTY(QStringList hiddenProfiles READ hiddenProfiles NOTIFY preferencesChanged)

public:
    explicit UiPreferences(const QString &filePath = {}, QObject *parent = nullptr);
    ~UiPreferences() override;

    static QString defaultFilePath();
    // The portable file `applicationDir`/config/ipr-ui.ini when it can be saved there, else
    // ipr-ui.ini in `configDir`: a read-only program folder (an AppImage, Program Files) keeps the
    // preferences in the user's folder (#96).
    static QString preferencesPath(const QString &applicationDir, const QString &configDir);
    QString filePath() const;
    bool writable() const { return m_writable; }
    QVariantMap theme() const;
    QVariantMap layout() const;
    QVariantMap shortcuts() const;

    Q_INVOKABLE QVariant value(const QString &key) const;
    Q_INVOKABLE bool setValue(const QString &key, const QVariant &value);
    QStringList hiddenProfiles() const;
    Q_INVOKABLE bool setProfileHidden(const QString &name, bool hidden);
    Q_INVOKABLE bool sectionExpanded(const QString &section) const;
    Q_INVOKABLE bool setSectionExpanded(const QString &section, bool expanded);
    Q_INVOKABLE void restoreWindow(QWindow *window);
    Q_INVOKABLE void saveWindow(QWindow *window);
    Q_INVOKABLE bool sync();

    // Gives a command a shortcut (empty: none). Returns an empty string when done, the identifier
    // of the command that already holds the shortcut, or "invalid".
    Q_INVOKABLE QString setShortcut(const QString &command, const QString &sequence);
    Q_INVOKABLE bool resetShortcut(const QString &command);
    // The shortcut a key pressed with its modifiers makes, in portable text; empty for a modifier
    // alone.
    Q_INVOKABLE QString keySequence(int key, int modifiers) const;
    // A shortcut as the system writes it, in the interface's language.
    Q_INVOKABLE QString shortcutLabel(const QString &sequence) const;

    // Pure geometry helper, also tested for monitor removal and invalid input.
    static QRect fitGeometry(const QRect &requested, const QRect &available,
                             const QSize &minimumSize, bool positionSaved);

signals:
    void preferencesChanged();
    void writableChanged();

private:
    QVariant normalized(const QString &key, const QVariant &input, bool *ok) const;
    void rememberGeometry();
    void rememberWindowState();

    QSettings m_settings;
    QVariantMap m_defaults;
    QVariantMap m_values;
    QSet<QString> m_pending;
    QTimer m_saveTimer;
    QPointer<QWindow> m_window;
    bool m_restoringWindow = false;
    bool m_writable = true;
};

#endif // IPR_APP_UIPREFERENCES_H
