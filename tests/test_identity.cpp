#include "DesktopIdentity.h"

#include <QTest>

using namespace linkdeck;

class IdentityTest : public QObject {
    Q_OBJECT

private slots:
    void createsAndReloadsPinnedIdentity();
    void rejectsMismatchedPrivateKey();
};

void IdentityTest::createsAndReloadsPinnedIdentity()
{
    QString error;
    const auto first = generateDesktopIdentity(&error);
    QVERIFY2(first.has_value(), qPrintable(error));
    QCOMPARE(first->certificateSha256.size(), 64);
    const auto loaded = parseDesktopIdentity(first->certificatePem, first->privateKeyPem, &error);
    QVERIFY2(loaded.has_value(), qPrintable(error));
    QCOMPARE(loaded->certificateSha256, first->certificateSha256);

    const auto second = generateDesktopIdentity(&error);
    QVERIFY2(second.has_value(), qPrintable(error));
    QVERIFY(second->certificateSha256 != first->certificateSha256);
}

void IdentityTest::rejectsMismatchedPrivateKey()
{
    QString error;
    const auto first = generateDesktopIdentity(&error);
    const auto second = generateDesktopIdentity(&error);
    QVERIFY(first.has_value());
    QVERIFY(second.has_value());
    QVERIFY(!parseDesktopIdentity(first->certificatePem, second->privateKeyPem, &error));
    QVERIFY(!error.isEmpty());
}

QTEST_MAIN(IdentityTest)
#include "test_identity.moc"
