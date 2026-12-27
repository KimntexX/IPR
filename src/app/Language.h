#ifndef IPR_APP_LANGUAGE_H
#define IPR_APP_LANGUAGE_H

#include <QLocale>
#include <QObject>
#include <QString>
#include <QStringList>

#include <memory>

class QQmlEngine;
class QTranslator;

// The language of the interface (P5, issue #37). The texts are written in French; English comes
// from the bundled translation. The preference interface/language is "system", "fr" or "en".
namespace Language {

// The language to show: the preference when it names one, else the first of the system's
// languages IPR has, else English.
QString resolve(const QString &preference, const QStringList &systemLanguages);

// The locale numbers and dates follow in that language.
QLocale locale(const QString &language);

} // namespace Language

// Installs the translations of one language in the application and retranslates the interface
// when the language changes. Texts the engine has already composed keep their language until they
// are composed again.
class LanguageSwitcher final : public QObject
{
    Q_OBJECT

public:
    explicit LanguageSwitcher(QObject *parent = nullptr);
    ~LanguageSwitcher() override;

    // Applies `language` ("fr" or "en"); returns false when its translation cannot be loaded, the
    // interface then staying in French. The engine, when given, is retranslated.
    bool apply(const QString &language, QQmlEngine *engine = nullptr);
    QString language() const { return m_language; }

private:
    void removeTranslators();

    QString m_language;
    std::unique_ptr<QTranslator> m_application;
    std::unique_ptr<QTranslator> m_qt;
};

#endif // IPR_APP_LANGUAGE_H
