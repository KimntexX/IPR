#ifndef IPR_APP_APPLICATIONINFO_H
#define IPR_APP_APPLICATIONINFO_H

#include <QObject>
#include <QString>
#include <QUrl>

// What the About window and the Help menu show: the version, the licence, where the licence texts
// of the delivered components are, and where the sources and the reported problems live.
namespace ApplicationInfo {

inline constexpr char SourceUrl[] = "https://github.com/KimntexX/IPR";
inline constexpr char IssuesUrl[] = "https://github.com/KimntexX/IPR/issues";

// The folder of the licence texts installed beside the program: share/IPR/licenses next to bin on
// Windows and Linux, Contents/Resources/licenses in a macOS bundle. Empty when none exists, as in a
// build tree.
QString licencesFolder(const QString &applicationDirectory);

}

// The same facts for QML, read once at start-up.
class ApplicationInfoObject : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QString version READ version CONSTANT)
    Q_PROPERTY(QString qtVersion READ qtVersion CONSTANT)
    Q_PROPERTY(QUrl sourceUrl READ sourceUrl CONSTANT)
    Q_PROPERTY(QUrl issuesUrl READ issuesUrl CONSTANT)
    Q_PROPERTY(QUrl licencesUrl READ licencesUrl CONSTANT)

public:
    explicit ApplicationInfoObject(const QString &applicationDirectory, QObject *parent = nullptr);

    QString version() const { return m_version; }
    QString qtVersion() const { return m_qtVersion; }
    QUrl sourceUrl() const { return QUrl(QString::fromLatin1(ApplicationInfo::SourceUrl)); }
    QUrl issuesUrl() const { return QUrl(QString::fromLatin1(ApplicationInfo::IssuesUrl)); }
    QUrl licencesUrl() const { return m_licencesUrl; }

private:
    QString m_version;
    QString m_qtVersion;
    QUrl m_licencesUrl;
};

#endif // IPR_APP_APPLICATIONINFO_H
