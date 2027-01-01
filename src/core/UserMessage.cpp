#include "UserMessage.h"

#include <QDebug>

namespace UserMessage {

QString logged(const QString &shown, const char *detail)
{
    qWarning().noquote() << "IPR |" << QString::fromUtf8(detail);
    return shown;
}

} // namespace UserMessage
