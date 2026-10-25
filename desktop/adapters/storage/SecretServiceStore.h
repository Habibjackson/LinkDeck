#pragma once

#include "ISecretStore.h"

namespace linkdeck {

class SecretServiceStore final : public ISecretStore {
public:
    SecretRead read(const QString &key) override;
    SecretError write(const QString &key, const QByteArray &value) override;
};

} // namespace linkdeck
