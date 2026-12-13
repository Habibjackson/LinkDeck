#include "CommunicationController.h"
#include <QDBusVirtualObject>
#include <QDBusMetaType>
#include <QDBusVariant>
#include <QDir>
#include <signal.h>
#include <QFile>
#include <QSettings>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
using namespace linkdeck;

class FakePhoneServices final : public QDBusVirtualObject {
    Q_OBJECT
public:
    int dialCount = 0;
    int activateCount = 0;
    bool rejectSco = false;
    bool failConnect = false;
    bool holdConnect = false;
    QDBusMessage pendingConnect;
    bool holdAnswer = false;
    QDBusMessage pendingAnswer;
    int answerCount = 0;
    int hangupCount = 0;
    int pushCount = 0;
    bool gatewayOnline = true;
    bool failTransfer = false;
    bool holdTransfer = false;
    bool mediaConnected = false;
    bool failMediaDisconnect = false;
    bool holdMediaDisconnect = false;
    bool secondPhoneVisible = false;
    QDBusMessage pendingMediaDisconnect;
    QStringList disconnectedPaths;
    QStringList disconnectedProfiles;
    QDBusMessage pendingTransfer;
    QString callState;
    QByteArray submitted;
    QString submittedPath;
    QString introspect(const QString &) const override { return {}; }
    bool handleMessage(const QDBusMessage &message, const QDBusConnection &connection) override {
        const QString path = message.path();
        const QString method = message.member();
        QVariantList result;
        const QString gateway = QStringLiteral("/org/pipewire/Telephony/ag0");
        if (method == QLatin1String("GetManagedObjects")) {
            DBusObjects objects;
            if (path == QLatin1String("/")) {
                objects.insert(QDBusObjectPath(QStringLiteral("/org/bluez/hci0/dev_11_22_33_44_55_66")),
                    {{QStringLiteral("org.bluez.Device1"), {
                        {QStringLiteral("Paired"), true}, {QStringLiteral("Connected"), true},
                        {QStringLiteral("Address"), QStringLiteral("11:22:33:44:55:66")},
                        {QStringLiteral("Alias"), QStringLiteral("Test phone")},
                        {QStringLiteral("UUIDs"), QStringList{QStringLiteral("0000111f-0000-1000-8000-00805f9b34fb"),
                            QStringLiteral("00001132-0000-1000-8000-00805f9b34fb"),
                            QStringLiteral("0000110a-0000-1000-8000-00805f9b34fb")}}}}});
                const auto media = [](const QString &device, const QString &uuid) {
                    return DBusInterfaces{{QStringLiteral("org.bluez.MediaTransport1"), {
                        {QStringLiteral("Device"), QVariant::fromValue(QDBusObjectPath(device))},
                        {QStringLiteral("UUID"), uuid}, {QStringLiteral("State"), QStringLiteral("active")}}}};
                };
                const QString phone = QStringLiteral("/org/bluez/hci0/dev_11_22_33_44_55_66");
                if (mediaConnected) objects.insert(QDBusObjectPath(phone + QStringLiteral("/fd0")),
                    media(phone, QStringLiteral("0000110b-0000-1000-8000-00805f9b34fb")));
                // Neither the phone's call transport nor another device's music may be disconnected.
                objects.insert(QDBusObjectPath(phone + QStringLiteral("/sco")),
                    media(phone, QStringLiteral("0000111f-0000-1000-8000-00805f9b34fb")));
                const QString other = QStringLiteral("/org/bluez/hci0/dev_AA_BB_CC_DD_EE_FF");
                objects.insert(QDBusObjectPath(other + QStringLiteral("/fd0")),
                    media(other, QStringLiteral("0000110b-0000-1000-8000-00805f9b34fb")));
                if (secondPhoneVisible) objects.insert(QDBusObjectPath(QStringLiteral("/org/bluez/hci0/dev_77_88_99_00_11_22")),
                    {{QStringLiteral("org.bluez.Device1"), {
                        {QStringLiteral("Paired"), true}, {QStringLiteral("Connected"), true},
                        {QStringLiteral("Address"), QStringLiteral("77:88:99:00:11:22")},
                        {QStringLiteral("Alias"), QStringLiteral("Second phone")},
                        {QStringLiteral("UUIDs"), QStringList{QStringLiteral("0000111f-0000-1000-8000-00805f9b34fb")}}}}});
            } else if (path == QLatin1String("/org/pipewire/Telephony") && gatewayOnline) {
                objects.insert(QDBusObjectPath(gateway), {{QStringLiteral("org.pipewire.Telephony.AudioGateway1"),
                    {{QStringLiteral("Address"), QStringLiteral("11:22:33:44:55:66")}}}});
            } else if (path == gateway && !callState.isEmpty()) {
                objects.insert(QDBusObjectPath(gateway + QStringLiteral("/call0")),
                    {{QStringLiteral("org.pipewire.Telephony.Call1"), {{QStringLiteral("State"), callState},
                        {QStringLiteral("LineIdentification"), QStringLiteral("+15550101234")}}}});
            }
            result = {QVariant::fromValue(objects)};
        } else if (method == QLatin1String("Dial")) {
            ++dialCount;
            callState = QStringLiteral("dialing");
        } else if (method == QLatin1String("ConnectProfile")) {
            if (failConnect) {
                connection.send(message.createErrorReply(QStringLiteral("org.bluez.Error.Failed"), QStringLiteral("Test connection failure")));
                return true;
            }
            if (holdConnect) { pendingConnect = message; return true; }
            gatewayOnline = true;
        } else if (method == QLatin1String("DisconnectProfile")) {
            disconnectedPaths.append(path);
            disconnectedProfiles.append(message.arguments().first().toString());
            if (holdMediaDisconnect) { pendingMediaDisconnect = message; return true; }
            if (failMediaDisconnect) {
                connection.send(message.createErrorReply(QStringLiteral("org.bluez.Error.Failed"), QStringLiteral("Test media disconnect failure")));
                return true;
            }
            mediaConnected = false;
        } else if (method == QLatin1String("Activate")) {
            ++activateCount;
        } else if (method == QLatin1String("Set")) {
            rejectSco = qdbus_cast<QDBusVariant>(message.arguments().at(2)).variant().toBool();
        } else if (method == QLatin1String("Get")) {
            result = {QVariant::fromValue(QDBusVariant(QStringLiteral("idle")))};
        } else if (method == QLatin1String("PhoneContactForNumber")) {
            result = {QVariantMap{{QStringLiteral("name"), QStringLiteral("Test caller")},
                {QStringLiteral("photoUrl"), QStringLiteral("data:image/png;base64,dGVzdA==")}}};
        } else if (method == QLatin1String("Answer")) {
            ++answerCount;
            if (holdAnswer) { pendingAnswer = message; return true; }
            // A held call verifies command handling without opening real audio devices.
            callState = QStringLiteral("held");
        } else if (method == QLatin1String("Hangup")) {
            ++hangupCount; callState.clear();
        } else if (method == QLatin1String("CreateSession")) {
            result = {QVariant::fromValue(QDBusObjectPath(QStringLiteral("/org/bluez/obex/client/session0")))};
        } else if (method == QLatin1String("PushMessage")) {
            ++pushCount;
            submittedPath = message.arguments().first().toString();
            QFile file(submittedPath);
            if (!file.open(QIODevice::ReadOnly)) return false;
            submitted = file.readAll();
            result = {QVariant::fromValue(QDBusObjectPath(QStringLiteral("/org/bluez/obex/client/session0/transfer0"))),
                QVariantMap{{QStringLiteral("Status"), QStringLiteral("queued")}}};
        } else if (method == QLatin1String("GetAll")) {
            if (holdTransfer) { pendingTransfer = message; return true; }
            result = {QVariantMap{{QStringLiteral("Status"), failTransfer ? QStringLiteral("error") : QStringLiteral("complete")}}};
        } else if (method != QLatin1String("SetFolder") && method != QLatin1String("RemoveSession")
            && method != QLatin1String("ConnectProfile")) return false;
        connection.send(message.createReply(result));
        return true;
    }
};
class CommunicationControllerTest final : public QObject {
    Q_OBJECT
private slots:
    void keepsMediaOnSelectedPhoneAcrossReconnects() {
        QTemporaryDir config;
        QVERIFY(config.isValid());
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, config.path());
        QCoreApplication::setOrganizationName(QStringLiteral("LinkDeckTests"));
        QCoreApplication::setApplicationName(QStringLiteral("MediaAudio"));
        qDBusRegisterMetaType<DBusInterfaces>();
        qDBusRegisterMetaType<DBusObjects>();
        const QString address = QString::fromLocal8Bit(qgetenv("DBUS_SESSION_BUS_ADDRESS"));
        auto server = QDBusConnection::connectToBus(address, QStringLiteral("fake-media-services"));
        auto client = QDBusConnection::connectToBus(address, QStringLiteral("media-client"));
        QVERIFY(server.isConnected()); QVERIFY(client.isConnected());
        FakePhoneServices fake;
        fake.mediaConnected = true;
        QVERIFY(server.registerVirtualObject(QStringLiteral("/"), &fake, QDBusConnection::SubPath));
        QVERIFY(server.registerService(QStringLiteral("org.bluez")));
        QVERIFY(server.registerService(QStringLiteral("org.pipewire.Telephony")));
        const auto announceMedia = [&]() {
            auto added = QDBusMessage::createSignal(QStringLiteral("/"),
                QStringLiteral("org.freedesktop.DBus.ObjectManager"), QStringLiteral("InterfacesAdded"));
            added.setArguments({QVariant::fromValue(QDBusObjectPath(QStringLiteral("/org/bluez/hci0/dev_11_22_33_44_55_66/fd0"))),
                QVariant::fromValue(DBusInterfaces{{QStringLiteral("org.bluez.MediaTransport1"), {}}})});
            return server.send(added);
        };
        {
            CommunicationController controller(client, client);
            QTRY_COMPARE(fake.disconnectedProfiles.size(), 1);
            QTRY_VERIFY(controller.callReady());
            QTRY_VERIFY(controller.mediaAudioStatus().isEmpty());
            QVERIFY(!fake.mediaConnected);
            QCOMPARE(fake.disconnectedPaths.first(), QStringLiteral("/org/bluez/hci0/dev_11_22_33_44_55_66"));
            QCOMPARE(fake.disconnectedProfiles.first(), QStringLiteral("0000110a-0000-1000-8000-00805f9b34fb"));
            controller.refresh();
            QTest::qWait(100);
            QCOMPARE(fake.disconnectedProfiles.size(), 1);
            // A reconnect is handled from the BlueZ signal, without waiting for the 3 s poll.
            fake.mediaConnected = true;
            QVERIFY(announceMedia());
            QTRY_COMPARE_WITH_TIMEOUT(fake.disconnectedProfiles.size(), 2, 1500);
            QTRY_VERIFY(controller.mediaAudioStatus().isEmpty());
            QVERIFY(controller.callReady());
            QCOMPARE(fake.activateCount, 0); // Idle checks never open the microphone/call transport.
            // Show useful recovery guidance and bound retries if the profile refuses to disconnect.
            fake.failMediaDisconnect = true;
            fake.mediaConnected = true;
            QVERIFY(announceMedia());
            QTRY_COMPARE(fake.disconnectedProfiles.size(), 3);
            QTRY_VERIFY(controller.mediaAudioStatus().contains(QStringLiteral("Keep Calls enabled")));
            controller.refresh();
            QVERIFY(announceMedia());
            QTest::qWait(200);
            QCOMPARE(fake.disconnectedProfiles.size(), 3);
            fake.failMediaDisconnect = false;
            QTRY_COMPARE_WITH_TIMEOUT(fake.disconnectedProfiles.size(), 4, 9000);
            QTRY_VERIFY(controller.mediaAudioStatus().isEmpty());
            // A late failure from the old selected phone must not affect the new phone's UI.
            fake.holdMediaDisconnect = true;
            fake.mediaConnected = true;
            fake.secondPhoneVisible = true;
            QVERIFY(announceMedia());
            QTRY_COMPARE(fake.disconnectedProfiles.size(), 5);
            QTRY_COMPARE(controller.phones().size(), 2);
            controller.selectPhone(QStringLiteral("77:88:99:00:11:22"));
            QCOMPARE(controller.phoneAddress(), QStringLiteral("77:88:99:00:11:22"));
            QVERIFY(server.send(fake.pendingMediaDisconnect.createErrorReply(
                QStringLiteral("org.bluez.Error.Failed"), QStringLiteral("Late disconnect failure"))));
            QTest::qWait(150);
            QVERIFY(controller.mediaAudioStatus().isEmpty());
            QCOMPARE(fake.disconnectedProfiles.size(), 5);
            QCOMPARE(fake.disconnectedProfiles.removeDuplicates(), 4);
            QCOMPARE(fake.disconnectedPaths.removeDuplicates(), 4);
        }
        server.unregisterService(QStringLiteral("org.bluez"));
        server.unregisterService(QStringLiteral("org.pipewire.Telephony"));
        server.unregisterObject(QStringLiteral("/"));
    }
    void handlesRealDbusContractsWithoutCallingOrSending() {
        QTemporaryDir config;
        QVERIFY(config.isValid());
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, config.path());
        QCoreApplication::setOrganizationName(QStringLiteral("LinkDeckTests"));
        QCoreApplication::setApplicationName(QStringLiteral("Communication"));
        qDBusRegisterMetaType<DBusInterfaces>();
        qDBusRegisterMetaType<DBusObjects>();
        const QString address = QString::fromLocal8Bit(qgetenv("DBUS_SESSION_BUS_ADDRESS"));
        auto server = QDBusConnection::connectToBus(address, QStringLiteral("fake-phone-services"));
        auto client = QDBusConnection::connectToBus(address, QStringLiteral("phone-client"));
        QVERIFY(server.isConnected()); QVERIFY(client.isConnected());
        FakePhoneServices fake;
        QVERIFY(server.registerVirtualObject(QStringLiteral("/"), &fake, QDBusConnection::SubPath));
        for (const auto &name : {QStringLiteral("org.bluez"), QStringLiteral("org.bluez.obex"), QStringLiteral("org.pipewire.Telephony"), QStringLiteral("org.linkdeck.Service1")})
            QVERIFY(server.registerService(name));
        // Fake executables isolate all audio routing from the host microphone.
        QTemporaryDir audio;
        QVERIFY(audio.isValid());
        const QByteArray oldPath = qgetenv("PATH");
        auto script = [&](const QString &name, const QByteArray &body) {
            QFile file(audio.filePath(name));
            if (!file.open(QIODevice::WriteOnly)) return false;
            file.write(body); file.close();
            return file.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
        };
        QVERIFY(script(QStringLiteral("pw-dump"), R"(#!/usr/bin/python3
import json
from pathlib import Path
level = Path(__file__).with_name('level')
def stream(node, role, volume, kind="Stream/Output/Audio"):
    return {"id": node, "info": {"state":"running", "props": {"object.serial":node+100,
        "media.class":kind, "media.role":role}, "params":{"Props":[{"volume":volume}]}}}
graph = json.loads('[{"id":10,"info":{"props":{"api.bluez5.address":"11:22:33:44:55:66"}}},{"id":11,"info":{"props":{"device.id":10,"api.bluez5.profile":"headset-audio-gateway","media.class":"Audio/Source","node.name":"test-phone-source"}}},{"id":12,"info":{"props":{"device.id":"10","api.bluez5.profile":"headset-audio-gateway","media.class":"Audio/Sink","node.name":"test-phone-sink"}}},{"id":13,"info":{"props":{"device.id":10,"api.bluez5.profile":"a2dp-source","media.class":"Audio/Source","node.name":"phone-media-source"}}},{"id":14,"info":{"props":{"device.id":10,"api.bluez5.profile":"a2dp-sink","media.class":"Audio/Sink","node.name":"phone-media-sink"}}},{"id":15,"info":{"props":{"device.id":99,"api.bluez5.profile":"headset-audio-gateway","media.class":"Audio/Source","node.name":"other-phone-source"}}},{"metadata":[{"key":"default.audio.source","value":{"name":"test-pc-source"}},{"key":"default.audio.sink","value":{"name":"test-pc-sink"}}]}]')
graph += [stream(31, "Music", float(level.read_text()) if level.exists() else 0.8),
    stream(32, "Communication", 1), stream(33, "Alarm", 1),
    stream(34, "Music", 1, "Audio/Sink"), stream(35, "Music", 1, "Stream/Input/Audio")]
print(json.dumps(graph))
)"));
        QVERIFY(script(QStringLiteral("pw-loopback"), R"(#!/usr/bin/python3
import os, sys, time
from pathlib import Path
Path(__file__).with_name(sys.argv[2]+'.args').write_text('\n'.join(sys.argv[1:]))
Path(__file__).with_name(sys.argv[2]+'.pid').write_text(str(os.getpid()))
while True: time.sleep(.1)
)"));
        QVERIFY(script(QStringLiteral("pw-cli"), R"(#!/usr/bin/python3
import sys
from pathlib import Path
if sys.argv[1] == "set-param":
    Path(__file__).with_name("level").write_text(sys.argv[4].split()[2])
with Path(__file__).with_name('release.log').open('a') as f: f.write(' '.join(sys.argv[1:])+'\n')
)"));
        qputenv("PATH", audio.path().toUtf8() + ':' + oldPath);
        auto audioPid = [&](const QString &name) {
            QFile file(audio.filePath(QStringLiteral("linkdeck-call-") + name + QStringLiteral(".pid")));
            if (!file.open(QIODevice::ReadOnly)) return 0;
            return file.readAll().toInt();
        };
        {
            CommunicationController controller(client, client);
            QTRY_COMPARE(controller.phones().size(), 1);
            QTRY_COMPARE(controller.phoneAddress(), QStringLiteral("11:22:33:44:55:66"));
            controller.refresh();
            QTRY_VERIFY(controller.callReady());
            fake.gatewayOnline = false; controller.refresh();
            QTRY_VERIFY(!controller.callReady());
            fake.failConnect = true;
            controller.dial(QStringLiteral("123"));
            QTRY_VERIFY(!controller.callBusy());
            QVERIFY(controller.pendingCall().isEmpty());
            QVERIFY(controller.callError());
            QCOMPARE(fake.dialCount, 0);
            fake.failConnect = false;
            fake.holdConnect = true;
            controller.dial(QStringLiteral("123"));
            QTRY_COMPARE(fake.pendingConnect.type(), QDBusMessage::MethodCallMessage);
            QVERIFY(!controller.pendingCall().isEmpty());
            controller.cancelPendingCall();
            fake.gatewayOnline = true;
            QVERIFY(server.send(fake.pendingConnect.createReply()));
            QTRY_VERIFY(!controller.callBusy());
            controller.refresh();
            QTRY_VERIFY(controller.callReady());
            QCOMPARE(fake.dialCount, 0);
            fake.holdConnect = false;
            fake.gatewayOnline = false; controller.refresh();
            QTRY_VERIFY(!controller.callReady());
            controller.dial(QStringLiteral("*123#"));
            QCOMPARE(fake.dialCount, 0);
            controller.dial(QStringLiteral("+1 (555) 010-1234"));
            controller.dial(QStringLiteral("+15550109999"));
            QTRY_COMPARE(fake.dialCount, 1);
            QTRY_COMPARE(controller.calls().size(), 1);
            QTRY_VERIFY(!controller.callBusy());
            QCOMPARE(controller.calls().first().toMap().value(QStringLiteral("state")).toString(), QStringLiteral("dialing"));
            QTRY_COMPARE(controller.calls().first().toMap().value(QStringLiteral("name")).toString(), QStringLiteral("Test caller"));
            QCOMPARE(controller.calls().first().toMap().value(QStringLiteral("photoUrl")).toString(), QStringLiteral("data:image/png;base64,dGVzdA=="));
            QVERIFY(controller.pendingCall().isEmpty());
            controller.hangup(QStringLiteral("/not/a/known/call"));
            QCOMPARE(fake.hangupCount, 0);
            controller.hangup(QStringLiteral("/org/pipewire/Telephony/ag0/call0"));
            QTRY_COMPARE(fake.hangupCount, 1);
            QTRY_VERIFY(controller.calls().isEmpty());
            fake.callState = QStringLiteral("incoming"); controller.refresh();
            QTRY_COMPARE(controller.calls().size(), 1);
            controller.answer(QStringLiteral("/org/pipewire/Telephony/ag0/call0"));
            QTRY_COMPARE(fake.answerCount, 1);
            QTRY_VERIFY(!controller.callBusy());
            fake.callState = QStringLiteral("active"); controller.refresh();
            QTRY_VERIFY(audioPid(QStringLiteral("microphone")) > 0);
            QTRY_VERIFY(audioPid(QStringLiteral("speaker")) > 0);
            const auto level = [&]() {
                QFile value(audio.filePath("level"));
                return value.open(QIODevice::ReadOnly) ? value.readAll().toDouble() : -1.0;
            };
            QVERIFY(controller.reduceOtherSounds());
            QTRY_COMPARE(level(), 0.2);
            controller.setReduceOtherSounds(false);
            QTRY_COMPARE(level(), 0.8);
            controller.setReduceOtherSounds(true);
            QTRY_COMPARE(level(), 0.2);
            const int micPid = audioPid(QStringLiteral("microphone"));
            const int speakerPid = audioPid(QStringLiteral("speaker"));
            for (const auto &route : {QStringLiteral("speaker"), QStringLiteral("microphone")}) {
                QFile args(audio.filePath(QStringLiteral("linkdeck-call-") + route + QStringLiteral(".args")));
                QVERIFY(args.open(QIODevice::ReadOnly));
                const auto arguments = args.readAll();
                QVERIFY(arguments.contains(route == QLatin1String("speaker") ? "test-phone-source" : "test-phone-sink"));
                QVERIFY(!arguments.contains("phone-media"));
                QVERIFY(!arguments.contains("other-phone"));
                QCOMPARE(arguments.count("node.dont-fallback = true"), 2);
                QCOMPARE(arguments.count("node.dont-reconnect = true"), 2);
            }
            QCOMPARE(::kill(micPid, 0), 0);
            QVERIFY(controller.calls().first().toMap().value(QStringLiteral("connectedAt")).toLongLong() > 0);
            controller.setMicrophoneMuted(true);
            QVERIFY(controller.microphoneMuted());
            QTRY_VERIFY(::kill(micPid, 0) != 0);
            QCOMPARE(::kill(speakerPid, 0), 0);
            QVERIFY(controller.audioEnabled());
            controller.setMicrophoneMuted(false);
            QTRY_VERIFY(audioPid(QStringLiteral("microphone")) != micPid);
            QVERIFY(!controller.microphoneMuted());
            controller.setComputerAudio(false);
            QTRY_VERIFY(!controller.audioSwitching());
            QVERIFY(fake.rejectSco);
            QTRY_COMPARE(level(), 0.8);
            QVERIFY(!controller.audioEnabled());
            QTRY_VERIFY(::kill(speakerPid, 0) != 0);
            QCOMPARE(controller.calls().size(), 1);
            QFile releases(audio.filePath(QStringLiteral("release.log")));
            QVERIFY(releases.open(QIODevice::ReadOnly));
            const auto releasedNodes = releases.readAll();
            QVERIFY(releasedNodes.contains("send-command 11 Suspend"));
            QVERIFY(releasedNodes.contains("send-command 12 Suspend"));
            QCOMPARE(releasedNodes.count("Suspend"), 2);
            QCOMPARE(releasedNodes.count("set-param"), 4);
            QCOMPARE(releasedNodes.count("set-param 31 Props"), 4);
            controller.setComputerAudio(true);
            QTRY_VERIFY(!controller.audioSwitching());
            QTRY_VERIFY(audioPid(QStringLiteral("speaker")) != speakerPid);
            QVERIFY(!fake.rejectSco);
            QVERIFY(controller.audioEnabled());
            QTRY_COMPARE(level(), 0.2);
            QFile volume(audio.filePath("level"));
            QVERIFY(volume.open(QIODevice::WriteOnly));
            volume.write("0.6");
            volume.close();
            controller.setReduceOtherSounds(false);
            QTest::qWait(250);
            QCOMPARE(level(), 0.6);
            controller.connectMessages();
            QTRY_VERIFY(controller.messageReady() && !controller.messageBusy());
            QSignalSpy submitted(&controller, &CommunicationController::messageSubmitted);
            controller.sendMessage(QStringLiteral("+15550101234"), QStringLiteral("Test message"));
            controller.sendMessage(QStringLiteral("+15550101234"), QStringLiteral("Duplicate"));
            QTRY_COMPARE(submitted.size(), 1);
            QCOMPARE(fake.pushCount, 1);
            QVERIFY(fake.submitted.contains("TEL:+15550101234\r\n"));
            QVERIFY(fake.submitted.contains("Test message"));
            QVERIFY(!QFile::exists(fake.submittedPath));
            fake.failTransfer = true;
            controller.sendMessage(QStringLiteral("+15550101234"), QStringLiteral("Failed message"));
            QTRY_COMPARE(fake.pushCount, 2);
            QTRY_VERIFY(!controller.messageBusy());
            QCOMPARE(submitted.size(), 1);
            QVERIFY(!QFile::exists(fake.submittedPath));
            fake.failTransfer = false;
            fake.holdTransfer = true;
            controller.sendMessage(QStringLiteral("+15550101234"), QStringLiteral("Connection lost"));
            QTRY_COMPARE(fake.pushCount, 3);
            QTRY_COMPARE(fake.pendingTransfer.type(), QDBusMessage::MethodCallMessage);
            auto removed = QDBusMessage::createSignal(QStringLiteral("/org/bluez/obex"),
                QStringLiteral("org.freedesktop.DBus.ObjectManager"), QStringLiteral("InterfacesRemoved"));
            removed.setArguments({QVariant::fromValue(QDBusObjectPath(QStringLiteral("/org/bluez/obex/client/session0"))),
                QStringList{QStringLiteral("org.bluez.obex.MessageAccess1")}});
            QVERIFY(server.send(removed));
            QTRY_VERIFY(!controller.messageReady() && !controller.messageBusy());
            QVERIFY(!QFile::exists(fake.submittedPath));
            // A late transfer response must not report success for the lost session.
            QVERIFY(server.send(fake.pendingTransfer.createReply(QVariantList{
                QVariantMap{{QStringLiteral("Status"), QStringLiteral("complete")}}})));
            QTest::qWait(100);
            QCOMPARE(submitted.size(), 1);
            controller.setMicrophoneMuted(true);
            controller.setComputerAudio(false);
            QTRY_VERIFY(fake.rejectSco && !controller.audioSwitching());
            fake.holdAnswer = true;
            controller.answer(QStringLiteral("/org/pipewire/Telephony/ag0/call0"));
            QTRY_COMPARE(fake.pendingAnswer.type(), QDBusMessage::MethodCallMessage);
            fake.gatewayOnline = false; controller.refresh();
            QTRY_VERIFY(!controller.callReady());
            QTRY_VERIFY(!fake.rejectSco);
            QVERIFY(!controller.microphoneMuted());
            QVERIFY(controller.calls().isEmpty());
            QVERIFY(!controller.audioEnabled());
            QVERIFY(server.send(fake.pendingAnswer.createReply()));
            QTest::qWait(100);
            QVERIFY(!controller.audioEnabled());
            QVERIFY(!controller.callBusy());
        }
        qputenv("PATH", oldPath);
        for (const auto &name : {QStringLiteral("org.bluez"), QStringLiteral("org.bluez.obex"), QStringLiteral("org.pipewire.Telephony"), QStringLiteral("org.linkdeck.Service1")})
            server.unregisterService(name);
        server.unregisterObject(QStringLiteral("/"));
    }
};
QTEST_GUILESS_MAIN(CommunicationControllerTest)
#include "test_communication_controller.moc"
