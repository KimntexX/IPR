#ifndef IPR_STORAGE_STORAGELOCATION_H
#define IPR_STORAGE_STORAGELOCATION_H

#include <QString>

// Where a photo's bytes are. A folder synced by a drive's client (OneDrive, Google Drive,
// Dropbox, iCloud, Nextcloud...) can keep a file online until it is read: reading it then
// downloads it. A folder of such files is browsed without reading them.
namespace StorageLocation {

// True for a file whose content is not on this computer, so that reading it downloads it.
// Asking reads only the file's attributes. False for a local file, a missing path, and on
// systems that do not mark such files.
bool keptOnline(const QString &path);

} // namespace StorageLocation

#endif // IPR_STORAGE_STORAGELOCATION_H
