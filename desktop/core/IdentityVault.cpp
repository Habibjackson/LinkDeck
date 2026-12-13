#include "IdentityVault.h"

#include <QJsonDocument>
#include <QJsonObject>

namespace linkdeck {
namespace {
const QString IdentityKey = QStringLiteral("desktop.tls.identity.v1");
}

IdentityLoad loadOrCreateDesktopIdentity(ISecretStore &store, bool hasTrustedDevices)
{
    const SecretRead stored = store.read(IdentityKey);
    if (stored.error == SecretError::NotFound && hasTrustedDevices) {
        return {{}, SecretError::NotFound, QStringLiteral(
            "The desktop identity is missing from the keyring, but paired phones "
            "still trust it. Unlock the keyring that holds it, or unpair every "
            "phone to create a new identity and pair again."), false};
    }
    if (stored.error == SecretError::NotFound) {
        QString error;
        const auto generated = generateDesktopIdentity(&error);
        if (!generated)
            return {{}, SecretError::Other, error, false};
        QJsonObject object{
            {QStringLiteral("certificate"),
                QString::fromLatin1(generated->certificatePem.toBase64())},
            {QStringLiteral("privateKey"),
                QString::fromLatin1(generated->privateKeyPem.toBase64())},
        };
        const QByteArray serialized = QJsonDocument(object).toJson(QJsonDocument::Compact);
        const SecretError writeError = store.write(IdentityKey, serialized);
        if (writeError != SecretError::None)
            return {{}, writeError, QStringLiteral("Cannot save identity to Secret Service"), false};
        return {generated, SecretError::None, {}, true};
    }
    if (stored.error != SecretError::None)
        return {{}, stored.error, QStringLiteral("Secret Service is unavailable or locked"), false};
    if (stored.value.isEmpty() || stored.value.size() > 32768)
        return {{}, SecretError::Other, QStringLiteral("Stored identity is malformed"), false};
    const QJsonDocument document = QJsonDocument::fromJson(stored.value);
    if (!document.isObject())
        return {{}, SecretError::Other, QStringLiteral("Stored identity is malformed"), false};
    const QJsonObject object = document.object();
    const QJsonValue certificate = object.value(QStringLiteral("certificate"));
    const QJsonValue privateKey = object.value(QStringLiteral("privateKey"));
    if (!certificate.isString() || !privateKey.isString())
        return {{}, SecretError::Other, QStringLiteral("Stored identity is malformed"), false};
    const QByteArray certificatePem = QByteArray::fromBase64(certificate.toString().toLatin1(),
        QByteArray::AbortOnBase64DecodingErrors);
    const QByteArray privateKeyPem = QByteArray::fromBase64(privateKey.toString().toLatin1(),
        QByteArray::AbortOnBase64DecodingErrors);
    QString parseError;
    const auto parsed = parseDesktopIdentity(certificatePem, privateKeyPem, &parseError);
    if (!parsed)
        return {{}, SecretError::Other, parseError, false};
    return {parsed, SecretError::None, {}, false};
}

} // namespace linkdeck
