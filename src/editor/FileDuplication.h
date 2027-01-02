#ifndef IPR_EDITOR_FILEDUPLICATION_H
#define IPR_EDITOR_FILEDUPLICATION_H

#include "Sidecar.h"

#include <QString>

#include <functional>

// Fichier > Dupliquer le fichier et ses réglages (#100): a physical copy of a photo's file beside it,
// with its own .ipr holding the recipe given. Never a virtual copy, never an export.
namespace FileDuplication {

// The path or why there is none.
struct Result
{
    QString path;
    QString error;
};

// The name of the n-th copy in the source's folder: « name (copie).ext », then « name (copie 2).ext »…
QString copyName(const QString &source, int copy);

// Copies `source` under the first free copy name, a name taken neither by a file nor by a .ipr,
// even when another program takes it meanwhile, then writes `recipe` beside it. The bytes go first to
// a temporary file of IPR's own, renamed once complete: a failure or a cancellation removes only what
// IPR wrote, never the source nor another file.
Result duplicate(const QString &source, const Sidecar::Document &recipe,
                 const std::function<bool()> &cancelled = {});

} // namespace FileDuplication

#endif // IPR_EDITOR_FILEDUPLICATION_H
