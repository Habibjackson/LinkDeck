#include "ServiceClient.h"
#include <QDBusConnection>
#include <QDir>
#include <QFile>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>
#include <QDBusContext>
#include <QDBusMessage>
#include <QProcess>
#include <QApplication>
#include <QDesktopServices>
#include <QUrl>
using namespace linkdeck;

class CachedPhoneService : public QObject, protected QDBusContext {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.linkdeck.Service1")
public:
    bool populated = true;
    QString photoPath;
    QString photoState;
    QString syncVersion;
    int photoRequests = 0;
    int syncRequests = 0;
    bool rejectPhotoRequest = false;
    int contactCount = 1;
    int contactVersion = 0;
    int contactPageRequests = 0;

public slots:
    QVariantMap Status() { return {{"state", "ready"}, {"deviceCount", populated ? 1 : 0}}; }
    QVariantList Devices() { return populated ? QVariantList{QVariantMap{{"id", "phone"}, {"name", "Test phone"},
        {"online", true}, {"lastSeen", "2026-11-11T08:00:00Z"}, {"phoneState", QVariantMap{{"battery", 80}, {"controlsReady", true}, {"syncVersion", syncVersion}}}}} : QVariantList{}; }
    QVariantList PhoneContactsPage(int offset, int limit, const QString &search) {
        ++contactPageRequests;
        QVariantList result;
        if (!populated) return result;
        for (int i = 0; i < contactCount; ++i) {
            const QString name = QStringLiteral("Contact %1 v%2").arg(i).arg(contactVersion);
            if (name.contains(search, Qt::CaseInsensitive))
                result.append(QVariantMap{{"id", QString::number(i)}, {"deviceId", "phone"}, {"name", name}});
        }
        return result.mid(offset, limit);
    }
    QVariantList DialerContacts(const QString &number) {
        setDelayedReply(true);
        const auto request = message();
        const auto bus = connection();
        QTimer::singleShot(number == "123" ? 600 : number == "456" ? 400 : 30, this, [request, bus, number]() {
            const QVariantList matches{QVariantMap{{"name", number}, {"matchedNumber", number}}};
            bus.send(request.createReply(QVariantList{QVariant::fromValue(matches)}));
        });
        return {};
    }
    QVariantList RecentPhoneCalls() { return populated ? QVariantList{QVariantMap{{"id", "call"}, {"deviceId", "phone"}}} : QVariantList{}; }
    QVariantList SelectedMediaPage(int, int) { return populated ? QVariantList{QVariantMap{{"assetId", "photo"}, {"deviceId", "phone"}}} : QVariantList{}; }
    QVariantList Notifications() { return {}; }
    QVariantList SharedItems() { return {}; }
    QVariantList OutgoingShares() { return {}; }
    QVariantList OutgoingFiles() { return {}; }
    QVariantMap PhotoFile(const QString &, const QString &) { return {{"path", photoPath}, {"state", photoState}}; }
    QString QueueSelectedMediaImport(const QString &, const QString &) { ++photoRequests; photoState = "queued"; return rejectPhotoRequest ? QString() : QStringLiteral("request"); }
    QString RequestPhoneSync(const QString &) { ++syncRequests; return {}; }
    QVariantList Photos() { return {}; }
    QVariantList Transfers() { return {}; }
    QString TransferInbox() { return {}; }
    QVariantMap PendingPairing() { return {}; }
    int NotificationRetentionDays() { return 7; }
};
class ServiceClientTest : public QObject {
    Q_OBJECT
public:
    QList<QUrl> opened;
public slots:
    void openTestUrl(const QUrl &url) { opened.append(url); }
private slots:
    void refreshingKeepsLoadedContactPagesUntilReplacementIsReady() {
        QTemporaryDir directory;
        qputenv("XDG_DATA_HOME", directory.path().toUtf8());
        auto bus = QDBusConnection::sessionBus();
        CachedPhoneService service;
        service.contactCount = 257;
        QVERIFY(bus.registerObject("/org/linkdeck/Service1", &service, QDBusConnection::ExportAllSlots));
        QVERIFY(bus.registerService("org.linkdeck.Service1"));
        {
            ServiceClient client;
            QTRY_COMPARE(client.phoneContacts().size(), 100);
            client.loadMorePhoneContacts();
            QTRY_COMPARE(client.phoneContacts().size(), 200);
            client.loadMorePhoneContacts();
            QTRY_COMPARE(client.phoneContacts().size(), 257);
            QList<int> observedCounts;
            connect(&client, &ServiceClient::phonePeopleChanged, this, [&] {
                observedCounts.append(client.phoneContacts().size());
            });
            service.contactVersion = 1;
            client.refreshPhonePeople();
            QTRY_VERIFY(client.phoneContacts().last().toMap().value("name").toString().endsWith("v1"));
            QCOMPARE(client.phoneContacts().size(), 257);
            QVERIFY(!observedCounts.contains(100));
            QVERIFY(!observedCounts.contains(200));
            client.searchPhoneContacts("Contact 256 ");
            QTRY_COMPARE(client.phoneContacts().size(), 1);
            QCOMPARE(client.phoneContacts().first().toMap().value("id").toString(), "256");
        }
        bus.unregisterService("org.linkdeck.Service1");
        bus.unregisterObject("/org/linkdeck/Service1");
    }
    void photoOpeningWaitsForOriginalAndHonorsCancellation() {
        QTemporaryDir directory;
        qputenv("XDG_DATA_HOME", directory.path().toUtf8());
        auto bus = QDBusConnection::sessionBus(); CachedPhoneService service;
        QVERIFY(bus.registerObject("/org/linkdeck/Service1", &service, QDBusConnection::ExportAllSlots));
        QVERIFY(bus.registerService("org.linkdeck.Service1"));
        QDesktopServices::setUrlHandler("file", this, "openTestUrl");
        {
            ServiceClient client;
            QTRY_VERIFY(client.available()); QTRY_COMPARE(client.deviceCount(), 1);
            client.openPhonePhoto("phone", "asset");
            QTRY_COMPARE(service.photoRequests, 1);
            QVERIFY(client.photoOpening()); QVERIFY(opened.isEmpty());
            service.photoPath = directory.filePath("original photo.png"); service.photoState = "completed";
            QTRY_COMPARE(opened.size(), 1);
            QCOMPARE(opened.first(), QUrl::fromLocalFile(service.photoPath));
            QVERIFY(!client.photoOpening());
            client.openPhonePhoto("phone", "cached"); client.cancelPhotoOpen();
            QTest::qWait(100); QCOMPARE(opened.size(), 1);
            service.photoPath.clear(); service.photoState.clear(); service.rejectPhotoRequest = true;
            client.openPhonePhoto("phone", "missing");
            QTRY_VERIFY(!client.photoOpening());
            QVERIFY(client.photoImportStatus().contains("Could not request"));
            client.syncPhone("phone"); QTRY_COMPARE(service.syncRequests, 1);
            service.syncVersion = "fresh-sync"; client.refresh();
            QTRY_COMPARE(client.syncStatus(), QStringLiteral("Up to date"));
        }
        QDesktopServices::unsetUrlHandler("file");
        bus.unregisterService("org.linkdeck.Service1"); bus.unregisterObject("/org/linkdeck/Service1");
    }
    void ignoresDialerRepliesAfterTypingOrClearing() {
        QTemporaryDir directory;
        qputenv("XDG_DATA_HOME", directory.path().toUtf8());
        QCoreApplication::setOrganizationName("LinkDeckTest");
        QCoreApplication::setApplicationName("Dialer");
        QProcess server;
        server.start(QCoreApplication::applicationFilePath(), {QStringLiteral("--dialer-service")});
        QVERIFY(server.waitForStarted());
        QTRY_VERIFY(server.bytesAvailable() > 0);
        QCOMPARE(server.readLine().trimmed(), QByteArray("ready"));
        {
            ServiceClient client;
            QTRY_VERIFY(client.available());
            QTRY_COMPARE(client.phoneContacts().size(), 1);
            client.findDialerContacts("123");
            QTest::qWait(250);
            client.findDialerContacts("987");
            QTRY_COMPARE(client.dialerMatches().size(), 1);
            QCOMPARE(client.dialerMatches().first().toMap().value("name").toString(), QStringLiteral("987"));
            QTest::qWait(650);
            QCOMPARE(client.dialerMatches().first().toMap().value("name").toString(), QStringLiteral("987"));
            client.findDialerContacts("456");
            QTest::qWait(250);
            client.findDialerContacts("");
            QTest::qWait(450);
            QVERIFY(client.dialerMatches().isEmpty());
            QVERIFY(client.dialerQuery().isEmpty());
        }
        server.terminate();
        QVERIFY(server.waitForFinished());
    }
    void keepsLastDataAcrossServiceLossAndRestart() {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        qputenv("XDG_DATA_HOME", directory.path().toUtf8());
        QCoreApplication::setOrganizationName("LinkDeckTest");
        QCoreApplication::setApplicationName("CachedPhone");
        auto bus = QDBusConnection::sessionBus();
        CachedPhoneService service;
        QVERIFY(bus.registerObject("/org/linkdeck/Service1", &service, QDBusConnection::ExportAllSlots));
        QVERIFY(bus.registerService("org.linkdeck.Service1"));
        {
            ServiceClient client;
            QTRY_VERIFY(client.available());
            QTRY_COMPARE(client.phoneContacts().size(), 1);
            QTRY_COMPARE(client.selectedMedia().size(), 1);
            QTRY_COMPARE(client.recentPhoneCalls().size(), 1);
            QTRY_COMPARE(client.deviceCount(), 1);
            QCOMPARE(client.deviceInfo().first().toMap().value("phoneState").toMap().value("battery").toInt(), 80);
            QVERIFY(bus.unregisterService("org.linkdeck.Service1"));
            QTRY_VERIFY(!client.available());
            QCOMPARE(client.deviceCount(), 1);
            QCOMPARE(client.phoneContacts().size(), 1);
            QCOMPARE(client.selectedMedia().size(), 1);
            QVERIFY(!client.deviceInfo().first().toMap().value("online").toBool());
            QVERIFY(!client.deviceInfo().first().toMap().value("phoneState").toMap().value("controlsReady").toBool());
            client.refreshPhonePeople(); client.refreshSelectedMedia();
            QCOMPARE(client.phoneContacts().size(), 1);
            QCOMPARE(client.selectedMedia().size(), 1);
        }
        {
            ServiceClient client;
            QCOMPARE(client.deviceCount(), 1);
            QCOMPARE(client.phoneContacts().size(), 1);
            QCOMPARE(client.selectedMedia().size(), 1);
            QVERIFY(!client.available());
            service.populated = false;
            QVERIFY(bus.registerService("org.linkdeck.Service1"));
            QTRY_VERIFY(client.available());
            QTRY_COMPARE(client.deviceCount(), 0);
            QTRY_COMPARE(client.phoneContacts().size(), 0);
            QTRY_COMPARE(client.selectedMedia().size(), 0);
            QVERIFY(bus.unregisterService("org.linkdeck.Service1"));
            QTRY_VERIFY(!client.available());
        }
        ServiceClient empty;
        QCOMPARE(empty.deviceCount(), 0);
        QVERIFY(empty.phoneContacts().isEmpty());
        QVERIFY(empty.selectedMedia().isEmpty());
        bus.unregisterObject("/org/linkdeck/Service1");
    }
    void heartbeatDoesNotRecreateDeviceRows() {
        DeviceListModel model;
        model.replace({QVariantMap{{"id", "phone"}, {"online", false}}});
        QSignalSpy resets(&model, &QAbstractItemModel::modelReset);
        QSignalSpy changes(&model, &QAbstractItemModel::dataChanged);
        model.replace({QVariantMap{{"id", "phone"}, {"online", true}}});
        QCOMPARE(resets.size(), 0);
        QCOMPARE(changes.size(), 1);
        QVERIFY(model.data(model.index(0), DeviceListModel::OnlineRole).toBool());
    }
};
int main(int argc, char **argv) {
    QApplication app(argc, argv);
    if (app.arguments().contains(QStringLiteral("--dialer-service"))) {
        CachedPhoneService service;
        auto bus = QDBusConnection::sessionBus();
        if (!bus.registerObject("/org/linkdeck/Service1", &service, QDBusConnection::ExportAllSlots)
            || !bus.registerService("org.linkdeck.Service1")) return 1;
        fputs("ready\n", stdout); fflush(stdout);
        return app.exec();
    }
    ServiceClientTest test;
    return QTest::qExec(&test, argc, argv);
}
#include "test_service_client.moc"
