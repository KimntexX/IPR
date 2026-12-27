#ifndef IPR_REMOTE_CREDENTIALSTORE_H
#define IPR_REMOTE_CREDENTIALSTORE_H

#include <QByteArray>
#include <QString>

#include <functional>

namespace CredentialStore {

struct Vault {
    std::function<QByteArray(const QString &)> read;
    std::function<bool(const QString &, const QByteArray &)> write;
    std::function<bool(const QString &)> remove;
};

Vault systemVault();

} // namespace CredentialStore

#endif // IPR_REMOTE_CREDENTIALSTORE_H
