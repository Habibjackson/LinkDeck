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

// A missing key may create a new identity. A locked store or malformed existing
// identity never silently rotates the desktop's trusted certificate.
IdentityLoad loadOrCreateDesktopIdentity(ISecretStore &store);

} // namespace linkdeck
