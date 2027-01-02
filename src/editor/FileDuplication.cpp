#include "FileDuplication.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRandomGenerator>

namespace FileDuplication {
namespace {

constexpr int MostCopies = 999;

QString tr(const char *text)
{
    return QCoreApplication::translate("FileDuplication", text);
}

// Taken by a file, or by the .ipr of a photo that is gone: its settings are the user's still.
bool taken(const QString &path)
{
    return QFileInfo::exists(path) || QFileInfo::exists(Sidecar::path(path));
}

} // namespace

QString copyName(const QString &source, int copy)
{
    const QFileInfo info(source);
    const QString suffix = info.suffix().isEmpty() ? QString() : QLatin1Char('.') + info.suffix();
    const QString mark = copy <= 1 ? tr("copie") : tr("copie %1").arg(copy);
    return info.absoluteDir().filePath(info.completeBaseName() + QStringLiteral(" (") + mark + QLatin1Char(')') + suffix);
}

Result duplicate(const QString &source, const Sidecar::Document &recipe, const std::function<bool()> &cancelled)
{
    const auto stopped = [&cancelled] { return cancelled && cancelled(); };
    const QFileInfo info(source);
    if (!info.isFile())
        return {{}, tr("le fichier de la photo n’existe plus.")};
    // Of no image type: the folder's film strip never lists it while it fills.
    const QString temporary = info.absoluteFilePath() + QStringLiteral(".ipr-copy-") +
        QString::number(QRandomGenerator::global()->generate64(), 16);
    if (!QFile::copy(info.absoluteFilePath(), temporary)) {
        QFile::remove(temporary);
        return {{}, tr("la copie a échoué : vérifiez l’espace disque et les permissions du dossier.")};
    }
    if (stopped()) {
        QFile::remove(temporary);
        return {{}, tr("duplication annulée.")};
    }
    QString target;
    for (int copy = 1; copy <= MostCopies && target.isEmpty(); ++copy) {
        const QString candidate = copyName(source, copy);
        if (taken(candidate))
            continue;
        // QFile::rename never replaces a file: one taken meanwhile sends to the next name.
        if (QFile::rename(temporary, candidate))
            target = candidate;
        else if (!QFileInfo::exists(candidate))
            break;
    }
    if (target.isEmpty()) {
        QFile::remove(temporary);
        return {{}, tr("aucun nom de copie libre dans le dossier, ou le dossier refuse l’écriture.")};
    }
    if (!Sidecar::write(target, recipe)) {
        QFile::remove(target);
        return {{}, tr("les réglages de la copie n’ont pas pu être écrits.")};
    }
    return {target, {}};
}

} // namespace FileDuplication
