// No Qt header in this file: glib declares a member named `signals`, which Qt defines as a keyword.
#include <libsecret/secret.h>

#include "LinuxSecret.h"

namespace LinuxSecret {

namespace {

// secret-tool's schema; the zeroed entry after the two attributes ends their list.
SecretSchema genericSchema()
{
    SecretSchema schema{};
    schema.name = "org.freedesktop.Secret.Generic";
    schema.flags = SECRET_SCHEMA_DONT_MATCH_NAME;
    schema.attributes[0] = {"application", SECRET_SCHEMA_ATTRIBUTE_STRING};
    schema.attributes[1] = {"account", SECRET_SCHEMA_ATTRIBUTE_STRING};
    return schema;
}

const SecretSchema *schema()
{
    static const SecretSchema generic = genericSchema();
    return &generic;
}

const char *const application = "IPR";

// Clears the error a call reported; true when there was none.
bool succeeded(GError *error)
{
    if (!error)
        return true;
    g_error_free(error);
    return false;
}

} // namespace

std::string lookup(const std::string &account)
{
    GError *error = nullptr;
    gchar *secret = secret_password_lookup_sync(schema(), nullptr, &error, "application", application,
                                                "account", account.c_str(), nullptr);
    if (!succeeded(error) || !secret) {
        if (secret)
            secret_password_free(secret);
        return {};
    }
    std::string value(secret);
    secret_password_free(secret);
    return value;
}

bool store(const std::string &account, const std::string &secret)
{
    GError *error = nullptr;
    const gboolean stored = secret_password_store_sync(schema(), SECRET_COLLECTION_DEFAULT, "IPR Remote",
                                                       secret.c_str(), nullptr, &error, "application",
                                                       application, "account", account.c_str(), nullptr);
    return succeeded(error) && stored;
}

bool clear(const std::string &account)
{
    GError *error = nullptr;
    secret_password_clear_sync(schema(), nullptr, &error, "application", application, "account",
                               account.c_str(), nullptr);
    return succeeded(error);
}

} // namespace LinuxSecret
