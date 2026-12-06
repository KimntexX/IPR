#include "ColorLabel.h"

#include <QCoreApplication>

#include <array>

namespace ColorLabel {
namespace {
struct Known
{
    const char *key;
    const char *name;     // French source text of the interface name
    const char *english;  // how Lightroom and Bridge write it
};

constexpr std::array<Known, 5> Labels{{
    {"red", QT_TRANSLATE_NOOP("ColorLabel", "Rouge"), "Red"},
    {"yellow", QT_TRANSLATE_NOOP("ColorLabel", "Jaune"), "Yellow"},
    {"green", QT_TRANSLATE_NOOP("ColorLabel", "Vert"), "Green"},
    {"blue", QT_TRANSLATE_NOOP("ColorLabel", "Bleu"), "Blue"},
    {"purple", QT_TRANSLATE_NOOP("ColorLabel", "Violet"), "Purple"},
}};
}

const QStringList &keys()
{
    static const QStringList all = [] {
        QStringList list;
        for (const Known &label : Labels)
            list.append(QString::fromLatin1(label.key));
        return list;
    }();
    return all;
}

QString normalized(const QString &label)
{
    const QString trimmed = label.trimmed();
    for (const Known &known : Labels) {
        for (const char *name : {known.key, known.name, known.english}) {
            if (trimmed.compare(QString::fromUtf8(name), Qt::CaseInsensitive) == 0)
                return QString::fromLatin1(known.key);
        }
    }
    return trimmed;
}

QString displayName(const QString &label)
{
    for (const Known &known : Labels) {
        if (label == QLatin1StringView(known.key))
            return QCoreApplication::translate("ColorLabel", known.name);
    }
    return label;
}
}
