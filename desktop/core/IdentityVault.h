#pragma once

#include "DesktopIdentity.h"
#include "ISecretStore.h"

#include <optional>

namespace linkdeck {

struct IdentityLoad {
    std::optional<DesktopIdentity> identity;
    SecretError error = SecretError::Other;
    QString detail;
    bool created = false;
};

// A missing key creates a new identity only while no device trusts this
// desktop. With paired devices a new certificate would break every pairing
// without a visible reason, so the load fails with SecretError::NotFound. A
// locked store or malformed existing identity never rotates the certificate.
IdentityLoad loadOrCreateDesktopIdentity(ISecretStore &store, bool hasTrustedDevices = false);

} // namespace linkdeck
