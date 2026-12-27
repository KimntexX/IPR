#include "LensSource.h"

#include "CameraProfileEngine.h"
#include "LensfunDatabase.h"
#include "LensfunProfiles.h"

#include <atomic>

namespace LensSource {
namespace {

std::atomic<Source> choice{Source::Automatic};
std::atomic<int> generation{0};

} // namespace

Source preferred() { return choice.load(); }
void setPreferred(Source source) { choice.store(source); }

Source fromName(const QString &name)
{
    return name == QStringLiteral("adobe") ? Source::Adobe : name == QStringLiteral("lensfun") ? Source::Lensfun : Source::Automatic;
}

QString name(Source source)
{
    switch (source) {
    case Source::Adobe: return QStringLiteral("adobe");
    case Source::Lensfun: return QStringLiteral("lensfun");
    case Source::Automatic: break;
    }
    return QStringLiteral("auto");
}

QString profileFor(const QString &found, const QString &cameraMake, const QString &cameraModel,
                   const QString &lensMake, const QString &lensModel)
{
    const Source source = preferred();
    if (source == Source::Adobe || (source == Source::Automatic && !found.isEmpty()))
        return found;
    return LensfunProfiles::profileFor(cameraMake, cameraModel, lensMake, lensModel);
}

void sourcesChanged()
{
    ++generation;
    CameraProfileEngine::forgetSelections();
}

QString cacheToken()
{
    return name(preferred()) + QLatin1Char(':') + LensfunDatabase::installedCommit() + QLatin1Char(':') + QString::number(generation.load());
}

} // namespace LensSource
