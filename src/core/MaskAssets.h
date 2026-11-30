#ifndef IPR_CORE_MASKASSETS_H
#define IPR_CORE_MASKASSETS_H

#include "Image.h"
#include "LocalAdjustments.h"
#include "Retouch.h"

#include <QString>

#include <memory>

// Pixel masks of the object shapes (B5 D4, issue #21) and of the retouches' objects (B6), kept beside the sidecar in
// "<photo>.ipr-data". An asset is a grey PNG named by the SHA-256 of its bytes: the
// same mask is stored once, a stored file never changes, and a damaged or edited one
// is recognised as lost. Assets are never deleted by IPR: undo, history and other
// recipes may still refer to them.
namespace MaskAssets {

// "<photo>.ipr-data", beside the photo and its sidecar.
QString folder(const QString &photo);

// Stores a mask (U8, one channel) and gives its name, or an empty name with error set.
// Writing is atomic; an existing asset of that name is kept as it is.
QString store(const QString &photo, const ipr::Image &mask, QString *error = nullptr);

// The asset's pixels, or null when it is missing, unreadable or does not match its name.
std::shared_ptr<const ipr::Image> load(const QString &photo, const QString &name);

// Attaches to every object shape the pixels of its asset beside this photo. True when
// none is missing.
bool attach(const QString &photo, LocalAdjustments::Masks &masks);
// The same for the objects the retouches take their zone from (B6).
bool attach(const QString &photo, Retouch::Operations &retouches);

} // namespace MaskAssets

#endif // IPR_CORE_MASKASSETS_H
