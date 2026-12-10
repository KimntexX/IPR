#include "StorageLocation.h"

#include <QDir>
#include <QFile>

#if defined(Q_OS_WIN)
#include <windows.h>
#elif defined(Q_OS_MACOS)
#include <sys/stat.h>
#endif

namespace StorageLocation {

bool keptOnline(const QString &path)
{
    if (path.isEmpty())
        return false;
#if defined(Q_OS_WIN)
    // Cloud Files placeholders (OneDrive, Google Drive, Dropbox, iCloud) and offline files.
#ifndef FILE_ATTRIBUTE_RECALL_ON_DATA_ACCESS
    constexpr DWORD FILE_ATTRIBUTE_RECALL_ON_DATA_ACCESS = 0x00400000;
#endif
#ifndef FILE_ATTRIBUTE_RECALL_ON_OPEN
    constexpr DWORD FILE_ATTRIBUTE_RECALL_ON_OPEN = 0x00040000;
#endif
    const QString native = QDir::toNativeSeparators(path);
    const DWORD attributes = GetFileAttributesW(reinterpret_cast<const wchar_t *>(native.utf16()));
    if (attributes == INVALID_FILE_ATTRIBUTES)
        return false;
    constexpr DWORD online = FILE_ATTRIBUTE_RECALL_ON_DATA_ACCESS | FILE_ATTRIBUTE_RECALL_ON_OPEN |
                             FILE_ATTRIBUTE_OFFLINE;
    return (attributes & online) != 0;
#elif defined(Q_OS_MACOS) && defined(SF_DATALESS)
    // A dataless file of iCloud Drive or a File Provider extension.
    struct stat info {};
    if (stat(QFile::encodeName(path).constData(), &info) != 0)
        return false;
    return (info.st_flags & SF_DATALESS) != 0;
#else
    return false;
#endif
}

} // namespace StorageLocation
