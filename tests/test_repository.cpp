#include "DeviceRepository.h"

#include <QCryptographicHash>
#include <QFile>
#include <QTemporaryDir>
#include <QTest>
#include <algorithm>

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
    void selectedMediaIsPagedAndRevokedWithDevice();
    void selectedMediaImportRequestsStayDeviceScoped();
    void outgoingFilesAreDeviceScoped();
    void transferInboxSettingPersistsAndResets();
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

void RepositoryTest::selectedMediaIsPagedAndRevokedWithDevice()
{
    DeviceRepository repository(QStringLiteral(":memory:"));
    QVERIFY(repository.isOpen());
    QVERIFY(repository.addDevice({QStringLiteral("a"), QStringLiteral("Phone A"),
        QStringLiteral("android"), QStringLiteral("pin-a"), {}}));
    QVERIFY(repository.addDevice({QStringLiteral("b"), QStringLiteral("Phone B"),
        QStringLiteral("android"), QStringLiteral("pin-b"), {}}));
    const SelectedMedia image{QStringLiteral("a"), QStringLiteral("asset-1"),
        QStringLiteral("image.jpg"), QStringLiteral("image/jpeg"), 42,
        QStringLiteral("2026-10-25"), QByteArray("jpeg"), {}};
    QVERIFY(repository.upsertSelectedMedia(image));
    QCOMPARE(repository.selectedMediaCount(QStringLiteral("a")), 1);
    QVERIFY(repository.hasSelectedMedia(QStringLiteral("a"), image.assetId));
    QVERIFY(!repository.hasSelectedMedia(QStringLiteral("b"), image.assetId));
    QVERIFY(repository.upsertSelectedMedia(image));
    QCOMPARE(repository.selectedMediaCount(QStringLiteral("a")), 1);
    SelectedMedia other = image;
    other.deviceId = QStringLiteral("b");
    QVERIFY(repository.upsertSelectedMedia(other));
    QCOMPARE(repository.selectedMedia(0, 1).size(), 1);
    QCOMPARE(repository.selectedMedia(1, 1).size(), 1);
    QVERIFY(repository.selectedMedia(2, 1).isEmpty());
    QVERIFY(repository.revokeDevice(QStringLiteral("a")));
    QVERIFY(!repository.hasSelectedMedia(QStringLiteral("a"), image.assetId));
    QCOMPARE(repository.selectedMediaCount(QStringLiteral("b")), 1);
    QVERIFY(repository.clearSelectedMedia(QStringLiteral("b")));
    QCOMPARE(repository.selectedMediaCount(QStringLiteral("b")), 0);
    QVERIFY(repository.upsertSelectedMedia(other));
    QVERIFY(repository.clearAllSelectedMedia());
    QVERIFY(repository.selectedMedia(0, 1).isEmpty());
}

void RepositoryTest::selectedMediaImportRequestsStayDeviceScoped()
{
    DeviceRepository repository(QStringLiteral(":memory:"));
    QVERIFY(repository.isOpen());
    QVERIFY(repository.addDevice({QStringLiteral("a"), QStringLiteral("Phone A"),
        QStringLiteral("android"), QStringLiteral("pin-a"), {}}));
    QVERIFY(repository.addDevice({QStringLiteral("b"), QStringLiteral("Phone B"),
        QStringLiteral("android"), QStringLiteral("pin-b"), {}}));
    const SelectedMedia media{QStringLiteral("a"), QStringLiteral("asset"),
        QStringLiteral("photo.jpg"), QStringLiteral("image/jpeg"), 42,
        QStringLiteral("2026-10-25"), {}, {}};
    QVERIFY(repository.upsertSelectedMedia(media));
    QVERIFY(repository.queueSelectedMediaImport(QStringLiteral("b"), media.assetId).isEmpty());
    const QString requestId = repository.queueSelectedMediaImport(QStringLiteral("a"),
        media.assetId);
    QVERIFY(!requestId.isEmpty());
    QCOMPARE(repository.queueSelectedMediaImport(QStringLiteral("a"), media.assetId),
        requestId);
    QVERIFY(repository.selectedMediaImportRequests(QStringLiteral("b")).isEmpty());
    QVERIFY(repository.isSelectedMediaImportRequested(QStringLiteral("a"),
        requestId, media.assetId));
    QVERIFY(!repository.isSelectedMediaImportRequested(QStringLiteral("b"),
        requestId, media.assetId));
    QVERIFY(!repository.updateSelectedMediaImport(QStringLiteral("b"), requestId,
        QStringLiteral("completed")));
    QVERIFY(repository.updateSelectedMediaImport(QStringLiteral("a"), requestId,
        QStringLiteral("processing")));
    QVERIFY(!repository.failQueuedSelectedMediaImport(QStringLiteral("a"), requestId,
        QStringLiteral("PERMISSION_DENIED")));
    QVERIFY(!repository.failQueuedSelectedMediaImport(QStringLiteral("b"), requestId,
        QStringLiteral("PERMISSION_DENIED")));
    QCOMPARE(repository.selectedMediaImportState(QStringLiteral("a"), media.assetId),
        QStringLiteral("processing"));
    QVERIFY(repository.updateSelectedMediaImport(QStringLiteral("a"), requestId,
        QStringLiteral("completed")));
    QVERIFY(repository.selectedMediaImportRequests(QStringLiteral("a")).isEmpty());
    QVERIFY(repository.clearSelectedMedia(QStringLiteral("a")));
    QVERIFY(repository.selectedMediaImportState(QStringLiteral("a"), media.assetId).isEmpty());
}

void RepositoryTest::outgoingFilesAreDeviceScoped()
{
    DeviceRepository repository(QStringLiteral(":memory:"));
    QVERIFY(repository.isOpen());
    QVERIFY(repository.addDevice({QStringLiteral("a"), QStringLiteral("Phone A"),
        QStringLiteral("android"), QStringLiteral("pin-a"), {}}));
    QVERIFY(repository.addDevice({QStringLiteral("b"), QStringLiteral("Phone B"),
        QStringLiteral("android"), QStringLiteral("pin-b"), {}}));
    const OutgoingFile file{QStringLiteral("file-1"), QStringLiteral("a"),
        QStringLiteral("/tmp/sample.txt"), QStringLiteral("sample.txt"), 8,
        QString(64, QLatin1Char('a')), 1234, {}};
    QVERIFY(repository.queueOutgoingFile(file));
    QCOMPARE(repository.transfers().first().state, QStringLiteral("queued"));
    QCOMPARE(repository.transfers().first().direction, QStringLiteral("outgoing"));
    QCOMPARE(repository.outgoingFiles(QStringLiteral("a")).size(), 1);
    QVERIFY(repository.outgoingFiles(QStringLiteral("b")).isEmpty());
    QVERIFY(!repository.outgoingFile(QStringLiteral("b"), file.id).has_value());
    QVERIFY(!repository.removeOutgoingFile(QStringLiteral("b"), file.id));
    QVERIFY(repository.outgoingFile(QStringLiteral("a"), file.id).has_value());
    QVERIFY(repository.removeOutgoingFile(QStringLiteral("a"), file.id));
    QCOMPARE(repository.transfers().first().state, QStringLiteral("completed"));
    QCOMPARE(repository.transfers().first().confirmedBytes, file.size);
    OutgoingFile canceled = file;
    canceled.id = QStringLiteral("file-2");
    QVERIFY(repository.queueOutgoingFile(canceled));
    QVERIFY(repository.removeOutgoingFile(QStringLiteral("a"), canceled.id,
        QStringLiteral("declined")));
    const auto history = repository.transfers();
    QVERIFY(std::any_of(history.begin(), history.end(), [&canceled](const TransferRecord &record) {
        return record.id == canceled.id && record.state == QLatin1String("declined");
    }));
    QVERIFY(repository.revokeDevice(QStringLiteral("a")));
    QVERIFY(repository.outgoingFiles(QStringLiteral("a")).isEmpty());
    QVERIFY(repository.transfers().isEmpty());
}

void RepositoryTest::transferInboxSettingPersistsAndResets()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString database = directory.filePath(QStringLiteral("linkdeck.sqlite"));
    const QString inbox = directory.filePath(QStringLiteral("received"));
    {
        DeviceRepository repository(database);
        QVERIFY2(repository.isOpen(), qPrintable(repository.error()));
        QVERIFY(repository.transferInboxOverride().isEmpty());
        QVERIFY(repository.setTransferInboxOverride(inbox));
        QCOMPARE(repository.transferInboxOverride(), inbox);
    }
    {
        DeviceRepository repository(database);
        QVERIFY2(repository.isOpen(), qPrintable(repository.error()));
        QCOMPARE(repository.transferInboxOverride(), inbox);
        QVERIFY(repository.setTransferInboxOverride({}));
        QVERIFY(repository.transferInboxOverride().isEmpty());
    }
}

QTEST_MAIN(RepositoryTest)
#include "test_repository.moc"
