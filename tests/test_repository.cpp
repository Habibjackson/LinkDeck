#include "DeviceRepository.h"

#include <QTest>

using namespace linkdeck;

class RepositoryTest : public QObject {
    Q_OBJECT

private slots:
    void addsAndRevokesDevice();
    void rejectsDuplicateIdentity();
    void notificationSnapshotsAndRemovalAreIdempotent();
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

QTEST_MAIN(RepositoryTest)
#include "test_repository.moc"
