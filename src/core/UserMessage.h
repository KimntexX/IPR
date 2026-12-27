#ifndef IPR_CORE_USERMESSAGE_H
#define IPR_CORE_USERMESSAGE_H

#include <QString>

// The messages of the stable v1 (P7): the user reads a sentence in their language, and the
// technical detail it replaces goes to the log.
namespace UserMessage {

// Writes `detail` to the log and returns `shown`.
QString logged(const QString &shown, const char *detail);

} // namespace UserMessage

#endif // IPR_CORE_USERMESSAGE_H
