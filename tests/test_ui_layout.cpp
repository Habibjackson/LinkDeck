#include "ServiceClient.h"
#include "LiveClipboard.h"
#include "TrayController.h"
#include "CommunicationController.h"
#include "PairingQr.h"
#include "SnapshotListModel.h"
#include <QApplication>
#include <QBuffer>
#include <QClipboard>
#include <QDBusConnection>
#include <QDBusObjectPath>
#include <QDir>
#include <QDragEnterEvent>
#include <QMimeData>
#include <QCryptographicHash>
#include <QImage>
#include <QPainter>
#include <QPointer>
#include <QQmlApplicationEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
using namespace linkdeck;

class LayoutServiceManager : public QObject {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.freedesktop.systemd1.Manager")
public:
    int starts = 0;
    QString unit, mode;
public slots:
    QString GetUnitFileState(const QString &) { return "disabled"; }
    QDBusObjectPath StartUnit(const QString &name, const QString &jobMode) {
        ++starts;
        unit = name;
        mode = jobMode;
        return QDBusObjectPath("/org/freedesktop/systemd1/job/1");
    }
};

class LayoutPhoneService : public QObject {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.linkdeck.Service1")
public:
    QVariantList contacts, media, notifications, calls, transfers;
    QString shareTarget, shareText;
    QVariantList queuedFiles;
    QString clipboardToken, incomingClip;
    QStringList sentClips;
    int clipPolls = 0;
    bool rejectShare = true;
    QString ringTarget, ringValue, syncTarget;
    QVariantMap mutedApps;
    QStringList dismissed;
    QStringList photoRequests;
    QString rejectedPhoto;
    QString requestedPreview;
    QString networkIssue;
    int retries = 0;
    bool recoverOnRetry = false;
    bool legacyService = false;
    bool anotherPhone = false;
    bool online = true;
    bool hasPhone = true;
    int invitations = 0;
    int cancellations = 0;
    QVariantMap pendingPhone;
    QVariantMap state{{"controlsReady", true}, {"battery", 83}, {"sound", "normal"}, {"mediaEnabled", true}};
signals:
    void StatusChanged();
public slots:
    QVariantMap ClipboardExchange(const QString &id, const QString &token,
                                   const QString &action, const QString &text) {
        if (id != "phone") return {};
        if (action == "start") clipboardToken = token;
        if (token != clipboardToken) return {};
        if (action == "stop") {
            clipboardToken.clear();
            return {};
        }
        ++clipPolls;
        if (!text.isEmpty()) sentClips.append(text);
        const auto clip = incomingClip;
        incomingClip.clear();
        return {{"active", true}, {"connected", true}, {"text", clip}};
    }
    QVariantMap Status() {
        QVariantMap status{{"state", "ready"}, {"deviceCount", hasPhone ? 1 : 0},
            {"port", networkIssue.isEmpty() ? 4321 : 0}, {"networkIssue", networkIssue}, {"mutedNotificationApps", mutedApps}};
        if (!legacyService) status.insert("canRetryNetwork", !networkIssue.isEmpty());
        return status;
    }
    void RetryNetwork() {
        ++retries;
        if (recoverOnRetry) networkIssue.clear();
    }
    QVariantList Devices() {
        if (!hasPhone) return {};
        QVariantList result{QVariantMap{{"id", "phone"}, {"name", "My Android phone"},
            {"platform", "Android"}, {"online", online}, {"phoneState", state},
            {"lastSeen", "2026-11-13T08:00:00Z"}}};
        if (anotherPhone)
            result.append(QVariantMap{{"id", "other"}, {"name", "Work & travel"},
                {"platform", "Android"}, {"online", true}, {"phoneState", state}});
        return result;
    }
    QString ControlPhone(const QString &id, const QString &action, const QString &value) {
        if (action == "ring") { ringTarget = id; ringValue = value; }
        return {};
    }
    QString RequestPhoneSync(const QString &id) { syncTarget = id; return {}; }
    QString BeginPairing(const QString &) {
        ++invitations;
        return QStringLiteral(R"({"manualCode":"000G-40R4-0M30-E209-185G-R38E","token":"test"})");
    }
    bool CancelInvitation(const QString &token) {
        if (token != "test") return false;
        ++cancellations;
        return true;
    }
    bool ApprovePairing(const QString &id) {
        if (id != "pending") return false;
        hasPhone = true;
        pendingPhone.clear();
        return true;
    }
    QVariantList PhoneContactsPage(int offset, int limit, const QString &term) {
        if (term.isEmpty()) return contacts.mid(offset, limit);
        QVariantList filtered;
        for (const auto &entry : contacts)
            if (entry.toMap().value("name").toString().contains(term, Qt::CaseInsensitive))
                filtered.append(entry);
        return filtered.mid(offset, limit);
    }
    QVariantList DialerContacts(const QString &number) { return number.isEmpty() ? QVariantList{} : QVariantList{QVariantMap{{"id", "0"}, {"deviceId", "phone"}, {"name", "Maya Chen"}, {"matchedNumber", "+15550100100"}, {"numbers", QStringList{"+15550100100"}}}}; }
    QVariantList RecentPhoneCalls() { return calls; }
    QString QueueSelectedMediaPreview(const QString &device, const QString &asset) {
        requestedPreview = device + "/" + asset;
        return "preview-request";
    }
    QString QueueSelectedMediaImport(const QString &device, const QString &asset) {
        const auto key = device + "/" + asset;
        photoRequests.append(key);
        if (key == rejectedPhoto) return {};
        for (auto &value : media) {
            auto entry = value.toMap();
            if (entry.value("deviceId") == device && entry.value("id") == asset) {
                entry.insert("importState", "queued");
                value = entry;
                return key;
            }
        }
        return {};
    }
    QVariantList SelectedMediaPage(int offset, int limit) { return media.mid(offset, limit); }
    QVariantList Notifications() { return notifications; }
    bool SetNotificationMuted(const QString &package, const QString &app, bool muted) {
        if (muted) mutedApps.insert(package, app);
        else mutedApps.remove(package);
        return true;
    }
    bool DismissNotifications(const QStringList &tokens) {
        dismissed = tokens;
        notifications.removeIf([&](const QVariant &value) {
            return tokens.contains(value.toMap().value("dismissalToken").toString());
        });
        return true;
    }
    QVariantList SharedItems() {
        return {QVariantMap{{"deviceName", "Phone"}, {"text", "<b>literal text</b>"}}};
    }
    QString QueueShare(const QString &deviceId, const QString &text) {
        shareTarget = deviceId;
        shareText = text;
        return rejectShare ? QString{} : QStringLiteral("queued");
    }
    QVariantList OutgoingShares() {
        if (rejectShare || shareText.isEmpty()) return {};
        return {QVariantMap{{"deviceName", "Phone"}, {"text", shareText}}};
    }
    bool ClearOutgoingShares() {
        shareText.clear();
        return true;
    }
    bool CancelOutgoingFile(const QString &deviceId, const QString &fileId) {
        for (int i = 0; i < queuedFiles.size(); ++i) {
            auto file = queuedFiles[i].toMap();
            if (file.value("deviceId") != deviceId || file.value("id") != fileId) continue;
            queuedFiles.removeAt(i);
            file.insert("state", "declined");
            file.insert("direction", "outgoing");
            transfers.prepend(file);
            return true;
        }
        return false;
    }
    QVariantList OutgoingFiles() { return queuedFiles; }
    QString QueueFile(const QString &phone, const QString &path, qint64 size, const QString &hash, qint64 modified) {
        const QString id = QString::number(queuedFiles.size() + 1);
        queuedFiles.append(QVariantMap{{"id", id}, {"deviceId", phone}, {"deviceName", "Work phone"},
            {"fileName", QFileInfo(path).fileName()}, {"size", size}, {"sha256", hash}, {"modified", modified}});
        return id;
    }
    QVariantList Photos() { return {}; }
    QVariantList Transfers() { return transfers; }
    QString TransferInbox() { return {}; }
    QVariantMap PendingPairing() { return pendingPhone; }
    int NotificationRetentionDays() { return 7; }
};

static QQuickItem *named(QQuickItem *item, const QString &name) {
    if (item->objectName() == name) return item;
    for (auto *child : item->childItems()) if (auto *match = named(child, name)) return match;
    return nullptr;
}
class UiLayoutTest : public QObject {
    Q_OBJECT
    LayoutPhoneService service;
    std::unique_ptr<QQmlApplicationEngine> engine;
    QQuickWindow *window = nullptr;
    ServiceClient *client = nullptr;
    QObject *theme = nullptr;
    QStringList warnings;
    QQuickItem *item(const QString &name) { return named(window->contentItem(), name); }
    QRectF rect(QQuickItem *item) { return item->mapRectToScene(item->boundingRect()); }
    void shot(const QString &name) {
        const QString path = qEnvironmentVariable("LINKDECK_UI_SCREENSHOTS");
        if (path.isEmpty()) return;
        QDir().mkpath(path); window->grabWindow().save(path + "/" + name + ".png");
    }
    void page(int page, int width = 1280, int height = 800) {
        window->setProperty("page", page); window->resize(width, height); QTest::qWait(100);
    }
private slots:
    void initTestCase() {
        QImage image(320, 320, QImage::Format_RGB32);
        QPainter painter(&image); QLinearGradient gradient(0, 0, 320, 320);
        gradient.setColorAt(0, QColor("#294672")); gradient.setColorAt(1, QColor("#9a8c68"));
        painter.fillRect(image.rect(), gradient); painter.end();
        QByteArray bytes; QBuffer buffer(&bytes); buffer.open(QIODevice::WriteOnly); image.save(&buffer, "PNG");
        const QString url = "data:image/png;base64," + QString::fromLatin1(bytes.toBase64());
        service.state.insert("wallpaperUrl", url); service.state.insert("wallpaperState", "ready");
        for (int i = 0; i < 180; ++i) {
            service.contacts.append(QVariantMap{{"id", QString::number(i)}, {"deviceId", "phone"}, {"name", i == 0 ? "Maya Chen" : QString("Contact %1 with a long display name").arg(i)}, {"numbers", QStringList{QString("+1555010%1").arg(i, 4, 10, QChar('0'))}}, {"photoUrl", url}});
            service.media.append(QVariantMap{{"id", QString::number(i)}, {"deviceId", "phone"}, {"fileName", QString("Photo %1.jpg").arg(i)}, {"size", 2000000}, {"thumbnailUrl", url}, {"captureDate", "2026-11-13"}});
        }
        for (int i = 0; i < 30; ++i)
            service.notifications.append(QVariantMap{{"sourceKey", QString::number(i)}, {"deviceId", "phone"}, {"app", "Calendar"}, {"title", QString("Meeting %1").arg(i)}, {"body", "Your next meeting starts in 10 minutes."}, {"postedAt", "2026-11-13T08:00:00Z"}});
        auto bus = QDBusConnection::sessionBus();
        QVERIFY(bus.registerObject("/org/linkdeck/Service1", &service,
            QDBusConnection::ExportAllSlots | QDBusConnection::ExportAllSignals));
        QVERIFY(bus.registerService("org.linkdeck.Service1"));
        qmlRegisterTypesAndRevisions<LiveClipboard>("LinkDeck", 1);
        qmlRegisterTypesAndRevisions<ServiceClient>("LinkDeck", 1);
        qmlRegisterTypesAndRevisions<CommunicationController>("LinkDeck", 1);
        qmlRegisterTypesAndRevisions<PairingQr>("LinkDeck", 1);
        qmlRegisterTypesAndRevisions<SnapshotListModel>("LinkDeck", 1);
        engine = std::make_unique<QQmlApplicationEngine>();
        connect(engine.get(), &QQmlEngine::warnings, this, [this](const QList<QQmlError> &errors) {
            for (const auto &error : errors) warnings.append(error.toString());
        });
        engine->loadFromModule("LinkDeck", "Main");
        QVERIFY2(!engine->rootObjects().isEmpty(), qPrintable(warnings.join('\n')));
        window = qobject_cast<QQuickWindow *>(engine->rootObjects().first()); QVERIFY(window);
        client = engine->singletonInstance<ServiceClient *>("LinkDeck", "Service"); QVERIFY(client);
        theme = engine->singletonInstance<QObject *>("LinkDeck", "Theme"); QVERIFY(theme);
        theme->setProperty("reducedMotion", true);
        QTRY_COMPARE(client->phoneContacts().size(), 100);
        QTRY_COMPARE(client->notifications().size(), 30);
        QTest::qWait(200);
    }
    void homeShowsPrioritiesAndOpensDetails() {
        QCOMPARE(window->property("page").toInt(), 0);
        page(0);
        QVERIFY(item("homePane"));
        shot("home-empty-history");
        service.transfers = {
            QVariantMap{{"id","a"}, {"fileName","Report.pdf"}, {"size",2000000}, {"state","completed"}},
            QVariantMap{{"id","b"}, {"fileName","Recordings.zip"}, {"size",8000000},
                        {"confirmedBytes",3600000}, {"state","receiving"}},
            QVariantMap{{"id","c"}, {"fileName","Receipt.jpg"}, {"size",512000}, {"state","awaiting_approval"}}
        };
        service.calls = {
            QVariantMap{{"id","call1"}, {"deviceId","phone"}, {"name","Maya Chen"},
                        {"number","+15550100100"}, {"atMs",1763020800000LL}, {"type","incoming"}},
            QVariantMap{{"id","call2"}, {"deviceId","phone"}, {"name","Sam Patel"},
                        {"number","+15550100101"}, {"atMs",1763010600000LL}, {"type","missed"}}
        };
        client->refresh();
        QTRY_VERIFY(item("homeTransfer0") && item("homeCall1"));
        QTRY_VERIFY(item("homePhoto0"));
        QCOMPARE(item("homeTransfer0")->property("entry").toMap().value("id").toString(), "c");
        QTest::qWait(150);
        shot("home-activity");
        page(0, 640, 520);
        QVERIFY(item("homeReview") && item("homeReview")->isVisible());
        shot("home-review-compact");
        page(0);
        QVERIFY(QMetaObject::invokeMethod(item("homeCall1"), "clicked"));
        QCOMPARE(window->property("page").toInt(), 5);
        QTRY_COMPARE(window->property("selectedItemKey").toString(), "phone/call2");
        QTest::keyClick(window, Qt::Key_0, Qt::ControlModifier);
        QTRY_VERIFY(item("homeTransfer0"));
        QVERIFY(QMetaObject::invokeMethod(item("homeTransfer0"), "clicked"));
        QCOMPARE(window->property("page").toInt(), 2);
        QTRY_COMPARE(item("transferHistory")->property("currentIndex").toInt(), 0);
        QVERIFY(item("topTab0"));
        QTest::mouseClick(window, Qt::LeftButton, {}, rect(item("topTab0")).center().toPoint());
        QTRY_VERIFY(item("homeShare"));
        QVERIFY(QMetaObject::invokeMethod(item("homeShare"), "clicked"));
        QTRY_VERIFY(item("shareDraft") && item("shareDraft")->isVisible());
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!item("shareDraft") || !item("shareDraft")->isVisible());
        service.online = false;
        client->refresh();
        QTRY_VERIFY(!item("homeRing")->isEnabled());
        QVERIFY(item("homeSend")->isEnabled());
        theme->setProperty("dark", false);
        QTest::qWait(100);
        shot("home-offline-light");
        theme->setProperty("dark", true);
        service.online = true;
        service.transfers.clear();
        service.calls.clear();
        client->refresh();
        QTRY_VERIFY(item("homeRing")->isEnabled());
    }
    void connectionCheckTracksRecovery() {
        page(0, 640, 520);
        service.online = false;
        service.anotherPhone = true;
        client->refresh();
        QTRY_VERIFY(item("homeDiagnostics") && item("homeDiagnostics")->isVisible());
        QTest::qWait(100);
        shot("offline-compact");
        QVERIFY(QMetaObject::invokeMethod(item("homeDiagnostics"), "clicked"));
        QTRY_VERIFY(item("checkAgain") && item("checkAgain")->isEnabled());
        auto *retry = item("checkAgain");
        auto *advice = item("connectionAdvice");
        QVERIFY(advice && advice->isVisible());
        QTRY_VERIFY(advice->property("text").toString().contains("same local network"));
        QVERIFY(advice->property("text").toString().contains("Settings → Connection"));
        QCOMPARE(retry->property("label").toString(), "Check again");
        QCOMPARE(service.retries, 0);
        QTest::qWait(100);
        QVERIFY(QRectF(0, 0, 640, 520).contains(rect(retry)));
        shot("diagnostics-compact");
        auto *results = item("connectionResults");
        QVERIFY(results && results->property("contentHeight").toReal() <= results->height() + 1);
        service.legacyService = true;
        service.networkIssue = "keyring";
        emit service.StatusChanged();
        QTRY_COMPARE_WITH_TIMEOUT(client->networkIssue(), "keyring", 2000);
        QCOMPARE(retry->property("label").toString(), "Check again");
        QVERIFY(QMetaObject::invokeMethod(retry, "clicked"));
        QTRY_VERIFY(retry->isEnabled());
        QCOMPARE(service.retries, 0);
        service.legacyService = false;
        const QMap<QString, QString> issues{{"keyring", "Unlock your desktop keyring"},
            {"identity", "saved identity"}, {"listener", "network port"}};
        for (auto it = issues.cbegin(); it != issues.cend(); ++it) {
            service.networkIssue = it.key();
            emit service.StatusChanged();
            QTRY_COMPARE_WITH_TIMEOUT(client->networkIssue(), it.key(), 2000);
            QCOMPARE(client->listeningPort(), 0);
            QCOMPARE(retry->property("label").toString(), "Retry now");
            QVERIFY(advice->property("text").toString().contains(it.value()));
            const int previous = service.retries;
            QVERIFY(QMetaObject::invokeMethod(retry, "clicked"));
            client->recoverConnection();
            QTRY_VERIFY(retry->isEnabled());
            QCOMPARE(service.retries, previous + 1);
            QCOMPARE(client->deviceCount(), 2);
            QCOMPARE(item("connectionSummary")->property("text").toString(), "Still unable to connect");
            if (it.key() == "keyring") {
                QTest::qWait(100);
                shot("diagnostics-keyring");
            }
        }
        service.recoverOnRetry = true;
        service.online = true;
        service.anotherPhone = false;
        QVERIFY(QMetaObject::invokeMethod(retry, "clicked"));
        QTRY_VERIFY(retry->isEnabled());
        QCOMPARE(service.retries, 4);
        QCOMPARE(client->listeningPort(), 4321);
        QVERIFY(advice->property("text").toString().contains("All paired phones"));
        QVERIFY(item("connectionDone")->isVisible());
        QVERIFY(QMetaObject::invokeMethod(retry, "clicked"));
        QTRY_VERIFY(retry->isEnabled());
        QCOMPARE(service.retries, 4);
        QVERIFY(QMetaObject::invokeMethod(item("connectionDone"), "clicked"));
        QTRY_VERIFY(!item("connectionAdvice") || !item("connectionAdvice")->isVisible());
        QTRY_VERIFY(!item("homeDiagnostics")->isVisible());
        page(7, 640, 520);
        theme->setProperty("dark", false);
        QVERIFY(QMetaObject::invokeMethod(item("settingsDiagnostics"), "clicked"));
        QTRY_VERIFY(item("checkAgain") && item("checkAgain")->isEnabled());
        QTest::qWait(100);
        shot("diagnostics-light");
        QTest::keyClick(window, Qt::Key_Escape);
        theme->setProperty("dark", true);
    }
    void allPagesFitResponsiveWindow_data() {
        QTest::addColumn<int>("width"); QTest::addColumn<int>("height"); QTest::addColumn<int>("pageId");
        for (auto size : {QSize(640,520), QSize(800,620), QSize(960,640), QSize(1119,700), QSize(1120,620), QSize(1280,800), QSize(1600,900)})
            for (int page : {0,2,3,5,6,7,8})
                QTest::newRow(qPrintable(QString("%1x%2-page%3").arg(size.width()).arg(size.height()).arg(page))) << size.width() << size.height() << page;
    }
    void allPagesFitResponsiveWindow() {
        QFETCH(int, width); QFETCH(int, height); QFETCH(int, pageId);
        page(pageId, width, height);
        QCOMPARE(window->width(), width); QCOMPARE(window->height(), height);
        const bool collapsed = window->property("sidebarCollapsed").toBool();
        QCOMPARE(collapsed, width < 1120);
        const QRectF bounds(0, 0, width, height);
        auto *sidebar = item("sidebarSlot"); QVERIFY(sidebar && sidebar->isVisible());
        QCOMPARE(sidebar->width(), collapsed ? 76.0 : 336.0);
        auto *rail = item("compactPhoneRail"); QVERIFY(rail);
        QCOMPARE(rail->isVisible(), collapsed);
        if ((pageId == 5 || pageId == 6 || pageId == 8) && !window->property("compactPeople").toBool()) {
            QVERIFY2(item("listPane")->width() > item("detailSurface")->width(), "The contact list should have more room than the detail pane");
        }
        auto *surface = item(pageId == 3 ? "listPane" : "detailSurface");
        QVERIFY(surface && surface->isVisible()); QVERIFY(bounds.contains(rect(surface)));
        if (pageId == 0) {
            for (const auto &name : {"topTab0", "topTab3", "homeSend", "homeShare", "homeRing"}) {
                auto *button = item(name);
                QVERIFY2(button && button->isVisible() && bounds.contains(rect(button)), name);
            }
        }
        if (pageId == 5 || pageId == 6) {
            auto *dialer = item("contactDialer"); auto *actions = item("dialerCallActions");
            QVERIFY(dialer && actions && actions->isVisible());
            QVERIFY2(bounds.contains(rect(actions)), qPrintable(QString("Call actions outside window: %1,%2 %3x%4").arg(rect(actions).x()).arg(rect(actions).y()).arg(rect(actions).width()).arg(rect(actions).height())));
            QVERIFY(dialer->height() > 280);
            auto *keypad = item("dialerKeypad"); auto *scroll = item("dialerScroll");
            QVERIFY(keypad && scroll);
            QVERIFY2(rect(scroll).contains(rect(keypad)), "All twelve dialer keys must fit without clipping");
        }
        if (pageId == 8) { auto *input = item("messageInput"); QVERIFY(input && input->isVisible()); QVERIFY(bounds.contains(rect(input))); QVERIFY(input->height() >= 64); }
        if (width == 640 || width == 1280) shot(QString("%1x%2-page%3").arg(width).arg(height).arg(pageId));
    }
    void globalSearchNavigatesLocalResults() {
        const auto original = service.transfers;
        service.transfers = {QVariantMap{{"id", "match"}, {"deviceId", "phone"}, {"fileName", "Maya.pdf"},
            {"deviceName", "My phone"}, {"state", "completed"}, {"size", 8192}}};
        client->refresh();
        page(8, 640, 520);
        auto *draft = item("messageInput");
        QTRY_VERIFY(draft && draft->isVisible());
        draft->setProperty("text", "Remember Maya");
        draft->forceActiveFocus();
        auto open = [this]() {
            QTest::keyClick(window, Qt::Key_K, Qt::ControlModifier);
            QTRY_VERIFY(item("globalQuery") && item("globalQuery")->hasActiveFocus());
            QCOMPARE(item("globalQuery")->property("text").toString(), QString{});
        };
        open();
        auto *query = item("globalQuery");
        auto *list = item("globalResults");
        QVERIFY(query && list);
        query->setProperty("text", "mAyA");
        QTRY_COMPARE(list->property("count").toInt(), 3);
        QTest::keyClick(window, Qt::Key_Down);
        QTRY_COMPARE(list->property("currentIndex").toInt(), 1);
        QTest::qWait(250);
        shot("search-compact");
        QTest::keyClick(window, Qt::Key_Return);
        QTRY_VERIFY(!query->isVisible());
        QCOMPARE(draft->property("text").toString(), "Remember Maya");
        draft->setProperty("text", "");
        open();
        query->setProperty("text", "Contact 173 ");
        QTRY_COMPARE(list->property("count").toInt(), 1);
        QCOMPARE(client->phoneContacts().size(), 100);
        QTest::keyClick(window, Qt::Key_Return);
        QTRY_COMPARE(window->property("selectedItemKey").toString(), "phone/173");
        QTRY_COMPARE(item("contactDialer")->property("selectedEntry").toMap().value("id").toString(), "173");
        page(0);
        open();
        query->setProperty("text", "meeting");
        QTRY_COMPARE(list->property("count").toInt(), 8);
        QVERIFY(QMetaObject::invokeMethod(item("globalCategory3"), "clicked"));
        QTRY_COMPARE(list->property("count").toInt(), 30);
        QTest::keyClick(window, Qt::Key_Up);
        QTRY_COMPARE(list->property("currentIndex").toInt(), 29);
        QTest::keyClick(window, Qt::Key_Return);
        QTRY_VERIFY(item("notificationResults") && item("notificationResults")->isVisible());
        QTRY_VERIFY(item("notificationResults")->property("contentY").toDouble() > 0);
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!item("notificationResults") || !item("notificationResults")->isVisible());
        QVERIFY(QMetaObject::invokeMethod(item("openGlobalSearch"), "clicked"));
        QTRY_VERIFY(query->hasActiveFocus());
        query->setProperty("text", "nothing matched");
        QTRY_COMPARE(list->property("count").toInt(), 0);
        QTest::keyClick(window, Qt::Key_Return);
        QVERIFY(query->isVisible());
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!query->isVisible());
        open();
        query->setProperty("text", "Maya.pdf");
        QTRY_COMPARE(list->property("count").toInt(), 1);
        QTest::keyClick(window, Qt::Key_Return);
        QTRY_COMPARE(window->property("page").toInt(), 2);
        QTRY_COMPARE(item("transferHistory")->property("currentIndex").toInt(), 0);
        open();
        query->setProperty("text", "Photo 7.jpg");
        QTRY_COMPARE(list->property("count").toInt(), 1);
        QTest::keyClick(window, Qt::Key_Return);
        auto *viewer = window->findChild<QQuickWindow *>("photoViewer");
        QTRY_VERIFY(viewer && viewer->isVisible());
        QTRY_COMPARE(item("photoGallery")->property("position").toInt(), 7);
        QTest::keyClick(viewer, Qt::Key_Escape);
        QTRY_VERIFY(!viewer->isVisible());
        QTRY_VERIFY(window->isActive());
        open();
        query->setProperty("text", "Maya Chen");
        QTRY_VERIFY(item("searchCompose0") && item("searchCompose0")->isVisible());
        QTest::mouseClick(window, Qt::LeftButton, {}, rect(item("searchCompose0")).center().toPoint());
        QTRY_VERIFY(draft->isVisible());
        QCOMPARE(item("messageComposer")->property("number").toString(), "+15550100000");
        QVERIFY(draft->property("text").toString().isEmpty());
        service.transfers = original;
        client->refresh();
        page(0);
        QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join('\n')));
    }
    void clipboardSyncIsExplicitAndTemporary() {
        page(2, 640, 520);
        auto *clipboard = QApplication::clipboard();
        clipboard->setText("prior");
        QTest::keyClick(window, Qt::Key_V, Qt::ControlModifier | Qt::ShiftModifier);
        QTRY_VERIFY(item("clipboardToggle") && item("clipboardToggle")->isVisible());
        shot("clipboard-start");
        QVERIFY(QMetaObject::invokeMethod(item("pasteToDraft"), "clicked"));
        auto *draft = item("shareDraft");
        QTRY_COMPARE(draft->property("text").toString(), "prior");
        draft->setProperty("text", "");
        QVERIFY(QMetaObject::invokeMethod(item("openClipboard"), "clicked"));
        QTRY_VERIFY(item("clipboardToggle")->isEnabled());
        QVERIFY(QMetaObject::invokeMethod(item("clipboardToggle"), "clicked"));
        QTRY_VERIFY(item("clipboardState")->property("text").toString().contains("Syncing"));
        auto *history = item("clipboardHistory");
        auto *secret = new QMimeData;
        secret->setText("private");
        secret->setData("application/x-kde-passwordManagerHint", "secret");
        clipboard->setMimeData(secret);
        clipboard->setText(QString(8193, QChar(0xe9)));
        QCOMPARE(history->property("count").toInt(), 0);
        QVERIFY(service.sentClips.isEmpty());
        clipboard->setText("New desktop copy");
        QTRY_COMPARE(service.sentClips, QStringList{"New desktop copy"});
        service.incomingClip = "New Android copy";
        QTRY_COMPARE(clipboard->text(), "New Android copy");
        QTRY_COMPARE(history->property("count").toInt(), 2);
        const int polls = service.clipPolls;
        QTRY_VERIFY(service.clipPolls > polls);
        QCOMPARE(service.sentClips.size(), 1);
        shot("clipboard-live");
        QVERIFY(QMetaObject::invokeMethod(item("clearClipboardHistory"), "clicked"));
        QCOMPARE(history->property("count").toInt(), 0);
        clipboard->setText("Temporary");
        QTRY_COMPARE(history->property("count").toInt(), 1);
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(service.clipboardToken.isEmpty());
        QCOMPARE(history->property("count").toInt(), 0);
        QCOMPARE(clipboard->text(), "Temporary");
    }
    void textSharingPreservesFailedDraftAndCopiesOnRequest() {
        page(2, 640, 520);
        auto *open = item("openShares");
        QVERIFY(open && open->isVisible());
        QVERIFY(QRectF(0, 0, 640, 520).contains(rect(open)));
        QTest::mouseClick(window, Qt::LeftButton, {}, rect(open).center().toPoint());
        QTRY_VERIFY(item("shareDraft") && item("copyShare"));
        auto *draft = item("shareDraft");
        auto *send = item("sendShare");
        QVERIFY(send && !send->isEnabled());
        QVERIFY(QMetaObject::invokeMethod(item("copyShare"), "clicked"));
        QCOMPARE(QApplication::clipboard()->text(), QStringLiteral("<b>literal text</b>"));
        QSignalSpy queued(client, &ServiceClient::shareQueued);
        draft->setProperty("text", QString(8193, QChar(0x00e9)));
        QVERIFY(send->isEnabled());
        QVERIFY(QMetaObject::invokeMethod(send, "clicked"));
        QCOMPARE(queued.size(), 1);
        QVERIFY(!queued.takeFirst().first().toBool());
        QVERIFY(service.shareTarget.isEmpty());

        const QString link = QStringLiteral("https://example.org/notes");
        draft->setProperty("text", link);
        QVERIFY(QMetaObject::invokeMethod(send, "clicked"));
        QTRY_COMPARE(queued.size(), 1);
        QVERIFY(!queued.takeFirst().first().toBool());
        QCOMPARE(draft->property("text").toString(), link);
        service.rejectShare = false;
        draft->forceActiveFocus();
        QTest::keyClick(window, Qt::Key_Return, Qt::ControlModifier);
        QTRY_COMPARE(queued.size(), 1);
        QVERIFY(queued.takeFirst().first().toBool());
        QCOMPARE(service.shareTarget, QStringLiteral("phone"));
        QCOMPARE(service.shareText, link);
        QCOMPARE(draft->property("text").toString(), QString{});
        QVERIFY(!send->isEnabled());
        QTRY_COMPARE(client->outgoingShares().size(), 1);
        QTRY_VERIFY(item("clearShares") && item("clearShares")->isVisible());
        shot("compact-text-sharing");
        QVERIFY(QMetaObject::invokeMethod(item("clearShares"), "clicked"));
        auto *confirm = item("confirmClearShares");
        QVERIFY(confirm && confirm->isVisible());
        QCOMPARE(service.shareText, link);
        QVERIFY(QMetaObject::invokeMethod(confirm, "clicked"));
        QTRY_VERIFY(client->outgoingShares().isEmpty());
        QCOMPARE(client->sharedItems().size(), 1);
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!item("shareDraft") || !item("shareDraft")->isVisible());
    }
    void resizePreservesTypedNumberAndDrawerContents() {
        page(6); auto *dialer = item("contactDialer"); auto *input = item("dialerNumberInput"); QVERIFY(input);
        input->setProperty("text", "12345");
        window->resize(640, 520); QTest::qWait(100);
        QCOMPARE(item("contactDialer"), dialer); QCOMPARE(input->property("text").toString(), "12345");
        auto *browse = item("browseContactsButton"); QVERIFY(browse && browse->isVisible());
        QVERIFY(QMetaObject::invokeMethod(browse, "clicked")); QTest::qWait(100);
        auto *list = item("peopleList"); QVERIFY(list && list->isVisible());
        QVERIFY(rect(list).width() > 300); shot("compact-contacts-drawer");
        auto *drawer = window->findChild<QObject *>("contactsDrawer"); QVERIFY(drawer);
        QVERIFY(QMetaObject::invokeMethod(drawer, "close"));
        auto *phoneButton = item("phoneDrawerButton"); QVERIFY(phoneButton);
        QVERIFY(QMetaObject::invokeMethod(phoneButton, "clicked")); QTest::qWait(100);
        QVERIFY(item("phoneSidebar")->isVisible()); shot("compact-phone-drawer");
        auto *notices = item("notificationList"); QVERIFY(notices && notices->height() > 300);
        notices->setProperty("contentY", 0.0); QTest::qWait(100); shot("compact-notifications-scrolled");
        auto *phoneDrawer = window->findChild<QObject *>("phoneDrawer"); QVERIFY(phoneDrawer);
        QVERIFY(QMetaObject::invokeMethod(phoneDrawer, "close")); QTest::qWait(50);
        auto *noticeButton = item("railNotificationsButton"); QVERIFY(noticeButton && noticeButton->isVisible());
        noticeButton->forceActiveFocus(); QTest::keyClick(window, Qt::Key_Space); QTest::qWait(100);
        QVERIFY(phoneDrawer->property("opened").toBool());
        QVERIFY(notices->property("contentY").toDouble() >= -1);
        window->resize(1280, 800); QTest::qWait(100);
        QVERIFY(!phoneDrawer->property("opened").toBool());
        QCOMPARE(item("contactDialer"), dialer); QCOMPARE(input->property("text").toString(), "12345");
    }
    void statusAndSoundMenuDoNotMoveNotificationsOrRecreateActions() {
        page(6);
        auto *list = item("notificationList"); QVERIFY(list);
        const auto before = rect(list);
        QPointer<QQuickItem> sound = item("phoneAction_sound"); QVERIFY(sound);
        auto *actions = item("phoneActions"); QVERIFY(actions);
        actions->setProperty("soundOpen", true); QTest::qWait(100);
        QCOMPARE(rect(list), before);
        actions->setProperty("soundOpen", false);
        service.state.insert("pending", true); service.state.insert("mediaArtist", "A longer artist title");
        service.state.insert("controlError", "A longer connection message that wraps to a second line.");
        client->refresh(); QTest::qWait(150);
        QCOMPARE(rect(list), before); QVERIFY(sound); QCOMPARE(item("phoneAction_sound"), sound.data());
        service.online = false; client->refresh(); QTest::qWait(150); QCOMPARE(rect(list), before);
        service.online = true; service.state.remove("pending"); service.state.remove("controlError"); client->refresh(); QTest::qWait(100);
    }
    void suggestionsDoNotMoveKeypadAndCanBeChosenWithKeyboard() {
        page(6); auto *input = item("dialerNumberInput"); auto *keypad = item("dialerKeypad"); QVERIFY(input && keypad);
        input->setProperty("text", ""); input->forceActiveFocus(); QTest::qWait(50);
        const auto before = rect(keypad);
        input->setProperty("text", "155"); QTRY_VERIFY(!client->dialerMatches().isEmpty()); QTest::qWait(100);
        QCOMPARE(rect(keypad), before); shot("dialer-suggestions");
        auto *popup = window->findChild<QObject *>("dialerSuggestionsPopup"); QVERIFY(popup && popup->property("visible").toBool());
        QTest::keyClick(window, Qt::Key_Down); QTest::keyClick(window, Qt::Key_Return); QTest::qWait(100);
        QCOMPARE(input->property("text").toString(), "+15550100100");
        QVERIFY(!popup->property("visible").toBool());
    }
    void refreshingListsKeepsVisibleRowsSelectionAndMessageDraft() {
        page(8); auto *input = item("messageInput"); QVERIFY(input);
        input->setProperty("text", "An unsent draft"); input->forceActiveFocus();
        auto *list = item("peopleList"); QVERIFY(list);
        list->setProperty("contentY", 600.0); QTest::qWait(50);
        const double before = list->property("contentY").toDouble();
        auto changed = service.contacts[10].toMap(); changed["name"] = "Updated contact name"; service.contacts[10] = changed;
        client->refreshPhonePeople(); QTest::qWait(150);
        QCOMPARE(list->property("contentY").toDouble(), before);
        QCOMPARE(input->property("text").toString(), "An unsent draft"); QVERIFY(input->hasActiveFocus());
        const QString selected = window->property("selectedItemKey").toString();
        service.contacts.prepend(QVariantMap{{"id", "new"}, {"deviceId", "phone"}, {"name", "A new contact"}, {"numbers", QStringList{"123"}}});
        client->refreshPhonePeople(); QTest::qWait(150);
        QCOMPARE(window->property("selectedItemKey").toString(), selected);
        QCOMPARE(window->property("selectedIndex").toInt(), 1);
        QCOMPARE(input->property("text").toString(), "An unsent draft"); QVERIFY(input->hasActiveFocus());
    }
    void notificationCenterFiltersAndConfirmsSnapshot() {
        page(0);
        const auto original = service.notifications;
        service.notifications.clear();
        for (int i = 0; i < 3; ++i) {
            service.notifications.append(QVariantMap{{"deviceId", "phone"}, {"sourceKey", QString::number(i)},
                {"dismissalToken", QString::number(i)}, {"packageName", i == 2 ? "org.notes" : "org.calendar"},
                {"app", i == 2 ? "Notes" : "Calendar"}, {"title", i ? "Project review" : "Team lunch"},
                {"body", i ? "Design update at 10 AM" : "Meet in the courtyard"},
                {"deviceName", "My phone"}, {"postedAt", "2026-11-13T08:00:00Z"}});
        }
        client->refresh();
        QTRY_COMPARE(client->notifications().size(), 3);
        QVERIFY(item("manageNotifications") && item("manageNotifications")->isVisible());
        QVERIFY(QMetaObject::invokeMethod(item("manageNotifications"), "clicked"));
        QTRY_VERIFY(item("notificationSearch") && item("notificationSearch")->hasActiveFocus());
        auto *search = item("notificationSearch");
        auto *results = item("notificationResults");
        auto *picker = item("notificationApp");
        QVERIFY(results && picker);
        QTRY_COMPARE(results->property("count").toInt(), 3);
        QTest::qWait(100);
        shot("notifications-center");
        search->setProperty("text", "  DESIGN  ");
        QTRY_COMPARE(results->property("count").toInt(), 2);
        picker->forceActiveFocus();
        QTest::keyClick(window, Qt::Key_Down);
        QTRY_COMPARE(picker->property("currentIndex").toInt(), 1);
        QTRY_COMPARE(results->property("count").toInt(), 1);
        QVERIFY(QMetaObject::invokeMethod(item("muteNotifications"), "clicked"));
        QTRY_VERIFY(client->mutedNotificationApps().contains("org.calendar"));
        QTRY_COMPARE(item("muteNotifications")->property("label").toString(), "Unmute");
        window->resize(640, 520);
        theme->setProperty("dark", false);
        QTest::qWait(100);
        shot("notifications-muted");
        QVERIFY(QRectF(0, 0, 640, 520).contains(rect(item("dismissMatches"))));
        QVERIFY(QMetaObject::invokeMethod(item("dismissMatches"), "clicked"));
        QTRY_VERIFY(item("confirmDismiss") && item("confirmDismiss")->isVisible());
        QTest::keyClick(window, Qt::Key_Escape);
        QVERIFY(service.dismissed.isEmpty());
        search->setProperty("text", "");
        QTRY_COMPARE(results->property("count").toInt(), 2);
        QVERIFY(QMetaObject::invokeMethod(item("dismissMatches"), "clicked"));
        QTRY_VERIFY(item("confirmDismiss") && item("confirmDismiss")->isVisible());
        QTest::qWait(100);
        shot("notifications-confirm");
        QVERIFY(QMetaObject::invokeMethod(item("confirmDismiss"), "clicked"));
        QTRY_COMPARE(service.dismissed, QStringList({"0", "1"}));
        QTRY_COMPARE(results->property("count").toInt(), 0);
        QCOMPARE(client->notifications().size(), 1);
        QVERIFY(QMetaObject::invokeMethod(item("muteNotifications"), "clicked"));
        QTRY_VERIFY(client->mutedNotificationApps().isEmpty());
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!item("notificationSearch") || !item("notificationSearch")->isVisible());
        QTest::keyClick(window, Qt::Key_N, Qt::ControlModifier | Qt::ShiftModifier);
        QTRY_VERIFY(item("notificationSearch") && item("notificationSearch")->hasActiveFocus());
        QTRY_COMPARE(item("notificationResults")->property("count").toInt(), 1);
        QTest::keyClick(window, Qt::Key_Escape);
        theme->setProperty("dark", true);
        service.notifications = original;
        client->refresh();
        QTRY_COMPARE(client->notifications().size(), original.size());
        QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join('\n')));
    }
    void galleryGroupsSelectsRetriesAndPreviews() {
        const auto original = service.media;
        auto other = service.media[1].toMap();
        other["id"] = "0";
        other["deviceId"] = "other";
        other["deviceName"] = "Work phone";
        service.media[1] = other;
        for (int i = 2; i < service.media.size(); ++i) {
            auto entry = service.media[i].toMap();
            entry["captureDate"] = "2026-11-12";
            if (i == 2) entry["importState"] = "completed";
            service.media[i] = entry;
        }
        client->refreshSelectedMedia();
        QTRY_COMPARE(client->selectedMedia()[1].toMap().value("deviceId").toString(), "other");
        page(3, 640, 520);
        shot("gallery-initial");
        auto *gallery = item("photoGallery");
        QVERIFY(gallery && gallery->isVisible());
        QVERIFY(item("captureDay0") && item("captureDay0")->property("text").toString().contains("13"));
        QVERIFY(item("photoTile0") && item("photoTile1") && item("photoTile2"));
        QVERIFY(rect(item("photoTile2")).top() > rect(item("photoTile0")).bottom());
        QVERIFY(QMetaObject::invokeMethod(item("photoSelect"), "clicked"));
        QVERIFY(QMetaObject::invokeMethod(item("photoTile0"), "clicked"));
        QTest::keyClick(window, Qt::Key_Right);
        QTest::keyClick(window, Qt::Key_Space);
        QTRY_COMPARE(item("photoTile1")->property("marked").toBool(), true);
        QVERIFY(QMetaObject::invokeMethod(item("photoTile2"), "clicked"));
        QVERIFY(!item("photoTile2")->property("marked").toBool());
        QTest::qWait(100);
        shot("gallery-selected");
        QVERIFY(QMetaObject::invokeMethod(item("loadMorePhotos"), "clicked"));
        QTRY_COMPARE(client->selectedMedia().size(), 100);
        QVERIFY(item("photoTile0")->property("marked").toBool());
        QVERIFY(QMetaObject::invokeMethod(item("photoListMode"), "clicked"));
        theme->setProperty("dark", false);
        QTest::qWait(100);
        QTRY_VERIFY(item("photoTile1") && item("photoTile1")->property("marked").toBool());
        shot("gallery-list");
        service.rejectedPhoto = "other/0";
        QVERIFY(QMetaObject::invokeMethod(item("photoDownload"), "clicked"));
        QTRY_COMPARE(service.photoRequests.size(), 2);
        QTRY_VERIFY(!gallery->property("busy").toBool());
        QCOMPARE(service.photoRequests, QStringList({"phone/0", "other/0"}));
        QVERIFY(!item("photoTile0")->property("marked").toBool());
        QVERIFY(item("photoTile1")->property("marked").toBool());
        service.rejectedPhoto.clear();
        QVERIFY(QMetaObject::invokeMethod(item("photoDownload"), "clicked"));
        QTRY_COMPARE(service.photoRequests.size(), 3);
        QCOMPARE(service.photoRequests.last(), "other/0");
        QTRY_VERIFY(!gallery->property("selecting").toBool());
        theme->setProperty("dark", true);
        QVERIFY(QMetaObject::invokeMethod(item("photoGridMode"), "clicked"));
        QTest::qWait(100);
        QVERIFY(QMetaObject::invokeMethod(item("photoTile0"), "clicked"));
        auto *viewer = window->findChild<QQuickWindow *>("photoViewer");
        QVERIFY(viewer);
        QTRY_COMPARE(viewer->visibility(), QWindow::FullScreen);
        QTRY_VERIFY(viewer->isActive() && viewer->activeFocusItem());
        QTest::keyClick(viewer, Qt::Key_Right);
        QTRY_COMPARE(gallery->property("position").toInt(), 1);
        QTest::qWait(100);
        const QString path = qEnvironmentVariable("LINKDECK_UI_SCREENSHOTS");
        if (!path.isEmpty()) viewer->grabWindow().save(path + "/gallery-preview.png");
        QVERIFY(service.requestedPreview.isEmpty());
        auto *quality = named(viewer->contentItem(), "fullQuality");
        QVERIFY(quality && quality->isVisible());
        QVERIFY(QMetaObject::invokeMethod(quality, "clicked"));
        QTRY_COMPARE(service.requestedPreview, "other/0");
        QTest::keyClick(viewer, Qt::Key_Left);
        QTRY_COMPARE(gallery->property("position").toInt(), 0);
        QTest::keyClick(viewer, Qt::Key_Escape);
        QTRY_VERIFY(!viewer->isVisible());
        QCOMPARE(service.photoRequests.size(), 3);
        service.media = original;
        client->refreshSelectedMedia();
        QTRY_COMPARE(client->selectedMedia()[1].toMap().value("deviceId").toString(), "phone");
        page(0);
        QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join('\n')));
    }
    void unifiedTransferCenter() {
        const auto original = service.transfers;
        QVariantMap send{{"id", "out"}, {"deviceId", "phone"}, {"deviceName", "Work phone"},
            {"fileName", "Presentation.pdf"}, {"size", 16000000}, {"sentBytes", 2000000}};
        QVariantMap receive{{"id", "in"}, {"deviceId", "phone"}, {"deviceName", "Travel phone"},
            {"fileName", "Trip recordings.zip"}, {"size", 64000000}, {"confirmedBytes", 8000000},
            {"state", "receiving"}};
        service.transfers = {receive, QVariantMap{{"id", "out"}, {"state", "queued"}},
            QVariantMap{{"id", "old"}, {"fileName", "Budget.csv"}, {"size", 3210}, {"state", "completed"}}};
        service.queuedFiles = {send};
        client->refresh();
        page(2);
        auto *list = item("transferHistory");
        auto *search = item("transferSearch");
        QVERIFY(list && search);
        QTRY_COMPARE(list->property("count").toInt(), 3);
        QTRY_VERIFY(item("progress-out") && item("progress-in"));
        send.insert("sentBytes", 4000000);
        receive.insert("confirmedBytes", 16000000);
        service.queuedFiles[0] = send;
        service.transfers[0] = receive;
        QTRY_VERIFY(item("progress-out")->property("text").toString().contains("/s"));
        QTRY_VERIFY(item("progress-in")->property("text").toString().contains("left"));
        QVERIFY(item("progress-in")->property("text").toString().contains("25%"));
        shot("transfer-center");
        page(2, 640, 520);
        shot("transfer-compact");
        QTRY_VERIFY(!item("progress-out")->property("text").toString().contains("/s"));
        search->setProperty("text", "TrAvEl");
        QTRY_COMPARE(list->property("count").toInt(), 1);
        search->setProperty("text", "budget");
        QTRY_COMPARE(list->property("count").toInt(), 1);
        QVERIFY(QMetaObject::invokeMethod(item("transferFilter1"), "clicked"));
        QTRY_COMPARE(list->property("count").toInt(), 0);
        search->setProperty("text", "");
        QTRY_COMPARE(list->property("count").toInt(), 2);
        QVERIFY(QMetaObject::invokeMethod(item("transferFilter2"), "clicked"));
        QTRY_COMPARE(list->property("count").toInt(), 1);
        QVERIFY(QMetaObject::invokeMethod(item("transferFilter0"), "clicked"));
        service.transfers = original;
        service.queuedFiles.clear();
        client->refresh();
        QTRY_VERIFY(client->outgoingFiles().isEmpty());
        QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join('\n')));
    }
    void dropReviewAndQueueFiles() {
        page(0, 640, 520);
        service.online = false;
        service.anotherPhone = true;
        client->refresh();
        QTRY_COMPARE(client->deviceCount(), 2);
        QTemporaryDir folder;
        QVERIFY(folder.isValid());
        QList<QUrl> urls;
        for (const QString &name : QStringList{"Trip plan.txt", "Notes.txt", "Budget.csv"}) {
            QFile file(folder.filePath(name));
            QVERIFY(file.open(QIODevice::WriteOnly));
            QCOMPARE(file.write("review"), 6);
            urls.append(QUrl::fromLocalFile(file.fileName()));
        }
        QMimeData mime;
        mime.setUrls(urls + QList<QUrl>{urls.first(), QUrl::fromLocalFile(folder.path()), QUrl("https://example.org/file")});
        const QPoint pos(312, 230);
        QDragEnterEvent enter(pos, Qt::CopyAction, &mime, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(window, &enter);
        QDragMoveEvent move(pos, Qt::CopyAction, &mime, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(window, &move);
        QTRY_VERIFY(item("windowFileDrop")->property("containsDrag").toBool());
        shot("drop-highlight");
        QDropEvent drop(pos, Qt::CopyAction, &mime, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(window, &drop);
        QVERIFY(drop.isAccepted());
        QTRY_COMPARE(client->selectedFiles().size(), 3);
        QVERIFY(!client->selectionMessage().isEmpty());
        QTRY_VERIFY(item("queueFiles") && item("queueFiles")->isVisible());
        QVERIFY(!item("queueFiles")->isEnabled());
        QVERIFY(service.queuedFiles.isEmpty());
        auto *picker = item("fileDestination");
        QVERIFY(picker);
        picker->forceActiveFocus();
        QTest::keyClick(window, Qt::Key_Down);
        QTRY_VERIFY(item("queueFiles")->isEnabled());
        QTRY_COMPARE(item("queueFiles")->property("label").toString(), "Queue files");
        QTest::qWait(100);
        shot("review-compact");
        QVERIFY(QMetaObject::invokeMethod(item("removeFile2"), "clicked"));
        QCOMPARE(client->selectedFiles().size(), 2);
        QFile changed(urls.at(1).toLocalFile());
        QVERIFY(changed.open(QIODevice::Append));
        QCOMPARE(changed.write("!"), 1);
        changed.close();
        QVERIFY(QMetaObject::invokeMethod(item("queueFiles"), "clicked"));
        QTRY_VERIFY(!client->preparingFiles());
        QCOMPARE(service.queuedFiles.size(), 1);
        QCOMPARE(service.queuedFiles.first().toMap().value("deviceId").toString(), "phone");
        QCOMPARE(service.queuedFiles.first().toMap().value("sha256").toString(),
            QString::fromLatin1(QCryptographicHash::hash("review", QCryptographicHash::Sha256).toHex()));
        QCOMPARE(client->selectedFiles().size(), 1);
        QVERIFY(client->selectionMessage().contains("1 of 2"));
        client->removeFile(0);
        client->addFiles({urls.at(1), urls.at(2)});
        theme->setProperty("dark", false);
        window->resize(1280, 800);
        QTest::qWait(100);
        shot("review-light");
        QVERIFY(QMetaObject::invokeMethod(item("queueFiles"), "clicked"));
        QTRY_COMPARE(service.queuedFiles.size(), 3);
        QTRY_VERIFY(!client->preparingFiles());
        QTRY_COMPARE(window->property("page").toInt(), 2);
        QTRY_COMPARE(client->outgoingFiles().size(), 3);
        QVERIFY(client->selectedFiles().isEmpty());
        QCOMPARE(service.queuedFiles.last().toMap().value("deviceId").toString(), "phone");
        const auto previous = service.transfers;
        auto *search = item("transferSearch");
        search->setProperty("text", "Trip plan");
        QTRY_VERIFY(item("stop-1") && item("stop-1")->isVisible());
        QVERIFY(QMetaObject::invokeMethod(item("stop-1"), "clicked"));
        QTRY_COMPARE(service.queuedFiles.size(), 2);
        QTRY_VERIFY(item("retry-1") && item("retry-1")->isVisible());
        QVERIFY(QMetaObject::invokeMethod(item("retry-1"), "clicked"));
        QTRY_COMPARE(client->selectedFiles().size(), 1);
        QCOMPARE(client->selectedFiles().first().toMap().value("name").toString(), "Trip plan.txt");
        QTRY_VERIFY(item("queueFiles")->isEnabled());
        QCOMPARE(service.queuedFiles.size(), 2);
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(client->selectedFiles().isEmpty());
        search->setProperty("text", "");
        service.transfers = previous;
        service.queuedFiles.clear();
        service.online = true;
        service.anotherPhone = false;
        theme->setProperty("dark", true);
        client->refresh();
        QTRY_COMPARE(client->deviceCount(), 1);
        QTRY_VERIFY(client->outgoingFiles().isEmpty());
        QVERIFY(QMetaObject::invokeMethod(item("transferSend"), "clicked"));
        QTRY_VERIFY(item("queueFiles") && item("queueFiles")->isVisible());
        client->addFiles(urls);
        for (int i = 0; i < 18; ++i)
            service.queuedFiles.append(QVariantMap{{"id", QString::number(i)}, {"deviceId", "phone"},
                {"fileName", "pending.txt"}, {"size", 10}, {"deviceName", "Phone"}});
        client->refresh();
        QTRY_COMPARE(client->outgoingFiles().size(), 18);
        QVERIFY(!item("queueFiles")->isEnabled());
        service.queuedFiles.clear();
        client->refresh();
        QTRY_VERIFY(item("queueFiles")->isEnabled());
        client->queueFiles("phone");
        client->stopPreparingFiles();
        QTRY_VERIFY(!client->preparingFiles());
        QCOMPARE(client->selectedFiles().size(), 3);
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(client->selectedFiles().isEmpty());
        QVERIFY(service.queuedFiles.isEmpty());
        QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join('\n')));
    }
    void trayReflectsStatusAndRestoresTheWindow() {
        page(0);
        TrayController tray(*client, *window);
        auto *menu = tray.contextMenu();
        QVERIFY(menu);
        const auto action = [menu](const QString &name) { return menu->findChild<QAction *>(name); };
        QVERIFY(!tray.icon().isNull());
        const auto normalIcon = tray.icon().pixmap(22, 22).toImage();
        QVERIFY(!normalIcon.isNull());
        QTRY_VERIFY(item("windowBrand") && item("windowBrand")->property("status").toInt() == 1);
        QVERIFY(tray.toolTip().contains("83%"));
        QVERIFY(action("share") && action("transfers") && action("settings") && action("send"));
        QVERIFY(action("sync") && action("ring") && action("ring")->isEnabled());
        window->setProperty("trayAvailable", true);
        window->close();
        QTRY_VERIFY(!window->isVisible());
        action("share")->trigger();
        QTRY_VERIFY(window->isVisible() && item("shareDraft") && item("shareDraft")->isVisible());
        item("shareDraft")->setProperty("text", "Keep this draft");
        action("settings")->trigger();
        QCOMPARE(window->property("page").toInt(), 7);
        action("share")->trigger();
        QTRY_VERIFY(item("shareDraft") && item("shareDraft")->isVisible());
        QCOMPARE(item("shareDraft")->property("text").toString(), "Keep this draft");
        item("shareDraft")->setProperty("text", "");
        service.transfers = {QVariantMap{{"id","incoming"}, {"fileName","Private name"},
            {"state","awaiting_approval"}, {"size",100}}};
        client->refresh();
        QTRY_VERIFY(action("transfers")->text().contains("(1)"));
        QVERIFY(!tray.toolTip().contains("Private name"));
        const auto approvalIcon = tray.icon().pixmap(22, 22).toImage();
        QVERIFY(!approvalIcon.isNull() && approvalIcon != normalIcon);
        action("transfers")->trigger();
        QCOMPARE(window->property("page").toInt(), 2);
        QTRY_COMPARE(item("transferHistory")->property("currentIndex").toInt(), 0);
        service.transfers.clear();
        service.online = false;
        client->refresh();
        QTRY_VERIFY(tray.toolTip().contains("Offline"));
        const auto offlineIcon = tray.icon().pixmap(22, 22).toImage();
        QVERIFY(!offlineIcon.isNull() && offlineIcon != normalIcon && offlineIcon != approvalIcon);
        QVERIFY(!action("ring")->isEnabled());
        QVERIFY(!action("sync")->isEnabled());
        QVERIFY(action("send")->isEnabled());
        QVERIFY(!tray.toolTip().contains("83%"));
        service.online = true;
        service.anotherPhone = true;
        client->refresh();
        QTRY_COMPARE(menu->findChildren<QAction *>("ring").size(), 2);
        auto *other = menu->findChildren<QAction *>("ring").last();
        QVERIFY(other->text().contains("Work && travel"));
        other->trigger();
        QTRY_COMPARE(service.ringTarget, "other");
        QTRY_COMPARE(service.ringValue, "on");
        service.state["ringing"] = true;
        client->refresh();
        QTRY_VERIFY(other->text().startsWith("Stop ringing"));
        other->trigger();
        QTRY_COMPARE(service.ringValue, "off");
        service.state.remove("ringing");
        action("sync")->trigger();
        QTRY_COMPARE(service.syncTarget, "phone");
        action("send")->trigger();
        QTRY_VERIFY(item("queueFiles") && item("queueFiles")->isVisible());
        QTest::keyClick(window, Qt::Key_Escape);
        QCOMPARE(window->property("page").toInt(), 2);
        service.anotherPhone = false;
        client->refresh();
        QTRY_COMPARE(menu->findChildren<QAction *>("ring").size(), 1);
        window->setProperty("trayAvailable", false);
        page(0);
    }
    void lightThemeAndWindowControls() {
        page(6,640,520); theme->setProperty("dark", false); theme->setProperty("effectsEnabled", false); QTest::qWait(100); shot("compact-light");
        QPointer<QQuickItem> maximize = item("windowmaximize"); QVERIFY(maximize);
        QMetaObject::invokeMethod(maximize, "clicked"); QTest::qWait(50); QVERIFY(maximize);
        QMetaObject::invokeMethod(maximize, "clicked"); QTest::qWait(50); QCOMPARE(window->visibility(), QWindow::Windowed);
        QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join('\n')));
    }
    void recoverServiceDuringSetup() {
        page(0, 640, 520);
        theme->setProperty("dark", false);
        service.hasPhone = false;
        client->refresh();
        QTRY_COMPARE(client->deviceCount(), 0);
        QTRY_VERIFY(item("pairingDialog") && item("pairingDialog")->isVisible());
        auto bus = QDBusConnection::sessionBus();
        QVERIFY(bus.unregisterService("org.linkdeck.Service1"));
        QTRY_VERIFY(!item("startPairing")->isEnabled());
        QTRY_VERIFY(item("pairingDiagnostics") && item("pairingDiagnostics")->isVisible());
        QVERIFY(item("pairingDiagnostics")->property("current").toBool());
        QTest::qWait(100);
        shot("pairing-service-unavailable");
        QVERIFY(QMetaObject::invokeMethod(item("pairingDiagnostics"), "clicked"));
        QTRY_VERIFY(item("checkAgain") && item("checkAgain")->isEnabled());
        auto *check = item("checkAgain");
        QCOMPARE(check->property("label").toString(), "Check again");
        QVERIFY(item("connectionAdvice")->property("text").toString().contains("desktop package"));
        QCOMPARE(client->listeningPort(), -1);
        LayoutServiceManager manager;
        const QString path = "/org/freedesktop/systemd1";
        QVERIFY(bus.registerObject(path, &manager, QDBusConnection::ExportAllSlots));
        QVERIFY(bus.registerService("org.freedesktop.systemd1"));
        client->refreshStartup();
        QTRY_COMPARE(check->property("label").toString(), "Start service");
        QCOMPARE(manager.starts, 0);
        QTest::qWait(100);
        shot("diagnostics-start");
        bus.unregisterObject(path);
        QVERIFY(QMetaObject::invokeMethod(check, "clicked"));
        QTRY_VERIFY(check->isEnabled());
        QVERIFY(item("connectionAdvice")->property("text").toString().contains("linkdeckd.service"));
        QVERIFY(bus.registerObject(path, &manager, QDBusConnection::ExportAllSlots));
        QVERIFY(QMetaObject::invokeMethod(check, "clicked"));
        QTRY_COMPARE(manager.starts, 1);
        // An accepted systemd job can fail before the daemon takes its bus name.
        QTRY_VERIFY_WITH_TIMEOUT(check->isEnabled(), 8000);
        QCOMPARE(item("connectionSummary")->property("text").toString(), "The service didn’t respond");
        QVERIFY(QMetaObject::invokeMethod(check, "clicked"));
        QTRY_COMPARE(manager.starts, 2);
        QTest::qWait(100);
        QVERIFY(!check->isEnabled());
        client->recoverConnection();
        QCOMPARE(manager.unit, "linkdeckd.service");
        QCOMPARE(manager.mode, "fail");
        QVERIFY(bus.registerService("org.linkdeck.Service1"));
        QTRY_VERIFY(item("connectionDone") && item("connectionDone")->isVisible());
        QCOMPARE(item("connectionDone")->property("label").toString(), "Back to setup");
        QCOMPARE(manager.starts, 2);
        QVERIFY(!client->startupEnabled());
        QVERIFY(bus.unregisterService("org.freedesktop.systemd1"));
        bus.unregisterObject(path);
        QTest::qWait(100);
        shot("diagnostics-ready");
        QVERIFY(QMetaObject::invokeMethod(item("connectionDone"), "clicked"));
        QCOMPARE(service.invitations, 0);
        QTRY_VERIFY(item("startPairing")->isEnabled());
        service.hasPhone = true;
        client->refresh();
        client->refreshStartup();
        QTRY_VERIFY(!item("pairingDialog"));
        theme->setProperty("dark", true);
    }
    void guidedPairingFromWelcomeThroughApproval() {
        page(0, 640, 520);
        theme->setProperty("dark", false);
        service.hasPhone = false;
        client->refresh();
        QTRY_COMPARE(client->deviceCount(), 0);
        QTRY_VERIFY(item("pairingDialog") && item("pairingDialog")->isVisible());
        QVERIFY(!item("sidebarSlot")->isVisible());
        QTest::qWait(100);
        const QRectF bounds(0, 0, 640, 520);
        QVERIFY(item("startPairing") && bounds.contains(rect(item("startPairing"))));
        shot("pairing-platforms");
        QCOMPARE(service.invitations, 0);
        QTRY_VERIFY(item("startPairing")->isEnabled());
        QVERIFY(QMetaObject::invokeMethod(item("startPairing"), "clicked"));
        QTRY_COMPARE(service.invitations, 1);
        QTRY_VERIFY(item("pairingQr") && item("pairingQr")->isVisible());
        auto *manualCode = item("manualPairingCode");
        QVERIFY(manualCode && manualCode->isVisible());
        QCOMPARE(manualCode->property("text").toString(), QStringLiteral("000G-40R4-0M30-E209-185G-R38E"));
        QVERIFY(manualCode->height() >= manualCode->property("paintedHeight").toReal());
        QTest::qWait(100);
        shot("pairing-invitation");
        QVERIFY(bounds.contains(rect(item("pairingQr"))));
        QVERIFY(bounds.contains(rect(item("pairingBack"))));
        QVERIFY(bounds.contains(rect(item("renewPairingCode"))));
        QVERIFY(item("pairingCountdown")->property("text").toString().contains("Expires"));
        QVERIFY(QMetaObject::invokeMethod(item("copyPairingCode"), "clicked"));
        QCOMPARE(QApplication::clipboard()->text(), client->manualPairingCode());
        QVERIFY(QMetaObject::invokeMethod(item("pairingBack"), "clicked"));
        QTRY_COMPARE(service.cancellations, 1);
        QVERIFY(client->invitation().isEmpty());
        theme->setProperty("dark", true);
        page(0);
        shot("pairing-welcome-dark");
        QVERIFY(QMetaObject::invokeMethod(item("startPairing"), "clicked"));
        QTRY_VERIFY(item("pairingQr")->isVisible());
        QVERIFY(QMetaObject::invokeMethod(item("renewPairingCode"), "clicked"));
        QTRY_COMPARE(service.invitations, 3);
        QTest::qWait(100);
        shot("pairing-scan-dark");
        service.pendingPhone = {{"requestId","pending"}, {"name","Example phone"}, {"platform","android"}};
        client->refresh();
        QTRY_VERIFY(item("approvePhone") && item("approvePhone")->isVisible());
        QVERIFY(!item("pairingQr")->isVisible());
        QTest::qWait(100);
        shot("pairing-approve");
        QVERIFY(QMetaObject::invokeMethod(item("approvePhone"), "clicked"));
        QTRY_VERIFY(!item("pairingDialog"));
        QVERIFY(item("sidebarSlot")->isVisible());
        QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join('\n')));
    }

    void cleanupTestCase() { engine.reset(); QDBusConnection::sessionBus().unregisterService("org.linkdeck.Service1"); }
};
int main(int argc, char **argv) {
    // Never access the user's Bluetooth devices, daemon, or saved state from a UI test.
    QTemporaryDir directory;
    qputenv("XDG_DATA_HOME", directory.path().toUtf8()); qputenv("XDG_CONFIG_HOME", directory.path().toUtf8());
    qputenv("DBUS_SYSTEM_BUS_ADDRESS", qgetenv("DBUS_SESSION_BUS_ADDRESS"));
    QApplication app(argc, argv); app.setOrganizationName("LinkDeckTest"); app.setApplicationName("ResponsiveLayout");
    UiLayoutTest test; return QTest::qExec(&test, argc, argv);
}
#include "test_ui_layout.moc"
