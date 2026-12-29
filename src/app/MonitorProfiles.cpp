#include "MonitorProfiles.h"

#include <QFile>
#include <QScreen>

#if defined(Q_OS_WIN)
#include <QtGui/qscreen_platform.h>
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <string>
#include <vector>
#elif defined(Q_OS_MACOS)
#include <ApplicationServices/ApplicationServices.h>
#elif defined(IPR_WITH_COLORD)
#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusInterface>
#include <QDBusObjectPath>
#include <QDBusReply>
#include <QDBusVariant>
#endif

namespace MonitorProfiles {

namespace {

[[maybe_unused]] QByteArray readFile(const QString &path)
{
    QFile file(path);
    // A monitor profile is a few kilobytes; a LUT profile rarely passes a few megabytes.
    constexpr qint64 Limit = 64 * 1024 * 1024;
    if (path.isEmpty() || !file.open(QIODevice::ReadOnly) || file.size() > Limit)
        return {};
    return file.readAll();
}

#if defined(Q_OS_WIN)

// HDR or automatic colour management (Windows 11) on the monitor of this GDI device: Windows
// converts the sRGB it receives for the monitor itself.
bool windowsConvertsColour(const wchar_t *gdiName)
{
    UINT32 pathCount = 0, modeCount = 0;
    if (GetDisplayConfigBufferSizes(QDC_ONLY_ACTIVE_PATHS, &pathCount, &modeCount) != ERROR_SUCCESS)
        return false;
    std::vector<DISPLAYCONFIG_PATH_INFO> paths(pathCount);
    std::vector<DISPLAYCONFIG_MODE_INFO> modes(modeCount);
    if (QueryDisplayConfig(QDC_ONLY_ACTIVE_PATHS, &pathCount, paths.data(), &modeCount, modes.data(), nullptr) !=
        ERROR_SUCCESS)
        return false;
    for (UINT32 i = 0; i < pathCount; ++i) {
        DISPLAYCONFIG_SOURCE_DEVICE_NAME source = {};
        source.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME;
        source.header.size = sizeof(source);
        source.header.adapterId = paths[i].sourceInfo.adapterId;
        source.header.id = paths[i].sourceInfo.id;
        if (DisplayConfigGetDeviceInfo(&source.header) != ERROR_SUCCESS || wcscmp(source.viewGdiDeviceName, gdiName) != 0)
            continue;
        DISPLAYCONFIG_GET_ADVANCED_COLOR_INFO colour = {};
        colour.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_ADVANCED_COLOR_INFO;
        colour.header.size = sizeof(colour);
        colour.header.adapterId = paths[i].targetInfo.adapterId;
        colour.header.id = paths[i].targetInfo.id;
        if (DisplayConfigGetDeviceInfo(&colour.header) == ERROR_SUCCESS)
            return colour.advancedColorEnabled || colour.wideColorEnforced;
    }
    return false;
}

SystemProfile platformProfile(QScreen *screen)
{
    SystemProfile result;
    const auto *native = screen->nativeInterface<QNativeInterface::QWindowsScreen>();
    MONITORINFOEXW info = {};
    info.cbSize = sizeof(info);
    if (!native || !GetMonitorInfoW(native->handle(), &info))
        return result;
    if (windowsConvertsColour(info.szDevice)) {
        result.management = Management::System;
        return result;
    }
    HDC dc = CreateDCW(L"DISPLAY", info.szDevice, nullptr, nullptr);
    if (!dc)
        return result;
    DWORD length = 0;
    GetICMProfileW(dc, &length, nullptr);
    std::wstring path(length, L'\0');
    const bool found = length > 0 && GetICMProfileW(dc, &length, path.data());
    DeleteDC(dc);
    if (!found)
        return result;
    result.origin = QString::fromWCharArray(path.c_str());
    result.icc = readFile(result.origin);
    return result;
}

#elif defined(Q_OS_MACOS)

SystemProfile platformProfile(QScreen *screen)
{
    SystemProfile result;
    const QPointF centre = screen->geometry().center();
    CGDirectDisplayID display = 0;
    uint32_t count = 0;
    if (CGGetDisplaysWithPoint(CGPointMake(centre.x(), centre.y()), 1, &display, &count) != kCGErrorSuccess || count == 0)
        return result;
    CGColorSpaceRef space = CGDisplayCopyColorSpace(display);
    if (!space)
        return result;
    if (CFDataRef data = CGColorSpaceCopyICCData(space)) {
        result.icc = QByteArray(reinterpret_cast<const char *>(CFDataGetBytePtr(data)), CFDataGetLength(data));
        CFRelease(data);
    }
    CGColorSpaceRelease(space);
    result.origin = QStringLiteral("ColorSync");
    return result;
}

#elif defined(IPR_WITH_COLORD)

QVariant colordProperty(const QString &path, const QString &interface, const QString &name)
{
    QDBusInterface properties(QStringLiteral("org.freedesktop.ColorManager"), path,
                              QStringLiteral("org.freedesktop.DBus.Properties"), QDBusConnection::systemBus());
    properties.setTimeout(500);
    const QDBusReply<QDBusVariant> reply = properties.call(QStringLiteral("Get"), interface, name);
    return reply.isValid() ? reply.value().variant() : QVariant();
}

// colord, which the desktop (GNOME, KDE) fills with the profile of each output.
SystemProfile platformProfile(QScreen *screen)
{
    SystemProfile result;
    QDBusInterface manager(QStringLiteral("org.freedesktop.ColorManager"), QStringLiteral("/org/freedesktop/ColorManager"),
                           QStringLiteral("org.freedesktop.ColorManager"), QDBusConnection::systemBus());
    if (!manager.isValid())
        return result;
    manager.setTimeout(500);
    const QDBusReply<QDBusObjectPath> device =
        manager.call(QStringLiteral("FindDeviceByProperty"), QStringLiteral("XRANDR_name"), screen->name());
    if (!device.isValid())
        return result;
    const QVariant profiles = colordProperty(device.value().path(), QStringLiteral("org.freedesktop.ColorManager.Device"),
                                             QStringLiteral("Profiles"));
    if (!profiles.canConvert<QDBusArgument>())
        return result;
    const QList<QDBusObjectPath> paths = qdbus_cast<QList<QDBusObjectPath>>(profiles.value<QDBusArgument>());
    if (paths.isEmpty())
        return result;
    result.origin = colordProperty(paths.first().path(), QStringLiteral("org.freedesktop.ColorManager.Profile"),
                                   QStringLiteral("Filename")).toString();
    result.icc = readFile(result.origin);
    return result;
}

#else

SystemProfile platformProfile(QScreen *)
{
    return {};
}

#endif

} // namespace

SystemProfile systemProfile(QScreen *screen)
{
    return screen ? platformProfile(screen) : SystemProfile{};
}

} // namespace MonitorProfiles
