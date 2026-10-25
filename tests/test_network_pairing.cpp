#include "DesktopIdentity.h"
#include "DeviceRepository.h"
#include "Envelope.h"
#include "NetworkServer.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSignalSpy>
#include <QSslConfiguration>
#include <QSslKey>
#include <QSslSocket>
#include <QTest>
#include <QUuid>

#include <memory>

using namespace linkdeck;

class NetworkPairingTest : public QObject {
    Q_OBJECT

private slots:
    void pairsOnlyAfterDesktopApprovalAndRevokes();
    void rejectsIncorrectToken();
    void shutsDownWithLiveConnection();
};

static void configureClient(QSslSocket &socket, const DesktopIdentity &identity)
{
    QSslConfiguration configuration = QSslConfiguration::defaultConfiguration();
    configuration.setLocalCertificate(QSslCertificate(identity.certificatePem));
    configuration.setPrivateKey(QSslKey(identity.privateKeyPem, QSsl::Ec));
    configuration.setProtocol(QSsl::TlsV1_3);
    // The test checks the exact certificate pin from the invitation before
    // sending any application message, as the Android client must do.
    configuration.setPeerVerifyMode(QSslSocket::VerifyNone);
    socket.setSslConfiguration(configuration);
}

static protocol::Envelope pairingRequest(const QJsonObject &invitation)
{
    protocol::Envelope request;
    request.kind = QStringLiteral("request");
    request.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    request.operation = QStringLiteral("pair.begin");
    request.body = {{QStringLiteral("token"), invitation.value(QStringLiteral("token"))},
        {QStringLiteral("name"), QStringLiteral("Test phone")},
        {QStringLiteral("platform"), QStringLiteral("android")}};
    return request;
}

void NetworkPairingTest::pairsOnlyAfterDesktopApprovalAndRevokes()
{
    DeviceRepository repository(QStringLiteral(":memory:"));
    QVERIFY(repository.isOpen());
    QString error;
    const auto desktop = generateDesktopIdentity(&error);
    const auto phone = generateDesktopIdentity(&error);
    QVERIFY(desktop.has_value());
    QVERIFY(phone.has_value());
    NetworkServer server(&repository);
    QVERIFY2(server.start(*desktop, &error, 0), qPrintable(error));
    const QString invitationText = server.beginPairing(QStringLiteral("127.0.0.1"));
    QVERIFY(!invitationText.isEmpty());
    const QJsonObject invitation = QJsonDocument::fromJson(invitationText.toUtf8()).object();

    QSslSocket client;
    configureClient(client, *phone);
    client.connectToHostEncrypted(QStringLiteral("127.0.0.1"), server.port());
    QTRY_VERIFY_WITH_TIMEOUT(client.isEncrypted(), 5000);
    QCOMPARE(QString::fromLatin1(client.peerCertificate()
        .digest(QCryptographicHash::Sha256).toHex()), desktop->certificateSha256);

    const protocol::Envelope request = pairingRequest(invitation);
    client.write(protocol::encodeFrame(request));
    QTRY_VERIFY_WITH_TIMEOUT(!server.pendingPairing().isEmpty(), 3000);
    QCOMPARE(repository.devices().size(), 0);
    const QString requestId = server.pendingPairing().value(QStringLiteral("requestId")).toString();
    QVERIFY(!server.approvePairing(QStringLiteral("wrong-id")));
    QCOMPARE(repository.devices().size(), 0);
    QVERIFY(server.approvePairing(requestId));
    QTRY_VERIFY_WITH_TIMEOUT(client.bytesAvailable() > 0, 3000);
    protocol::FrameDecoder decoder;
    QVector<protocol::Envelope> received;
    QVERIFY(decoder.feed(client.readAll(), &received, &error));
    QCOMPARE(received.size(), 1);
    QCOMPARE(received.front().kind, QStringLiteral("response"));
    QCOMPARE(received.front().requestId, request.id);
    QCOMPARE(repository.devices().size(), 1);
    const QString deviceId = repository.devices().front().id;
    protocol::Envelope hello;
    hello.kind = QStringLiteral("hello");
    hello.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    hello.body = {{QStringLiteral("deviceId"), deviceId},
        {QStringLiteral("capabilities"),
            QJsonArray{QStringLiteral("notifications.forward")}}};
    client.write(protocol::encodeFrame(hello));
    QTRY_VERIFY_WITH_TIMEOUT(client.bytesAvailable() > 0, 3000);
    received.clear();
    QVERIFY(decoder.feed(client.readAll(), &received, &error));
    QCOMPARE(received.front().kind, QStringLiteral("hello"));
    QVERIFY(server.isConnected(deviceId));

    protocol::Envelope ping;
    ping.kind = QStringLiteral("request");
    ping.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    ping.operation = QStringLiteral("session.ping");
    client.write(protocol::encodeFrame(ping));
    QTRY_VERIFY_WITH_TIMEOUT(client.bytesAvailable() > 0, 3000);
    received.clear();
    QVERIFY(decoder.feed(client.readAll(), &received, &error));
    QCOMPARE(received.front().kind, QStringLiteral("response"));
    QCOMPARE(received.front().requestId, ping.id);

    protocol::Envelope share;
    share.kind = QStringLiteral("request");
    share.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    share.operation = QStringLiteral("share.text");
    share.body = {{QStringLiteral("contentType"), QStringLiteral("text")},
        {QStringLiteral("text"), QStringLiteral("A shared note")}};
    client.write(protocol::encodeFrame(share));
    QTRY_VERIFY_WITH_TIMEOUT(client.bytesAvailable() > 0, 3000);
    received.clear();
    QVERIFY(decoder.feed(client.readAll(), &received, &error));
    QCOMPARE(received.front().requestId, share.id);
    QCOMPARE(repository.sharedItems().size(), 1);

    protocol::Envelope snapshotBegin;
    snapshotBegin.kind = QStringLiteral("request");
    snapshotBegin.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    snapshotBegin.operation = QStringLiteral("notification.snapshot.begin");
    client.write(protocol::encodeFrame(snapshotBegin));
    QTRY_VERIFY_WITH_TIMEOUT(client.bytesAvailable() > 0, 3000);
    received.clear();
    QVERIFY(decoder.feed(client.readAll(), &received, &error));
    QCOMPARE(received.front().kind, QStringLiteral("response"));
    QCOMPARE(received.front().body.value(QStringLiteral("snapshotId")).toString(),
        snapshotBegin.id);

    protocol::Envelope posted;
    posted.kind = QStringLiteral("request");
    posted.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    posted.operation = QStringLiteral("notification.upsert");
    posted.body = {{QStringLiteral("sourceKey"), QStringLiteral("chat-1")},
        {QStringLiteral("packageName"), QStringLiteral("org.example.chat")},
        {QStringLiteral("app"), QStringLiteral("Chat")},
        {QStringLiteral("title"), QStringLiteral("Hello")},
        {QStringLiteral("body"), QStringLiteral("Test body")},
        {QStringLiteral("postedAtMs"), double(QDateTime::currentMSecsSinceEpoch())}};
    client.write(protocol::encodeFrame(posted));
    QTRY_VERIFY_WITH_TIMEOUT(client.bytesAvailable() > 0, 3000);
    received.clear();
    QVERIFY(decoder.feed(client.readAll(), &received, &error));
    QCOMPARE(received.front().kind, QStringLiteral("response"));
    QCOMPARE(repository.notifications().size(), 1);

    protocol::Envelope snapshotEnd;
    snapshotEnd.kind = QStringLiteral("request");
    snapshotEnd.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    snapshotEnd.operation = QStringLiteral("notification.snapshot.end");
    snapshotEnd.body = {{QStringLiteral("snapshotId"), snapshotBegin.id}};
    client.write(protocol::encodeFrame(snapshotEnd));
    QTRY_VERIFY_WITH_TIMEOUT(client.bytesAvailable() > 0, 3000);
    received.clear();
    QVERIFY(decoder.feed(client.readAll(), &received, &error));
    QCOMPARE(received.front().kind, QStringLiteral("response"));
    QVERIFY(repository.notifications().first().removedAt.isEmpty());

    protocol::Envelope removal;
    removal.kind = QStringLiteral("request");
    removal.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    removal.operation = QStringLiteral("notification.remove");
    removal.body = {{QStringLiteral("sourceKey"), QStringLiteral("chat-1")}};
    client.write(protocol::encodeFrame(removal));
    QTRY_VERIFY_WITH_TIMEOUT(client.bytesAvailable() > 0, 3000);
    received.clear();
    QVERIFY(decoder.feed(client.readAll(), &received, &error));
    QCOMPARE(received.front().kind, QStringLiteral("response"));
    QVERIFY(!repository.notifications().first().removedAt.isEmpty());
    client.write(protocol::encodeFrame(share));
    QTRY_VERIFY_WITH_TIMEOUT(client.bytesAvailable() > 0, 3000);
    received.clear();
    QVERIFY(decoder.feed(client.readAll(), &received, &error));
    QCOMPARE(repository.sharedItems().size(), 1);

    QVERIFY(repository.revokeDevice(deviceId));
    server.disconnectDevice(deviceId);
    QTRY_VERIFY_WITH_TIMEOUT(client.state() == QAbstractSocket::UnconnectedState, 3000);
    QCOMPARE(repository.devices().size(), 0);
    QCOMPARE(repository.sharedItems().size(), 0);
    QCOMPARE(repository.notifications().size(), 0);
    QVERIFY(!server.isConnected(deviceId));
}

void NetworkPairingTest::rejectsIncorrectToken()
{
    DeviceRepository repository(QStringLiteral(":memory:"));
    QString error;
    const auto desktop = generateDesktopIdentity(&error);
    const auto phone = generateDesktopIdentity(&error);
    QVERIFY(desktop.has_value());
    QVERIFY(phone.has_value());
    NetworkServer server(&repository);
    QVERIFY(server.start(*desktop, &error, 0));
    const QJsonObject invitation = QJsonDocument::fromJson(
        server.beginPairing(QStringLiteral("127.0.0.1")).toUtf8()).object();
    QSslSocket client;
    configureClient(client, *phone);
    client.connectToHostEncrypted(QStringLiteral("127.0.0.1"), server.port());
    QTRY_VERIFY_WITH_TIMEOUT(client.isEncrypted(), 5000);
    protocol::Envelope request = pairingRequest(invitation);
    request.body.insert(QStringLiteral("token"), QStringLiteral("wrong"));
    client.write(protocol::encodeFrame(request));
    QTRY_VERIFY_WITH_TIMEOUT(client.state() == QAbstractSocket::UnconnectedState, 3000);
    QCOMPARE(repository.devices().size(), 0);
}

void NetworkPairingTest::shutsDownWithLiveConnection()
{
    DeviceRepository repository(QStringLiteral(":memory:"));
    QVERIFY(repository.isOpen());
    QString error;
    const auto desktop = generateDesktopIdentity(&error);
    const auto phone = generateDesktopIdentity(&error);
    QVERIFY(desktop.has_value());
    QVERIFY(phone.has_value());
    auto server = std::make_unique<NetworkServer>(&repository);
    QVERIFY(server->start(*desktop, &error, 0));

    QSslSocket client;
    configureClient(client, *phone);
    client.connectToHostEncrypted(QStringLiteral("127.0.0.1"), server->port());
    QTRY_VERIFY_WITH_TIMEOUT(client.isEncrypted(), 5000);
    // Destroying the server must safely close sockets with live handlers.
    server.reset();
    QTRY_VERIFY_WITH_TIMEOUT(client.state() == QAbstractSocket::UnconnectedState, 3000);
}

QTEST_MAIN(NetworkPairingTest)
#include "test_network_pairing.moc"
