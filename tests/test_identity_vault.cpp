#include "IdentityVault.h"

#include <QTest>

using namespace linkdeck;

class MemorySecretStore final : public ISecretStore {
public:
    SecretRead read(const QString &) override
    {
        return unavailable ? SecretRead{SecretError::Unavailable, {}}
            : value.isEmpty() ? SecretRead{SecretError::NotFound, {}}
                              : SecretRead{SecretError::None, value};
    }
    SecretError write(const QString &, const QByteArray &newValue) override
    {
        ++writes;
        value = newValue;
        return SecretError::None;
    }
    QByteArray value;
    int writes = 0;
    bool unavailable = false;
};

class IdentityVaultTest : public QObject {
    Q_OBJECT

private slots:
    void createsOnceAndPreservesPin();
    void blockedStoreDoesNotRotate();
    void corruptStoreDoesNotRotate();
    void missingIdentityWithTrustedDevicesDoesNotRotate();
};

void IdentityVaultTest::createsOnceAndPreservesPin()
{
    MemorySecretStore store;
    const IdentityLoad created = loadOrCreateDesktopIdentity(store);
    QVERIFY(created.identity.has_value());
    QVERIFY(created.created);
    QCOMPARE(store.writes, 1);
    const IdentityLoad loaded = loadOrCreateDesktopIdentity(store);
    QVERIFY(loaded.identity.has_value());
    QVERIFY(!loaded.created);
    QCOMPARE(store.writes, 1);
    QCOMPARE(loaded.identity->certificateSha256, created.identity->certificateSha256);
}

void IdentityVaultTest::blockedStoreDoesNotRotate()
{
    MemorySecretStore store;
    store.unavailable = true;
    const IdentityLoad result = loadOrCreateDesktopIdentity(store);
    QVERIFY(!result.identity.has_value());
    QCOMPARE(result.error, SecretError::Unavailable);
    QCOMPARE(store.writes, 0);
}

void IdentityVaultTest::corruptStoreDoesNotRotate()
{
    MemorySecretStore store;
    store.value = "not an identity";
    const IdentityLoad result = loadOrCreateDesktopIdentity(store);
    QVERIFY(!result.identity.has_value());
    QCOMPARE(store.writes, 0);
}

void IdentityVaultTest::missingIdentityWithTrustedDevicesDoesNotRotate()
{
    MemorySecretStore store;
    const IdentityLoad refused = loadOrCreateDesktopIdentity(store, true);
    QVERIFY(!refused.identity.has_value());
    QCOMPARE(refused.error, SecretError::NotFound);
    QVERIFY(!refused.detail.isEmpty());
    QCOMPARE(store.writes, 0);

    // Once the last phone is unpaired a new identity may be created, and an
    // existing identity always loads whether or not devices are paired.
    const IdentityLoad created = loadOrCreateDesktopIdentity(store, false);
    QVERIFY(created.created);
    const IdentityLoad loaded = loadOrCreateDesktopIdentity(store, true);
    QVERIFY(loaded.identity.has_value());
    QCOMPARE(loaded.identity->certificateSha256, created.identity->certificateSha256);
    QCOMPARE(store.writes, 1);
}

QTEST_MAIN(IdentityVaultTest)
#include "test_identity_vault.moc"
