#pragma once

#include <QByteArray>
#include <QString>

namespace linkdeck {

enum class SecretError { None, NotFound, Unavailable, Denied, TimedOut, Other };

struct SecretRead {
    SecretError error = SecretError::Other;
    QByteArray value;
};

class ISecretStore {
public:
    virtual ~ISecretStore() = default;
    virtual SecretRead read(const QString &key) = 0;
    virtual SecretError write(const QString &key, const QByteArray &value) = 0;
};

} // namespace linkdeck
