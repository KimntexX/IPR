#include "CredentialStore.h"

#include <utility>

#if defined(Q_OS_WIN)
#include <windows.h>
#include <wincred.h>
#elif defined(Q_OS_MACOS)
#include <Security/Security.h>
#elif defined(Q_OS_LINUX)
#include "LinuxSecret.h"
#endif

namespace {

const auto prefix = QStringLiteral("IPR/Remote/");

#if defined(Q_OS_WIN)
QByteArray read(const QString &key)
{
    const auto target = (prefix + key).toStdWString();
    PCREDENTIALW credential = nullptr;
    if (!CredReadW(target.c_str(), CRED_TYPE_GENERIC, 0, &credential) || !credential)
        return {};
    const QByteArray token(reinterpret_cast<const char *>(credential->CredentialBlob),
                           credential->CredentialBlobSize);
    CredFree(credential);
    return token;
}

bool write(const QString &key, const QByteArray &token)
{
    auto target = (prefix + key).toStdWString();
    CREDENTIALW credential{};
    credential.Type = CRED_TYPE_GENERIC;
    credential.TargetName = target.data();
    credential.CredentialBlobSize = DWORD(token.size());
    credential.CredentialBlob = reinterpret_cast<LPBYTE>(const_cast<char *>(token.constData()));
    credential.Persist = CRED_PERSIST_LOCAL_MACHINE;
    return CredWriteW(&credential, 0);
}

bool remove(const QString &key)
{
    const auto target = (prefix + key).toStdWString();
    return CredDeleteW(target.c_str(), CRED_TYPE_GENERIC, 0) || GetLastError() == ERROR_NOT_FOUND;
}
#elif defined(Q_OS_MACOS)
CFMutableDictionaryRef keychainQuery(const QString &key)
{
    auto query = CFDictionaryCreateMutable(nullptr, 0, &kCFTypeDictionaryKeyCallBacks,
                                          &kCFTypeDictionaryValueCallBacks);
    const auto bytes = key.toUtf8();
    auto account = CFStringCreateWithBytes(nullptr, reinterpret_cast<const UInt8 *>(bytes.constData()),
                                          bytes.size(), kCFStringEncodingUTF8, false);
    if (!query || !account) {
        if (query)
            CFRelease(query);
        if (account)
            CFRelease(account);
        return nullptr;
    }
    CFDictionarySetValue(query, kSecClass, kSecClassGenericPassword);
    CFDictionarySetValue(query, kSecAttrService, CFSTR("IPR Remote"));
    CFDictionarySetValue(query, kSecAttrAccount, account);
    CFRelease(account);
    return query;
}

QByteArray read(const QString &key)
{
    auto query = keychainQuery(key);
    if (!query)
        return {};
    CFDictionarySetValue(query, kSecReturnData, kCFBooleanTrue);
    CFDictionarySetValue(query, kSecUseAuthenticationUI, kSecUseAuthenticationUIFail);
    CFTypeRef found = nullptr;
    const auto status = SecItemCopyMatching(query, &found);
    CFRelease(query);
    QByteArray token;
    if (status == errSecSuccess && found && CFGetTypeID(found) == CFDataGetTypeID()) {
        auto data = static_cast<CFDataRef>(found);
        token = QByteArray(reinterpret_cast<const char *>(CFDataGetBytePtr(data)), CFDataGetLength(data));
    }
    if (found)
        CFRelease(found);
    return token;
}

bool write(const QString &key, const QByteArray &token)
{
    auto query = keychainQuery(key);
    if (!query)
        return false;
    auto data = CFDataCreate(nullptr, reinterpret_cast<const UInt8 *>(token.constData()), token.size());
    if (!data) {
        CFRelease(query);
        return false;
    }
    const void *keys[] = {kSecValueData};
    const void *values[] = {data};
    auto attributes = CFDictionaryCreate(nullptr, keys, values, 1, &kCFTypeDictionaryKeyCallBacks,
                                         &kCFTypeDictionaryValueCallBacks);
    if (!attributes) {
        CFRelease(data);
        CFRelease(query);
        return false;
    }
    CFDictionarySetValue(query, kSecUseAuthenticationUI, kSecUseAuthenticationUIFail);
    auto status = SecItemUpdate(query, attributes);
    if (status == errSecItemNotFound) {
        CFDictionaryRemoveValue(query, kSecUseAuthenticationUI);
        CFDictionarySetValue(query, kSecValueData, data);
        status = SecItemAdd(query, nullptr);
        if (status == errSecDuplicateItem) {
            CFDictionaryRemoveValue(query, kSecValueData);
            CFDictionarySetValue(query, kSecUseAuthenticationUI, kSecUseAuthenticationUIFail);
            status = SecItemUpdate(query, attributes);
        }
    }
    CFRelease(attributes);
    CFRelease(data);
    CFRelease(query);
    return status == errSecSuccess;
}

bool remove(const QString &key)
{
    auto query = keychainQuery(key);
    if (!query)
        return false;
    CFDictionarySetValue(query, kSecUseAuthenticationUI, kSecUseAuthenticationUIFail);
    const auto status = SecItemDelete(query);
    CFRelease(query);
    return status == errSecSuccess || status == errSecItemNotFound;
}
#elif defined(Q_OS_LINUX)
QByteArray read(const QString &key)
{
    return QByteArray::fromStdString(LinuxSecret::lookup(key.toStdString()));
}

bool write(const QString &key, const QByteArray &token)
{
    return LinuxSecret::store(key.toStdString(), token.toStdString());
}

bool remove(const QString &key)
{
    return LinuxSecret::clear(key.toStdString());
}
#else
QByteArray read(const QString &) { return {}; }
bool write(const QString &, const QByteArray &) { return false; }
bool remove(const QString &) { return false; }
#endif

} // namespace

namespace CredentialStore {

Vault systemVault()
{
    return {
        [](const QString &key) { return read(key); },
        [](const QString &key, const QByteArray &token) { return write(key, token); },
        [](const QString &key) { return remove(key); }};
}

} // namespace CredentialStore
