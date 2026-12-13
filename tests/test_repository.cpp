#include "DeviceRepository.h"
#include "DeviceSchema.h"

#include <QCryptographicHash>
#include <QFile>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QTest>
#include <algorithm>

using namespace linkdeck;

class RepositoryTest : public QObject {
    Q_OBJECT

private slots:
    void addsAndRevokesDevice();
    void phoneStatePersistsWithoutClaimingPresence();
    void notificationIconsPersistAndMigrate();
    void notificationDismissalSurvivesSnapshots();
    void rejectsDuplicateIdentity();
    void notificationSnapshotsAndRemovalAreIdempotent();
    void transferReceiptsBlockCompletedReplay();
    void outgoingSharesAreDeviceScoped();
    void importedMediaDeduplicatesExistingBytes();
    void selectedMediaIsPagedAndRevokedWithDevice();
    void selectedMediaImportRequestsStayDeviceScoped();
    void mediaSnapshotKeepsCurrentAssetsAndPrunesMissingOnCompletion();
    void migratesLegacyMediaCatalogForSnapshots();
    void schemaMigrationsAreVersionedAndRepeatable();
    void contactsAndRecentCallsAreScopedAndReplaceable();
    void dialerFindsFormattedNumbersBeyondTheFirstPage();
    void outgoingFilesAreDeviceScoped();
    void transferInboxSettingPersistsAndResets();
};

void RepositoryTest::phoneStatePersistsWithoutClaimingPresence()
{
    QTemporaryDir directory;
    const QString path = directory.filePath(QStringLiteral("phone.sqlite"));
    const QVariantMap state{{QStringLiteral("battery"), 62}, {QStringLiteral("sound"), QStringLiteral("vibrate")}};
    {
        DeviceRepository repository(path);
        QVERIFY(repository.addDevice({QStringLiteral("phone"), QStringLiteral("Phone"), QStringLiteral("android"), QStringLiteral("pin"), {}}));
        QVERIFY(repository.savePhoneStatus(QStringLiteral("phone"), state));
        QVERIFY(repository.updateLastSeen(QStringLiteral("phone")));
        QVERIFY(!repository.savePhoneStatus(QStringLiteral("unknown"), state));
    }
    DeviceRepository repository(path);
    QCOMPARE(repository.phoneStatus(QStringLiteral("phone")), state);
    QVERIFY(!repository.devices().first().lastSeen.isEmpty());
    QVERIFY(repository.revokeDevice(QStringLiteral("phone")));
    QVERIFY(repository.phoneStatus(QStringLiteral("phone")).isEmpty());
}

void RepositoryTest::notificationIconsPersistAndMigrate()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString path = directory.filePath(QStringLiteral("legacy.sqlite"));
    {
        auto db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), QStringLiteral("legacy-notifications"));
        db.setDatabaseName(path);
        QVERIFY(db.open());
        QSqlQuery query(db);
        QVERIFY(query.exec(QStringLiteral("CREATE TABLE notifications (device_id TEXT, source_key TEXT, "
            "app TEXT, title TEXT, body TEXT, posted_at TEXT, removed_at TEXT, PRIMARY KEY(device_id, source_key))")));
    }
    QSqlDatabase::removeDatabase(QStringLiteral("legacy-notifications"));
    PhoneNotification alert{QStringLiteral("phone"), QStringLiteral("key"), QStringLiteral("org.test.app"),
        QStringLiteral("App"), QStringLiteral("Title"), QStringLiteral("Body"),
        QStringLiteral("2026-11-01T00:00:00Z"), {}, QByteArray("bounded-icon")};
    {
        DeviceRepository repository(path);
        QVERIFY(repository.isOpen());
        QVERIFY(repository.addDevice({QStringLiteral("phone"), QStringLiteral("Phone"),
            QStringLiteral("android"), QStringLiteral("pin"), {}}));
        QCOMPARE(repository.upsertNotification(alert), NotificationWriteResult::Changed);
        QCOMPARE(repository.upsertNotification(alert), NotificationWriteResult::Unchanged);
    }
    DeviceRepository repository(path);
    QVERIFY(repository.isOpen());
    QCOMPARE(repository.notifications().first().appIconPng, alert.appIconPng);
    alert.appIconPng = QByteArray(16385, 'x');
    QCOMPARE(repository.upsertNotification(alert), NotificationWriteResult::Error);
    QCOMPARE(repository.notifications().first().appIconPng, QByteArray("bounded-icon"));
}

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

void RepositoryTest::notificationDismissalSurvivesSnapshots()
{
    QTemporaryDir directory;
    const QString path = directory.filePath(QStringLiteral("notifications.sqlite"));
    PhoneNotification alert{QStringLiteral("phone"), QStringLiteral("same-key"), QStringLiteral("org.test.app"),
        QStringLiteral("App"), QStringLiteral("Title"), QStringLiteral("Body"),
        QStringLiteral("2026-11-01T01:00:00Z"), {}};
    {
        DeviceRepository repository(path);
        QVERIFY(repository.isOpen());
        QVERIFY(repository.addDevice({QStringLiteral("phone"), QStringLiteral("Phone"),
            QStringLiteral("android"), QStringLiteral("pin"), {}}));
        QVERIFY(repository.addDevice({QStringLiteral("other"), QStringLiteral("Other phone"),
            QStringLiteral("android"), QStringLiteral("other-pin"), {}}));
        QCOMPARE(repository.upsertNotification(alert), NotificationWriteResult::Changed);
        auto other = alert; other.deviceId = QStringLiteral("other");
        QCOMPARE(repository.upsertNotification(other), NotificationWriteResult::Changed);
        QVERIFY(!repository.dismissNotification(QStringLiteral("missing"), alert.sourceKey));
        QVERIFY(repository.dismissNotification(alert.deviceId, alert.sourceKey));
        QCOMPARE(repository.notifications().size(), 1);
        QCOMPARE(repository.notifications().first().deviceId, QStringLiteral("other"));
    }
    DeviceRepository repository(path);
    QCOMPARE(repository.upsertNotification(alert), NotificationWriteResult::Unchanged);
    alert.body = QStringLiteral("Updated details");
    QCOMPARE(repository.upsertNotification(alert), NotificationWriteResult::Unchanged);
    QVERIFY(repository.removeNotificationsExcept(alert.deviceId, {}));
    QCOMPARE(repository.upsertNotification(alert), NotificationWriteResult::Unchanged);
    QCOMPARE(repository.notifications().size(), 1);
    alert.postedAt = QStringLiteral("2026-11-01T02:00:00Z");
    QCOMPARE(repository.upsertNotification(alert), NotificationWriteResult::Changed);
    QCOMPARE(repository.notifications().size(), 2);
    QCOMPARE(repository.notifications().first().body, alert.body);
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

void RepositoryTest::mediaSnapshotKeepsCurrentAssetsAndPrunesMissingOnCompletion()
{
    DeviceRepository repository(QStringLiteral(":memory:"));
    QVERIFY(repository.isOpen());
    QVERIFY(repository.addDevice({QStringLiteral("a"), QStringLiteral("Phone A"),
        QStringLiteral("android"), QStringLiteral("pin-a"), {}}));
    QVERIFY(repository.addDevice({QStringLiteral("b"), QStringLiteral("Phone B"),
        QStringLiteral("android"), QStringLiteral("pin-b"), {}}));
    SelectedMedia media{QStringLiteral("a"), QStringLiteral("one"),
        QStringLiteral("one.jpg"), QStringLiteral("image/jpeg"), 10, {}, {}, {}};
    QVERIFY(repository.upsertSelectedMedia(media, QStringLiteral("first")));
    media.assetId = QStringLiteral("two");
    QVERIFY(repository.upsertSelectedMedia(media, QStringLiteral("first")));
    QVERIFY(repository.finishSelectedMediaSnapshot(QStringLiteral("a"),
        QStringLiteral("first")));
    QVERIFY(repository.upsertSelectedMedia(media, QStringLiteral("second")));
    QVERIFY(repository.hasSelectedMedia(QStringLiteral("a"), QStringLiteral("one")));
    QVERIFY(repository.finishSelectedMediaSnapshot(QStringLiteral("a"),
        QStringLiteral("second")));
    QVERIFY(!repository.hasSelectedMedia(QStringLiteral("a"), QStringLiteral("one")));
    QVERIFY(repository.hasSelectedMedia(QStringLiteral("a"), QStringLiteral("two")));
}

void RepositoryTest::migratesLegacyMediaCatalogForSnapshots()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString path = directory.filePath(QStringLiteral("legacy.sqlite"));
    const QString connection = QStringLiteral("legacy-media-test");
    {
        QSqlDatabase database = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"),
            connection);
        database.setDatabaseName(path);
        QVERIFY(database.open());
        QSqlQuery query(database);
        QVERIFY(query.exec(QStringLiteral("CREATE TABLE selected_media ("
            "device_id TEXT NOT NULL, asset_id TEXT NOT NULL, "
            "file_name TEXT NOT NULL, mime TEXT NOT NULL, size INTEGER NOT NULL, "
            "capture_date TEXT, thumbnail_jpeg BLOB NOT NULL, "
            "updated_at TEXT NOT NULL, PRIMARY KEY(device_id, asset_id))")));
        database.close();
    }
    QSqlDatabase::removeDatabase(connection);
    DeviceRepository repository(path);
    QVERIFY2(repository.isOpen(), qPrintable(repository.error()));
    QVERIFY(repository.addDevice({QStringLiteral("a"), QStringLiteral("Phone"),
        QStringLiteral("android"), QStringLiteral("pin"), {}}));
    QVERIFY(repository.upsertSelectedMedia({QStringLiteral("a"), QStringLiteral("1"),
        QStringLiteral("one.jpg"), QStringLiteral("image/jpeg"), 1, {}, {}, {}},
        QStringLiteral("snapshot")));
    QVERIFY(repository.finishSelectedMediaSnapshot(QStringLiteral("a"),
        QStringLiteral("snapshot")));
    QCOMPARE(repository.selectedMediaCount(QStringLiteral("a")), 1);
}

void RepositoryTest::schemaMigrationsAreVersionedAndRepeatable()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString path = directory.filePath(QStringLiteral("legacy.sqlite"));
    const QString connection = QStringLiteral("schema-version-test");
    const auto columns = [&connection](const QString &table) {
        QStringList names;
        QSqlQuery query(QSqlDatabase::database(connection));
        if (query.exec(QStringLiteral("PRAGMA table_info(%1)").arg(table))) {
            while (query.next())
                names.append(query.value(1).toString());
        }
        return names;
    };
    {
        // A database from before numbered migrations: version 1, old columns.
        QSqlDatabase database = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), connection);
        database.setDatabaseName(path);
        QVERIFY(database.open());
        QSqlQuery query(database);
        QVERIFY(query.exec(QStringLiteral("CREATE TABLE schema_version (version INTEGER NOT NULL)")));
        QVERIFY(query.exec(QStringLiteral("INSERT INTO schema_version(version) VALUES (1)")));
        QVERIFY(query.exec(QStringLiteral("CREATE TABLE notifications (device_id TEXT, source_key TEXT, "
            "app TEXT, title TEXT, body TEXT, posted_at TEXT, removed_at TEXT, PRIMARY KEY(device_id, source_key))")));
        QVERIFY(query.exec(QStringLiteral("CREATE TABLE phone_contacts (device_id TEXT NOT NULL, "
            "contact_id TEXT NOT NULL, name TEXT NOT NULL, numbers_json TEXT NOT NULL, "
            "sync_id TEXT NOT NULL, PRIMARY KEY(device_id, contact_id))")));
        database.close();
    }
    // Opening twice proves that a completed upgrade is not applied again.
    for (int pass = 0; pass < 2; ++pass) {
        DeviceRepository repository(path);
        QVERIFY2(repository.isOpen(), qPrintable(repository.error()));
    }
    {
        QSqlDatabase database = QSqlDatabase::database(connection);
        QVERIFY(database.open());
        QSqlQuery query(database);
        QVERIFY(query.exec(QStringLiteral("SELECT COUNT(*), MAX(version) FROM schema_version")));
        QVERIFY(query.next());
        QCOMPARE(query.value(0).toInt(), 1);
        QCOMPARE(query.value(1).toInt(), DeviceSchema::currentVersion());
        query.finish();
        for (const QString &name : {QStringLiteral("actions_json"), QStringLiteral("package_name"),
                QStringLiteral("app_icon_png"), QStringLiteral("dismissed_at")})
            QVERIFY2(columns(QStringLiteral("notifications")).contains(name), qPrintable(name));
        QVERIFY(columns(QStringLiteral("phone_contacts")).contains(QStringLiteral("photo_png")));
        QVERIFY(columns(QStringLiteral("recent_phone_calls")).contains(QStringLiteral("at_ms")));
        // A database from a newer release must be refused, not modified.
        QVERIFY(query.exec(QStringLiteral("UPDATE schema_version SET version = %1")
            .arg(DeviceSchema::currentVersion() + 1)));
        database.close();
    }
    QSqlDatabase::removeDatabase(connection);
    DeviceRepository newer(path);
    QVERIFY(!newer.isOpen());
    QVERIFY2(newer.error().contains(QStringLiteral("newer")), qPrintable(newer.error()));
}

void RepositoryTest::dialerFindsFormattedNumbersBeyondTheFirstPage()
{
    DeviceRepository repository(QStringLiteral(":memory:"));
    QVERIFY(repository.addDevice({QStringLiteral("a"), QStringLiteral("Phone"), QStringLiteral("android"), QStringLiteral("pin"), {}}));
    QList<PhoneContact> contacts;
    for (int i = 0; i < 120; ++i)
        contacts.append({QStringLiteral("a"), QString::number(i), QStringLiteral("A %1").arg(i), {QStringLiteral("999%1").arg(i)}, {}});
    contacts.append({QStringLiteral("a"), QStringLiteral("500"), QStringLiteral("Zoe"),
        {QStringLiteral("+91 (98765) 43210"), QStringLiteral("919876543210"), QStringLiteral("123-987")}, QByteArray("photo")});
    QVERIFY(repository.upsertPhoneContacts(QStringLiteral("a"), QStringLiteral("s1"), contacts));
    const auto partial = repository.dialerContacts(QStringLiteral("98765"));
    QCOMPARE(partial.size(), 1);
    QCOMPARE(partial.first().toMap().value(QStringLiteral("name")).toString(), QStringLiteral("Zoe"));
    QVERIFY(!partial.first().toMap().value(QStringLiteral("exactMatch")).toBool());
    const auto exact = repository.dialerContacts(QStringLiteral("+91 9876543210"));
    QCOMPARE(exact.size(), 1);
    QVERIFY(exact.first().toMap().value(QStringLiteral("exactMatch")).toBool());
    QCOMPARE(exact.first().toMap().value(QStringLiteral("photoUrl")).toString(), QStringLiteral("data:image/png;base64,cGhvdG8="));
    QVERIFY(repository.dialerContacts(QStringLiteral("*123#")).isEmpty());
    QVERIFY(repository.dialerContacts(QStringLiteral("9")).isEmpty());
    QVERIFY(repository.dialerContacts(QStringLiteral("999")).size() <= 5);
    QVERIFY(repository.upsertPhoneContacts(QStringLiteral("a"), QStringLiteral("s1"), {
        {QStringLiteral("a"), QStringLiteral("501"), QStringLiteral("Shared number"), {QStringLiteral("+919876543210")}, {}}}));
    QCOMPARE(repository.dialerContacts(QStringLiteral("919876543210")).size(), 2);
    QVERIFY(repository.clearPhoneContacts(QStringLiteral("a")));
    QVERIFY(repository.dialerContacts(QStringLiteral("98765")).isEmpty());
}

void RepositoryTest::contactsAndRecentCallsAreScopedAndReplaceable()
{
    DeviceRepository repository(QStringLiteral(":memory:"));
    QVERIFY(repository.isOpen());
    QVERIFY(repository.addDevice({QStringLiteral("a"), QStringLiteral("Phone A"),
        QStringLiteral("android"), QStringLiteral("pin-a"), {}}));
    QVERIFY(repository.addDevice({QStringLiteral("b"), QStringLiteral("Phone B"),
        QStringLiteral("android"), QStringLiteral("pin-b"), {}}));
    QVERIFY(repository.upsertPhoneContacts(QStringLiteral("a"), QStringLiteral("s1"), {
        {QStringLiteral("a"), QStringLiteral("1"), QStringLiteral("Alice"),
            {QStringLiteral("1 (2)-3")}, QByteArray("test-photo")},
        {QStringLiteral("a"), QStringLiteral("2"), QStringLiteral("Bob"), {}},
    }));
    QVERIFY(repository.finishPhoneContactsSnapshot(QStringLiteral("a"),
        QStringLiteral("s1")));
    QCOMPARE(repository.phoneContacts(0, 1).size(), 1);
    QCOMPARE(repository.phoneContacts(1, 1).size(), 1);
    QCOMPARE(repository.phoneContacts(0, 100, QStringLiteral("Alice")).first().name,
        QStringLiteral("Alice"));
    QCOMPARE(repository.phoneContactForNumber(QStringLiteral("123")).name, QStringLiteral("Alice"));
    QCOMPARE(repository.phoneContactForNumber(QStringLiteral("123")).photoPng, QByteArray("test-photo"));
    QCOMPARE(repository.phoneContacts(0, 100, QStringLiteral("Alice")).first().photoPng, QByteArray("test-photo"));
    QVERIFY(repository.phoneContactForNumber(QStringLiteral("23")).id.isEmpty());
    QVERIFY(repository.phoneContactForNumber(QStringLiteral("*123#")).id.isEmpty());
    QVERIFY(repository.upsertPhoneContacts(QStringLiteral("b"), QStringLiteral("duplicate"), {
        {QStringLiteral("b"), QStringLiteral("99"), QStringLiteral("Different person"), {QStringLiteral("123")}, {}},
    }));
    QVERIFY(repository.phoneContactForNumber(QStringLiteral("123")).id.isEmpty());
    QVERIFY(repository.upsertPhoneContacts(QStringLiteral("b"), QStringLiteral("s2"), {
        {QStringLiteral("b"), QStringLiteral("1"), QStringLiteral("Bea"), {}},
    }));
    QVERIFY(repository.finishPhoneContactsSnapshot(QStringLiteral("b"),
        QStringLiteral("s2")));
    QVERIFY(repository.upsertPhoneContacts(QStringLiteral("a"), QStringLiteral("s3"), {
        {QStringLiteral("a"), QStringLiteral("2"), QStringLiteral("Bob"), {}},
    }));
    QVERIFY(repository.finishPhoneContactsSnapshot(QStringLiteral("a"),
        QStringLiteral("s3")));
    QCOMPARE(repository.phoneContacts(0, 100).size(), 2);
    QVERIFY(repository.phoneContacts(0, 100, QStringLiteral("Alice")).isEmpty());
    QVERIFY(repository.replaceRecentPhoneCalls(QStringLiteral("a"), {
        {QStringLiteral("a"), QStringLiteral("1"), QStringLiteral("Bob"),
            QStringLiteral("123"), QStringLiteral("missed"), 42},
    }));
    QCOMPARE(repository.recentPhoneCalls().size(), 1);
    QVERIFY(repository.replaceRecentPhoneCalls(QStringLiteral("a"), {}));
    QVERIFY(repository.recentPhoneCalls().isEmpty());
    QVERIFY(repository.revokeDevice(QStringLiteral("b")));
    QCOMPARE(repository.phoneContacts(0, 100).size(), 1);
    QVERIFY(repository.clearPhoneContacts(QStringLiteral("a")));
    QVERIFY(repository.phoneContacts(0, 100).isEmpty());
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
