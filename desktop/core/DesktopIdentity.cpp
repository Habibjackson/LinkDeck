#include "DesktopIdentity.h"

#include <openssl/bio.h>
#include <openssl/bn.h>
#include <openssl/ec.h>
#include <openssl/evp.h>
#include <openssl/pem.h>
#include <openssl/rand.h>
#include <openssl/x509.h>
#include <openssl/x509v3.h>

#include <memory>

namespace linkdeck {
namespace {

template <typename T, auto Free>
using Owned = std::unique_ptr<T, decltype(Free)>;

QByteArray pemFromBio(BIO *bio)
{
    char *data = nullptr;
    const long size = BIO_get_mem_data(bio, &data);
    return size > 0 && size <= 16384 ? QByteArray(data, qsizetype(size)) : QByteArray();
}

QString fingerprint(X509 *certificate)
{
    unsigned char bytes[EVP_MAX_MD_SIZE];
    unsigned int length = 0;
    if (X509_digest(certificate, EVP_sha256(), bytes, &length) != 1 || length != 32)
        return {};
    return QString::fromLatin1(QByteArray(reinterpret_cast<const char *>(bytes), length).toHex());
}

bool addExtension(X509 *certificate, X509V3_CTX *context, int nid, const char *value)
{
    Owned<X509_EXTENSION, X509_EXTENSION_free> extension(
        X509V3_EXT_conf_nid(nullptr, context, nid, const_cast<char *>(value)),
        X509_EXTENSION_free);
    return extension && X509_add_ext(certificate, extension.get(), -1) == 1;
}

void setError(QString *error, const QString &message)
{
    if (error)
        *error = message;
}

} // namespace

std::optional<DesktopIdentity> generateDesktopIdentity(QString *error)
{
    Owned<EVP_PKEY_CTX, EVP_PKEY_CTX_free> keyContext(
        EVP_PKEY_CTX_new_id(EVP_PKEY_EC, nullptr), EVP_PKEY_CTX_free);
    if (!keyContext || EVP_PKEY_keygen_init(keyContext.get()) <= 0
        || EVP_PKEY_CTX_set_ec_paramgen_curve_nid(keyContext.get(), NID_X9_62_prime256v1) <= 0) {
        setError(error, QStringLiteral("Cannot initialize TLS identity generation"));
        return std::nullopt;
    }
    EVP_PKEY *rawKey = nullptr;
    if (EVP_PKEY_keygen(keyContext.get(), &rawKey) <= 0) {
        setError(error, QStringLiteral("Cannot generate TLS private key"));
        return std::nullopt;
    }
    Owned<EVP_PKEY, EVP_PKEY_free> key(rawKey, EVP_PKEY_free);
    Owned<X509, X509_free> certificate(X509_new(), X509_free);
    Owned<BIGNUM, BN_free> serial(BN_new(), BN_free);
    unsigned char randomSerial[16];
    if (!certificate || !serial || RAND_bytes(randomSerial, sizeof(randomSerial)) != 1
        || !BN_bin2bn(randomSerial, sizeof(randomSerial), serial.get())
        || !BN_to_ASN1_INTEGER(serial.get(), X509_get_serialNumber(certificate.get()))
        || X509_set_version(certificate.get(), 2) != 1
        || !X509_gmtime_adj(X509_getm_notBefore(certificate.get()), -3600)
        || !X509_gmtime_adj(X509_getm_notAfter(certificate.get()), 60L * 60 * 24 * 365 * 5)
        || X509_set_pubkey(certificate.get(), key.get()) != 1) {
        setError(error, QStringLiteral("Cannot create TLS certificate"));
        return std::nullopt;
    }

    X509_NAME *subject = X509_get_subject_name(certificate.get());
    if (!subject || X509_NAME_add_entry_by_txt(subject, "CN", MBSTRING_ASC,
            reinterpret_cast<const unsigned char *>("LinkDeck Desktop"), -1, -1, 0) != 1
        || X509_set_issuer_name(certificate.get(), subject) != 1) {
        setError(error, QStringLiteral("Cannot set TLS certificate subject"));
        return std::nullopt;
    }
    X509V3_CTX extensionContext {};
    X509V3_set_ctx(&extensionContext, certificate.get(), certificate.get(), nullptr, nullptr, 0);
    if (!addExtension(certificate.get(), &extensionContext, NID_basic_constraints,
            "critical,CA:FALSE")
        || !addExtension(certificate.get(), &extensionContext, NID_key_usage,
            "critical,digitalSignature")
        || !addExtension(certificate.get(), &extensionContext, NID_ext_key_usage,
            "serverAuth,clientAuth")
        || X509_sign(certificate.get(), key.get(), EVP_sha256()) <= 0) {
        setError(error, QStringLiteral("Cannot sign TLS certificate"));
        return std::nullopt;
    }

    Owned<BIO, BIO_free> certificateBio(BIO_new(BIO_s_mem()), BIO_free);
    Owned<BIO, BIO_free> keyBio(BIO_new(BIO_s_mem()), BIO_free);
    if (!certificateBio || !keyBio
        || PEM_write_bio_X509(certificateBio.get(), certificate.get()) != 1
        || PEM_write_bio_PrivateKey(keyBio.get(), key.get(), nullptr, nullptr, 0, nullptr,
               nullptr) != 1) {
        setError(error, QStringLiteral("Cannot serialize TLS identity"));
        return std::nullopt;
    }
    DesktopIdentity identity{pemFromBio(certificateBio.get()), pemFromBio(keyBio.get()),
        fingerprint(certificate.get())};
    if (identity.certificatePem.isEmpty() || identity.privateKeyPem.isEmpty()
        || identity.certificateSha256.isEmpty()) {
        setError(error, QStringLiteral("TLS identity is incomplete"));
        return std::nullopt;
    }
    return identity;
}

std::optional<DesktopIdentity> parseDesktopIdentity(const QByteArray &certificatePem,
    const QByteArray &privateKeyPem, QString *error)
{
    if (certificatePem.isEmpty() || certificatePem.size() > 16384
        || privateKeyPem.isEmpty() || privateKeyPem.size() > 16384) {
        setError(error, QStringLiteral("TLS identity has invalid size"));
        return std::nullopt;
    }
    Owned<BIO, BIO_free> certificateBio(
        BIO_new_mem_buf(certificatePem.constData(), int(certificatePem.size())), BIO_free);
    Owned<BIO, BIO_free> keyBio(
        BIO_new_mem_buf(privateKeyPem.constData(), int(privateKeyPem.size())), BIO_free);
    Owned<X509, X509_free> certificate(
        certificateBio ? PEM_read_bio_X509(certificateBio.get(), nullptr, nullptr, nullptr) : nullptr,
        X509_free);
    Owned<EVP_PKEY, EVP_PKEY_free> key(
        keyBio ? PEM_read_bio_PrivateKey(keyBio.get(), nullptr, nullptr, nullptr) : nullptr,
        EVP_PKEY_free);
    if (!certificate || !key || X509_check_private_key(certificate.get(), key.get()) != 1
        || X509_cmp_current_time(X509_get0_notBefore(certificate.get())) != -1
        || X509_cmp_current_time(X509_get0_notAfter(certificate.get())) != 1) {
        setError(error, QStringLiteral("Stored TLS identity is invalid or expired"));
        return std::nullopt;
    }
    const QString digest = fingerprint(certificate.get());
    if (digest.isEmpty()) {
        setError(error, QStringLiteral("Cannot fingerprint TLS identity"));
        return std::nullopt;
    }
    return DesktopIdentity{certificatePem, privateKeyPem, digest};
}

} // namespace linkdeck
