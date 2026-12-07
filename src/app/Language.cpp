#include "Language.h"

#include <QCoreApplication>
#include <QDebug>
#include <QDir>
#include <QLibraryInfo>
#include <QLocale>
#include <QQmlEngine>
#include <QTranslator>

namespace Language {

namespace {

const QStringList Available{QStringLiteral("fr"), QStringLiteral("en")};

// "fr-FR", "fr_CA" or "en" give their language code.
QString code(const QString &name)
{
    return name.section(QLatin1Char('-'), 0, 0).section(QLatin1Char('_'), 0, 0).toLower();
}

} // namespace

QString resolve(const QString &preference, const QStringList &systemLanguages)
{
    const QString chosen = preference.trimmed().toLower();
    if (Available.contains(chosen))
        return chosen;
    for (const QString &name : systemLanguages)
        if (Available.contains(code(name)))
            return code(name);
    return QStringLiteral("en");
}

QLocale locale(const QString &language)
{
    return language == QStringLiteral("fr") ? QLocale(QLocale::French, QLocale::France)
                                            : QLocale(QLocale::English, QLocale::UnitedStates);
}

} // namespace Language

LanguageSwitcher::LanguageSwitcher(QObject *parent) : QObject(parent) {}

LanguageSwitcher::~LanguageSwitcher()
{
    removeTranslators();
}

void LanguageSwitcher::removeTranslators()
{
    for (auto *translator : {&m_application, &m_qt})
        if (*translator) {
            QCoreApplication::removeTranslator(translator->get());
            translator->reset();
        }
}

bool LanguageSwitcher::apply(const QString &language, QQmlEngine *engine)
{
    if (language == m_language)
        return true;
    removeTranslators();
    // The French plural forms come from ipr_fr.qm; English from ipr_en.qm (resources of appIPR).
    auto application = std::make_unique<QTranslator>();
    const bool loaded = application->load(QStringLiteral(":/i18n/ipr_%1.qm").arg(language));
    if (loaded) {
        QCoreApplication::installTranslator(application.get());
        m_application = std::move(application);
    } else {
        qWarning().noquote() << "IPR language | no translation for" << language;
    }
    // Qt's own texts (key names, standard buttons, dialogs): the qt_<language> catalogue that
    // windeployqt puts beside the executable, or the one of Qt's folder.
    auto qt = std::make_unique<QTranslator>();
    const QString name = QStringLiteral("qt_%1").arg(language);
    if (qt->load(name, QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("translations"))) ||
        qt->load(name, QLibraryInfo::path(QLibraryInfo::TranslationsPath))) {
        QCoreApplication::installTranslator(qt.get());
        m_qt = std::move(qt);
    }
    const QString applied = loaded ? language : QStringLiteral("fr");
    QLocale::setDefault(Language::locale(applied));
    m_language = applied;
    if (engine)
        engine->retranslate();
    return loaded;
}
