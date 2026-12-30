#ifndef IPR_APP_APPLICATIONINFO_H
#define IPR_APP_APPLICATIONINFO_H

#include <QObject>
#include <QString>
#include <QStringList>
#include <QUrl>

#include <optional>

// What the About window and the Help menu show: the version, the licence, the licence texts of the
// delivered components, and where the sources and the reporting page are.
namespace ApplicationInfo {

inline constexpr char SourceUrl[] = "https://github.com/KimntexX/IPR";
inline constexpr char SiteUrl[] = "https://ipr.drive-photo.fr/";
// The largest licence text shown in the interface; the notices of ONNX Runtime take about 330 kB.
inline constexpr qint64 LargestLicenceBytes = 4 * 1024 * 1024;

// The folder of the licence texts installed beside the program: share/IPR/licenses next to bin on
// Windows and Linux, Contents/Resources/licenses in a macOS bundle. Empty when none exists, as in a
// build tree.
QString licencesFolder(const QString &applicationDirectory);
// The text files of that folder, by path relative to it with '/' separators, sorted; none for an
// empty or missing folder.
QStringList licenceFiles(const QString &folder);
// The text of one of those files, nothing for a path that leaves the folder, a missing file or one
// too large to show.
std::optional<QString> licenceText(const QString &folder, const QString &relativePath);
// The site's reporting page in the language of the interface: French for "fr…", English otherwise.
QUrl reportPage(const QString &language);

}

// The same facts for QML, read once at start-up.
class ApplicationInfoObject : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QString version READ version CONSTANT)
    Q_PROPERTY(QString qtVersion READ qtVersion CONSTANT)
    Q_PROPERTY(QUrl sourceUrl READ sourceUrl CONSTANT)
    Q_PROPERTY(QStringList licenceFiles READ licenceFiles CONSTANT)
    // The folder of the log file (#97); empty when the log is off.
    Q_PROPERTY(QUrl logFolder READ logFolder CONSTANT)

public:
    explicit ApplicationInfoObject(const QString &applicationDirectory, const QString &logFolder = {},
                                   QObject *parent = nullptr);

    QString version() const { return m_version; }
    QString qtVersion() const { return m_qtVersion; }
    QUrl sourceUrl() const { return QUrl(QString::fromLatin1(ApplicationInfo::SourceUrl)); }
    QStringList licenceFiles() const { return m_licenceFiles; }
    QUrl logFolder() const { return m_logFolder; }
    // The text of a licence file, empty when it cannot be shown.
    Q_INVOKABLE QString licenceText(const QString &relativePath) const;
    Q_INVOKABLE QUrl reportPage(const QString &language) const { return ApplicationInfo::reportPage(language); }

private:
    QString m_version;
    QString m_qtVersion;
    QString m_licencesFolder;
    QStringList m_licenceFiles;
    QUrl m_logFolder;
};

#endif // IPR_APP_APPLICATIONINFO_H
