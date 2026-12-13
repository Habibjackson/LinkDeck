#include "Service.h"
#include <QBuffer>
#include <QDBusConnection>
#include <QFile>
#include <QImage>
#include <QSignalSpy>
#include <QTest>
#include <QTemporaryDir>
#include <QUrl>
using namespace linkdeck;
class NotificationServer final : public QObject {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.freedesktop.Notifications")
public:
    int count = 0;
    QString app, icon, title, body;
public slots:
    uint Notify(const QString &appName, uint, const QString &appIcon,
        const QString &summary, const QString &content, const QStringList &,
        const QVariantMap &, int) {
        ++count; app = appName; icon = appIcon; title = summary; body = content;
        return 1;
    }
};
class ServiceNotificationsTest final : public QObject {
    Q_OBJECT
private slots:
    void retriesOnlyBlockedConnectionsAndPreservesPairings() {
        DeviceRepository repository(QStringLiteral(":memory:"));
        QVERIFY(repository.addDevice({"phone", "Phone", "android", "pin", {}}));
        NetworkServer network(&repository);
        Service service(&repository, &network);
        QSignalSpy retries(&service, &Service::networkRetryRequested);
        QVERIFY(!service.Status().value("canRetryNetwork").toBool());
        service.RetryNetwork();
        QCOMPARE(retries.count(), 0);
        service.setNetworkState("keyring", "Locked");
        QVERIFY(service.Status().value("canRetryNetwork").toBool());
        service.RetryNetwork();
        QCOMPARE(retries.count(), 1);
        QCOMPARE(service.Status().value("state").toString(), "initializing");
        QVERIFY(!service.Status().value("canRetryNetwork").toBool());
        service.RetryNetwork();
        QCOMPARE(retries.count(), 1);
        service.setNetworkState("listener", "Port in use");
        service.RetryNetwork();
        QCOMPARE(retries.count(), 2);
        service.setNetworkState({}, "Ready");
        service.RetryNetwork();
        QCOMPARE(retries.count(), 2);
        QCOMPARE(repository.devices().size(), 1);
    }
    void statusDistinguishesNetworkIssuesAndClearsOnRecovery() {
        DeviceRepository repository(QStringLiteral(":memory:"));
        NetworkServer network(&repository);
        Service service(&repository, &network);
        QSignalSpy changed(&service, &Service::StatusChanged);
        for (const QString &issue : QStringList{"identity", "listener", "keyring"}) {
            service.setNetworkState(issue, "Blocked");
            const auto status = service.Status();
            QCOMPARE(status.value("networkIssue").toString(), issue);
            QCOMPARE(status.value("state").toString(), "keyring_blocked");
            QCOMPARE(status.value("port").toInt(), 0);
        }
        service.setNetworkState({}, "Ready");
        QVERIFY(service.Status().value("networkIssue").toString().isEmpty());
        QCOMPARE(service.Status().value("state").toString(), "ready_to_pair");
        QCOMPARE(changed.count(), 4);
    }
    void photoFileRequiresMatchingImportAndMediaContent() {
        QTemporaryDir directory;
        DeviceRepository repository(QStringLiteral(":memory:"));
        QVERIFY(repository.addDevice({"phone", "Phone", "android", "pin", {}}));
        NetworkServer network(&repository); Service service(&repository, &network);
        const auto file = directory.filePath("photo.png");
        QImage photo(320, 320, QImage::Format_RGB32); photo.fill(Qt::cyan); QVERIFY(photo.save(file));
        QVERIFY(repository.recordImport({"phone", "asset", QString(64, 'a'), file, "2026-11-12T00:00:00Z"}));
        QCOMPARE(service.PhotoFile("phone", "asset").value("path").toString(), file);
        QVERIFY(service.PhotoFile("other", "asset").value("path").toString().isEmpty());
        QVERIFY(service.PhotoFile("phone", "missing").value("path").toString().isEmpty());
        QFile replaced(file); QVERIFY(replaced.open(QIODevice::WriteOnly | QIODevice::Truncate));
        replaced.write("#!/bin/sh\necho not-an-image\n"); replaced.close();
        QVERIFY(service.PhotoFile("phone", "asset").value("path").toString().isEmpty());
        QVERIFY(QFile::remove(file));
        QVERIFY(service.PhotoFile("phone", "asset").value("path").toString().isEmpty());
    }
    void dismissesOnlyTheChosenNotification() {
        DeviceRepository repository(QStringLiteral(":memory:"));
        QVERIFY(repository.addDevice({QStringLiteral("phone"), QStringLiteral("Phone"),
            QStringLiteral("android"), QStringLiteral("pin"), {}}));
        PhoneNotification alert{QStringLiteral("phone"), QStringLiteral("key"), QStringLiteral("org.test.app"),
            QStringLiteral("App"), QStringLiteral("Title"), QStringLiteral("Body"),
            QStringLiteral("2026-11-01T00:00:00Z"), {}};
        QCOMPARE(repository.upsertNotification(alert), NotificationWriteResult::Changed);
        NetworkServer network(&repository);
        Service service(&repository, &network);
        QSignalSpy changed(&service, &Service::NotificationsChanged);
        QVERIFY(!service.DismissNotification(QStringLiteral("other"), alert.sourceKey));
        QCOMPARE(changed.size(), 0);
        QVERIFY(service.DismissNotification(alert.deviceId, alert.sourceKey));
        QCOMPARE(changed.size(), 1);
        QVERIFY(service.Notifications().isEmpty());
    }
    void dismissesOnlyUnchangedResultsInOneTransaction() {
        DeviceRepository repository(":memory:");
        QVERIFY(repository.addDevice({"phone", "Phone", "android", "pin", {}}));
        NetworkServer network(&repository);
        Service service(&repository, &network);
        QSignalSpy changed(&service, &Service::NotificationsChanged);
        PhoneNotification first{"phone", "a", "org.calendar", "Calendar", "Plan", "Body", "2026-12-01T10:00:00Z", {}};
        auto second = first;
        second.sourceKey = "b";
        second.postedAt = "2026-12-01T09:00:00Z";
        QCOMPARE(repository.upsertNotification(first), NotificationWriteResult::Changed);
        QCOMPARE(repository.upsertNotification(second), NotificationWriteResult::Changed);
        const QStringList tokens{first.dismissalToken(), second.dismissalToken()};
        QCOMPARE(service.Notifications().first().toMap().value("dismissalToken").toString(), tokens.first());
        second.body = "Changed";
        QCOMPARE(repository.upsertNotification(second), NotificationWriteResult::Changed);
        QVERIFY(!service.DismissNotifications(tokens));
        QCOMPARE(service.Notifications().size(), 2);
        QCOMPARE(changed.size(), 0);
        auto later = first;
        later.sourceKey = "c";
        QCOMPARE(repository.upsertNotification(later), NotificationWriteResult::Changed);
        QVERIFY(service.DismissNotifications({first.dismissalToken(), second.dismissalToken()}));
        QCOMPARE(changed.size(), 1);
        QCOMPARE(service.Notifications().size(), 1);
        QCOMPARE(repository.notifications().first().sourceKey, "c");
    }
    void mutedAppsSurviveRestartAndEmptyHistory() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const auto path = dir.filePath("notices.db");
        {
            DeviceRepository repository(path);
            NetworkServer network(&repository);
            Service service(&repository, &network);
            QVERIFY(!service.SetNotificationMuted("", "Chat", true));
            QVERIFY(service.SetNotificationMuted("org.chat", "Chat", true));
            QVERIFY(service.ClearNotifications());
        }
        DeviceRepository repository(path);
        NetworkServer network(&repository);
        Service service(&repository, &network);
        QCOMPARE(service.Status().value("mutedNotificationApps").toMap().value("org.chat").toString(), "Chat");
        QVERIFY(service.SetNotificationMuted("org.chat", "Chat", false));
        QVERIFY(repository.mutedNotificationApps().isEmpty());
    }
    void nativeAlertsCarryDetailsAndTheAppIcon() {
        auto bus = QDBusConnection::sessionBus();
        NotificationServer notifications;
        QVERIFY(bus.registerService(QStringLiteral("org.freedesktop.Notifications")));
        QVERIFY(bus.registerObject(QStringLiteral("/org/freedesktop/Notifications"),
            &notifications, QDBusConnection::ExportAllSlots));
        DeviceRepository repository(QStringLiteral(":memory:"));
        QVERIFY(repository.isOpen());
        NetworkServer network(&repository);
        Service service(&repository, &network);
        QImage image(64, 64, QImage::Format_ARGB32); image.fill(Qt::blue);
        QByteArray png; QBuffer buffer(&png); QVERIFY(buffer.open(QIODevice::WriteOnly));
        QVERIFY(image.save(&buffer, "PNG"));
        network.notificationArrived(QStringLiteral("Example app"), QStringLiteral("Notification title"),
            QStringLiteral("Actual details <&>"), png);
        QTRY_COMPARE(notifications.count, 1);
        QCOMPARE(notifications.app, QStringLiteral("Example app"));
        QCOMPARE(notifications.title, QStringLiteral("Notification title"));
        QCOMPARE(notifications.body, QStringLiteral("Actual details &lt;&amp;&gt;"));
        QFile icon(QUrl(notifications.icon).toLocalFile());
        QVERIFY(icon.open(QIODevice::ReadOnly)); QCOMPARE(icon.readAll(), png);
        network.notificationArrived(QStringLiteral("Example app"), {}, QStringLiteral("Body only"), {});
        QTRY_COMPARE(notifications.count, 2);
        QCOMPARE(notifications.title, QStringLiteral("Example app"));
        QCOMPARE(notifications.body, QStringLiteral("Body only"));
        QCOMPARE(notifications.icon, QStringLiteral("phone"));
        bus.unregisterObject(QStringLiteral("/org/freedesktop/Notifications"));
        bus.unregisterService(QStringLiteral("org.freedesktop.Notifications"));
    }
};
QTEST_GUILESS_MAIN(ServiceNotificationsTest)
#include "test_service_notifications.moc"
