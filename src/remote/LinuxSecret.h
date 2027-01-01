#ifndef IPR_REMOTE_LINUXSECRET_H
#define IPR_REMOTE_LINUXSECRET_H

#include <string>

// The Secret Service of the desktop (GNOME Keyring, KWallet), or its portal inside a Flatpak,
// through libsecret. Items use the schema secret-tool writes, with the attributes
// application=IPR and account=<key>, so tokens saved by earlier versions stay readable.
// A call waits at most for D-Bus's own timeout when the service does not answer.
namespace LinuxSecret {

// The secret of an account; empty when there is none or the service is unreachable.
std::string lookup(const std::string &account);
bool store(const std::string &account, const std::string &secret);
// True when the account has no secret left, whether it had one or not.
bool clear(const std::string &account);

} // namespace LinuxSecret

#endif // IPR_REMOTE_LINUXSECRET_H
