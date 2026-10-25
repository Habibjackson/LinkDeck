#pragma once

#include <QByteArray>
#include <QString>
#include <optional>

namespace linkdeck {

struct DesktopIdentity {
    QByteArray certificatePem;
    QByteArray privateKeyPem;
    QString certificateSha256;
};

// Generates a TLS identity using OpenSSL. The private key must be persisted only
// through a secure secret store; callers must never write it to SQLite or logs.
std::optional<DesktopIdentity> generateDesktopIdentity(QString *error);
std::optional<DesktopIdentity> parseDesktopIdentity(const QByteArray &certificatePem,
    const QByteArray &privateKeyPem, QString *error);

} // namespace linkdeck
