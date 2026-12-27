#ifndef IPR_CORE_COLORLABEL_H
#define IPR_CORE_COLORLABEL_H

#include <QString>
#include <QStringList>

// The five colour labels of a photo, stored by a stable key ("red" to "purple") whatever the language
// of the interface. The names other programs and earlier IPR versions wrote are read as these keys.
namespace ColorLabel {
// The keys, in the order the interface shows them.
const QStringList &keys();
// The key of a label read from a sidecar or from a file's metadata: a known name, in English or in
// French and in any case, gives its key; an empty label stays empty; another label is kept as written.
QString normalized(const QString &label);
// The label as the interface names it: the translated name of a key, another label as written.
QString displayName(const QString &label);
}

#endif // IPR_CORE_COLORLABEL_H
