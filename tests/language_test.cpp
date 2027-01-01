#include "Language.h"

#include <QCoreApplication>
#include <QLocale>

#include <iostream>

namespace {

bool check(bool condition, const char *message)
{
    if (condition)
        return true;
    std::cerr << "FAILED: " << message << '\n';
    return false;
}

} // namespace

// The language of the interface: the preference first, then the system's, then English.
int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    using Language::resolve;
    const QStringList french{QStringLiteral("fr-FR"), QStringLiteral("en-US")};
    const QStringList german{QStringLiteral("de-DE"), QStringLiteral("de")};
    if (!check(resolve(QStringLiteral("fr"), german) == QStringLiteral("fr"), "a chosen language wins") ||
        !check(resolve(QStringLiteral(" EN "), french) == QStringLiteral("en"), "the choice is read loosely") ||
        !check(resolve(QStringLiteral("system"), french) == QStringLiteral("fr"), "the system's first language") ||
        !check(resolve(QStringLiteral("system"), {QStringLiteral("de-CH"), QStringLiteral("fr_CH")}) == QStringLiteral("fr"),
               "the first language IPR has") ||
        !check(resolve(QStringLiteral("system"), german) == QStringLiteral("en"), "English otherwise") ||
        !check(resolve(QStringLiteral("it"), {}) == QStringLiteral("en"), "an unknown choice follows the system"))
        return 1;
    if (!check(Language::locale(QStringLiteral("fr")).toString(1.5, 'f', 1) == QStringLiteral("1,5") &&
                   Language::locale(QStringLiteral("en")).toString(1.5, 'f', 1) == QStringLiteral("1.5"),
               "numbers follow the language"))
        return 1;

    // Without the application's translations (a test has none), the switcher keeps French.
    LanguageSwitcher switcher;
    if (!check(!switcher.apply(QStringLiteral("en")) && switcher.language() == QStringLiteral("fr") &&
                   QLocale().toString(1.5, 'f', 1) == QStringLiteral("1,5"),
               "a missing translation keeps French"))
        return 1;
    std::cout << "language tests passed\n";
    return 0;
}
