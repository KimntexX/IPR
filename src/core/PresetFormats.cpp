#include "PresetFormats.h"

#include <QCoreApplication>
#include <QFileInfo>

namespace PresetFormats {
namespace {

Conversion readIpr(const QByteArray &bytes)
{
    Conversion conversion;
    conversion.preset = Preset::decode(bytes);
    if (!conversion.preset)
        conversion.error = QCoreApplication::translate("PresetFormats", "Ce fichier n’est pas un préréglage IPR lisible.");
    else if (conversion.preset->format == Preset::Format::Newer)
        conversion.notes.append(QCoreApplication::translate(
            "PresetFormats", "Préréglage d’une version plus récente d’IPR : ses réglages inconnus sont ignorés."));
    return conversion;
}

std::optional<QByteArray> writeIpr(const Preset::Document &preset, QStringList &)
{
    return Preset::encode(preset);
}

QString filter(const Format &format)
{
    QStringList patterns;
    for (const QString &suffix : format.suffixes)
        patterns.append(QStringLiteral("*.") + suffix);
    return format.name + QStringLiteral(" (") + patterns.join(QLatin1Char(' ')) + QLatin1Char(')');
}

} // namespace

const std::vector<Format> &formats()
{
    static const std::vector<Format> all{
        {QStringLiteral("ipr"), QCoreApplication::translate("PresetFormats", "Préréglages IPR"),
         {Preset::Suffix}, readIpr, writeIpr},
    };
    return all;
}

const Format *formatOf(const QString &fileName)
{
    const QString suffix = QFileInfo(fileName).suffix().toLower();
    for (const Format &format : formats())
        if (format.suffixes.contains(suffix))
            return &format;
    return nullptr;
}

QStringList readFilters()
{
    QStringList filters;
    for (const Format &format : formats())
        if (format.read)
            filters.append(filter(format));
    return filters;
}

QStringList writeFilters()
{
    QStringList filters;
    for (const Format &format : formats())
        if (format.write)
            filters.append(filter(format));
    return filters;
}

} // namespace PresetFormats
