#include "DeviceRepository.h"

#include <QCryptographicHash>
#include <QFile>
#include <QTemporaryDir>
#include <QTest>

using namespace linkdeck;

class RepositoryTest : public QObject {
    Q_OBJECT

private slots:
    void addsAndRevokesDevice();
    void rejectsDuplicateIdentity();
    void notificationSnapshotsAndRemovalAreIdempotent();
    void transferReceiptsBlockCompletedReplay();
    void outgoingSharesAreDeviceScoped();
    void importedMediaDeduplicatesExistingBytes();
};

void RepositoryTest::addsAndRevokesDevice()
{
    DeviceRepository repository(QStringLiteral(":memory:"));
    QVERIFY2(repository.isOpen(), qPrintable(repository.error()));
    QVERIFY(repository.addDevice({QStringLiteral("d1"), QStringLiteral("Phone"),
        QStringLiteral("android"), QStringLiteral("fingerprint1"), {}}));
    QCOMPARE(repository.devices().size(), 1);
    QVERIFY(repository.revokeDevice(QStringLiteral("d1")));
    QCOMPARE(repository.devices().size(), 0);
    QVERIFY(!repository.revokeDevice(QStringLiteral("d1")));
    QVERIFY(repository.addDevice({QStringLiteral("d2"), QStringLiteral("Phone"),
        QStringLiteral("android"), QStringLiteral("fingerprint1"), {}}));
}

void RepositoryTest::rejectsDuplicateIdentity()
{
    DeviceRepository repository(QStringLiteral(":memory:"));
    QVERIFY(repository.isOpen());
    QVERIFY(repository.addDevice({QStringLiteral("d1"), QStringLiteral("Phone A"),
        QStringLiteral("android"), QStringLiteral("same"), {}}));
    QVERIFY(!repository.addDevice({QStringLiteral("d2"), QStringLiteral("Phone B"),
        QStringLiteral("android"), QStringLiteral("same"), {}}));
}

void RepositoryTest::notificationSnapshotsAndRemovalAreIdempotent()
{
    DeviceRepository repository(QStringLiteral(":memory:"));
    QVERIFY(repository.isOpen());
    QVERIFY(repository.addDevice({QStringLiteral("phone"), QStringLiteral("Phone"),
        QStringLiteral("android"), QStringLiteral("pin"), {}}));
    const PhoneNotification alert{QStringLiteral("phone"), QStringLiteral("source-1"),
        QStringLiteral("org.example.chat"), QStringLiteral("Chat"),
        QStringLiteral("Hello"), QStringLiteral("A message"),
        QStringLiteral("2026-10-25T04:00:00.000Z"), {}};
    QCOMPARE(repository.upsertNotification(alert), NotificationWriteResult::Changed);
    QCOMPARE(repository.upsertNotification(alert), NotificationWriteResult::Unchanged);
    QCOMPARE(repository.notifications().size(), 1);
    QCOMPARE(repository.notifications().first().packageName,
        QStringLiteral("org.example.chat"));
    QCOMPARE(repository.removeNotification(QStringLiteral("phone"),
        QStringLiteral("source-1")), NotificationWriteResult::Changed);
    QCOMPARE(repository.removeNotification(QStringLiteral("phone"),
        QStringLiteral("source-1")), NotificationWriteResult::Unchanged);
    QVERIFY(!repository.notifications().first().removedAt.isEmpty());
    QCOMPARE(repository.upsertNotification(alert), NotificationWriteResult::Changed);
    QVERIFY(repository.notifications().first().removedAt.isEmpty());
    QVERIFY(repository.removeNotificationsExcept(QStringLiteral("phone"),
        {QStringLiteral("source-1")}));
    QVERIFY(repository.notifications().first().removedAt.isEmpty());
    QVERIFY(repository.removeNotificationsExcept(QStringLiteral("phone"), {}));
    QVERIFY(!repository.notifications().first().removedAt.isEmpty());
    QCOMPARE(repository.notificationRetentionDays(), 7);
    QVERIFY(!repository.setNotificationRetentionDays(-1));
    QVERIFY(repository.setNotificationRetentionDays(0));
    QCOMPARE(repository.notificationRetentionDays(), 0);
    QCOMPARE(repository.notifications().size(), 0);
    QVERIFY(repository.clearNotifications());
    QCOMPARE(repository.notifications().size(), 0);
}

void RepositoryTest::transferReceiptsBlockCompletedReplay()
{
    DeviceRepository repository(QStringLiteral(":memory:"));
    QVERIFY(repository.isOpen());
    QVERIFY(repository.addDevice({QStringLiteral("phone"), QStringLiteral("Phone"),
        QStringLiteral("android"), QStringLiteral("pin"), {}}));
    const TransferRecord offer{QStringLiteral("transfer-1"), QStringLiteral("phone"),
        QStringLiteral("picture.jpg"), 42, QString(64, QLatin1Char('a'))};
    QCOMPARE(repository.recordIncomingOffer(offer), TransferOfferResult::Accepted);
    QCOMPARE(repository.recordIncomingOffer(offer), TransferOfferResult::Accepted);
    QVERIFY(repository.updateTransfer(offer.id, 12, QStringLiteral("receiving")));
    QCOMPARE(repository.transfers().first().confirmedBytes, 12);
    QVERIFY(repository.updateTransfer(offer.id, 42, QStringLiteral("completed"),
        QStringLiteral("/tmp/picture.jpg")));
    QCOMPARE(repository.recordIncomingOffer(offer), TransferOfferResult::AlreadyCompleted);
    TransferRecord altered = offer;
    altered.fileName = QStringLiteral("other.jpg");
    QCOMPARE(repository.recordIncomingOffer(altered), TransferOfferResult::Conflict);
    QCOMPARE(repository.transfers().size(), 1);
    QVERIFY(repository.clearTransferHistory());
    QCOMPARE(repository.transfers().size(), 0);
}

void RepositoryTest::outgoingSharesAreDeviceScoped()
{
    DeviceRepository repository(QStringLiteral(":memory:"));
    QVERIFY(repository.isOpen());
    QVERIFY(repository.addDevice({QStringLiteral("a"), QStringLiteral("Phone A"),
        QStringLiteral("android"), QStringLiteral("pin-a"), {}}));
    QVERIFY(repository.addDevice({QStringLiteral("b"), QStringLiteral("Phone B"),
        QStringLiteral("android"), QStringLiteral("pin-b"), {}}));
    QVERIFY(repository.queueOutgoingShare({QStringLiteral("item-a"),
        QStringLiteral("a"), QStringLiteral("text"), QStringLiteral("Only A"), {}}));
    QVERIFY(repository.queueOutgoingShare({QStringLiteral("item-b"),
        QStringLiteral("b"), QStringLiteral("text"), QStringLiteral("Only B"), {}}));
    QCOMPARE(repository.outgoingShares(QStringLiteral("a")).first().text,
        QStringLiteral("Only A"));
    QCOMPARE(repository.outgoingShares(QStringLiteral("b")).first().text,
        QStringLiteral("Only B"));
    QVERIFY(!repository.acknowledgeOutgoingShare(QStringLiteral("b"),
        QStringLiteral("item-a")));
    QCOMPARE(repository.outgoingShares(QStringLiteral("a")).size(), 1);
    QVERIFY(repository.acknowledgeOutgoingShare(QStringLiteral("a"),
        QStringLiteral("item-a")));
    QVERIFY(repository.outgoingShares(QStringLiteral("a")).isEmpty());
    QVERIFY(repository.revokeDevice(QStringLiteral("b")));
    QVERIFY(repository.outgoingShares(QStringLiteral("b")).isEmpty());
}

void RepositoryTest::importedMediaDeduplicatesExistingBytes()
{
    DeviceRepository repository(QStringLiteral(":memory:"));
    QVERIFY(repository.isOpen());
    QVERIFY(repository.addDevice({QStringLiteral("phone"), QStringLiteral("Phone"),
        QStringLiteral("android"), QStringLiteral("pin"), {}}));
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QByteArray bytes("selected media bytes");
    const QString hash = QString::fromLatin1(QCryptographicHash::hash(bytes,
        QCryptographicHash::Sha256).toHex());
    const QString path = directory.filePath(QStringLiteral("photo.jpg"));
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    QCOMPARE(file.write(bytes), bytes.size());
    file.close();
    QVERIFY(!repository.hasImportedHash(hash));
    QVERIFY(repository.recordImport({QStringLiteral("phone"),
        QStringLiteral("asset-1"), hash, path, {}}));
    QVERIFY(repository.hasImportedHash(hash));
    QCOMPARE(repository.imports().size(), 1);
    QCOMPARE(repository.imports().first().sha256, hash);
    QVERIFY(QFile::remove(path));
    QVERIFY(!repository.hasImportedHash(hash));
}

QTEST_MAIN(RepositoryTest)
#include "test_repository.moc"
