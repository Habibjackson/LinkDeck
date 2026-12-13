#include "DesktopIdentity.h"
#include "DeviceRepository.h"
#include "Envelope.h"
#include "NetworkServer.h"

#include <QCryptographicHash>
#include <QDate>
#include <QDateTime>
#include <QDir>
#include <QJsonArray>
#include <QJsonDocument>
#include <QBuffer>
#include <QImage>
#include <QSignalSpy>
#include <QSslConfiguration>
#include <QSslKey>
#include <QSslSocket>
#include <QTest>
#include <QTemporaryDir>
#include <QFile>
#include <QFileInfo>
#include <QUuid>
#include <QUrl>
#include <QtEndian>

#include <memory>

using namespace linkdeck;

class NetworkPairingTest : public QObject {
    Q_OBJECT

private slots:
    void pairsOnlyAfterDesktopApprovalAndRevokes();
    void rejectsIncorrectToken();
    void manualCodeSharesTheInvitationAndRequiresApproval();
    void rePairsAlreadyTrustedPhoneWithFreshInvitation();
    void importsAuthorizedMediaAndRejectsDuplicate();
    void acceptsOnlyBoundedSelectedMediaMetadata();
    void importsOnlyRequestedSelectedOriginal();
    void previewsOnlyRequestedSelectedImageWithoutImport();
    void outgoingFileIsDeviceScopedAndStreamsFromOffset();
    void shutsDownWithLiveConnection();
    void phoneControlsRequireFreshAuthorizedStatus();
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
    const auto first = QJsonDocument::fromJson(server.beginPairing("127.0.0.1").toUtf8()).object();
    const auto firstToken = first.value("token").toString();
    QVERIFY(server.cancelInvitation(firstToken));
    QVERIFY(!server.cancelInvitation(firstToken));
    const QString invitationText = server.beginPairing(QStringLiteral("127.0.0.1"));
    QVERIFY(!server.cancelInvitation(firstToken));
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
            QJsonArray{QStringLiteral("notifications.forward"),
                QStringLiteral("transfer.send"), QStringLiteral("share.receive"), QStringLiteral("clipboard.exchange"),
                QStringLiteral("people.contacts"), QStringLiteral("people.calls")}}};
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

    protocol::Envelope contactsBegin;
    contactsBegin.kind = QStringLiteral("request");
    contactsBegin.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    contactsBegin.operation = QStringLiteral("people.contacts.begin");
    client.write(protocol::encodeFrame(contactsBegin));
    QTRY_VERIFY_WITH_TIMEOUT(client.bytesAvailable() > 0, 3000);
    received.clear();
    QVERIFY(decoder.feed(client.readAll(), &received, &error));
    QCOMPARE(received.front().kind, QStringLiteral("response"));
    const QString contactsSnapshot = received.front().body.value(
        QStringLiteral("snapshotId")).toString();
    QVERIFY(!contactsSnapshot.isEmpty());

    QImage contactPhoto(192, 192, QImage::Format_ARGB32);
    contactPhoto.fill(Qt::blue);
    QByteArray contactPng;
    QBuffer contactBuffer(&contactPng);
    QVERIFY(contactBuffer.open(QIODevice::WriteOnly));
    QVERIFY(contactPhoto.save(&contactBuffer, "PNG"));
    protocol::Envelope contactsBatch;
    contactsBatch.kind = QStringLiteral("request");
    contactsBatch.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    contactsBatch.operation = QStringLiteral("people.contacts.batch");
    contactsBatch.body = {{QStringLiteral("snapshotId"), contactsSnapshot},
        {QStringLiteral("items"), QJsonArray{QJsonObject{
            {QStringLiteral("id"), QStringLiteral("7")},
            {QStringLiteral("name"), QStringLiteral("Alice")},
            {QStringLiteral("photoPng"), QString::fromLatin1(contactPng.toBase64())},
            {QStringLiteral("numbers"), QJsonArray{QStringLiteral("123")}},
        }}}};
    client.write(protocol::encodeFrame(contactsBatch));
    QTRY_VERIFY_WITH_TIMEOUT(client.bytesAvailable() > 0, 3000);
    received.clear();
    QVERIFY(decoder.feed(client.readAll(), &received, &error));
    QCOMPARE(received.front().kind, QStringLiteral("response"));

    QCOMPARE(repository.phoneContacts(0, 100).first().photoPng, contactPng);
    // Invalid/oversized optional thumbnails must not replace an accepted contact.
    for (const QJsonValue &invalidPhoto : {QJsonValue(QStringLiteral("not-base64!")),
            QJsonValue(42), QJsonValue(QString(43693, QLatin1Char('A')))}) {
        auto invalid = contactsBatch;
        invalid.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
        auto item = contactsBatch.body.value(QStringLiteral("items")).toArray().first().toObject();
        item.insert(QStringLiteral("photoPng"), invalidPhoto);
        invalid.body.insert(QStringLiteral("items"), QJsonArray{item});
        client.write(protocol::encodeFrame(invalid));
        QTRY_VERIFY_WITH_TIMEOUT(client.bytesAvailable() > 0, 3000);
        received.clear();
        QVERIFY(decoder.feed(client.readAll(), &received, &error));
        QCOMPARE(received.front().kind, QStringLiteral("error"));
        QCOMPARE(repository.phoneContacts(0, 100).first().photoPng, contactPng);
    }

    protocol::Envelope contactsEnd;
    contactsEnd.kind = QStringLiteral("request");
    contactsEnd.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    contactsEnd.operation = QStringLiteral("people.contacts.end");
    contactsEnd.body = {{QStringLiteral("snapshotId"), contactsSnapshot}};
    client.write(protocol::encodeFrame(contactsEnd));
    QTRY_VERIFY_WITH_TIMEOUT(client.bytesAvailable() > 0, 3000);
    received.clear();
    QVERIFY(decoder.feed(client.readAll(), &received, &error));
    QCOMPARE(received.front().kind, QStringLiteral("response"));
    QCOMPARE(repository.phoneContacts(0, 100).size(), 1);
    QCOMPARE(repository.phoneContacts(0, 100).first().name,
        QStringLiteral("Alice"));

    protocol::Envelope recentCalls;
    recentCalls.kind = QStringLiteral("request");
    recentCalls.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    recentCalls.operation = QStringLiteral("people.calls.replace");
    recentCalls.body = {{QStringLiteral("items"), QJsonArray{QJsonObject{
        {QStringLiteral("id"), QStringLiteral("5")},
        {QStringLiteral("name"), QStringLiteral("Alice")},
        {QStringLiteral("number"), QStringLiteral("123")},
        {QStringLiteral("type"), QStringLiteral("missed")},
        {QStringLiteral("atMs"), 1000.0},
    }}}};
    client.write(protocol::encodeFrame(recentCalls));
    QTRY_VERIFY_WITH_TIMEOUT(client.bytesAvailable() > 0, 3000);
    received.clear();
    QVERIFY(decoder.feed(client.readAll(), &received, &error));
    QCOMPARE(received.front().kind, QStringLiteral("response"));
    QCOMPARE(repository.recentPhoneCalls().size(), 1);
    QCOMPARE(repository.recentPhoneCalls().first().type,
        QStringLiteral("missed"));

    auto exchangeClip = [&](QJsonObject body, const QString &kind) {
        protocol::Envelope clip;
        clip.kind = "request";
        clip.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
        clip.operation = "clipboard.exchange";
        clip.body = body;
        client.write(protocol::encodeFrame(clip));
        QTRY_VERIFY_WITH_TIMEOUT(client.bytesAvailable() > 0, 3000);
        received.clear();
        QVERIFY(decoder.feed(client.readAll(), &received, &error));
        QCOMPARE(received.size(), 1);
        QCOMPARE(received.front().kind, kind);
        QCOMPARE(received.front().requestId, clip.id);
    };
    exchangeClip({}, "error");
    QVERIFY(server.clipboardExchange("unknown", "session", "start", {}).isEmpty());
    QVERIFY(server.clipboardExchange(deviceId, "session", "start", {}).value("active").toBool());
    exchangeClip({{"text", "before consent"}}, "error");
    exchangeClip({}, "response");
    QVERIFY(server.clipboardExchange(deviceId, "session", "poll", "from PC").value("connected").toBool());
    exchangeClip({}, "response");
    QCOMPARE(received.first().body.value("text").toString(), "from PC");
    exchangeClip({{"text", QString(8193, QChar(0xe9))}}, "error");
    exchangeClip({{"text", "from phone"}}, "response");
    QCOMPARE(server.clipboardExchange(deviceId, "session", "poll", {}).value("text").toString(), "from phone");
    QVERIFY(server.clipboardExchange(deviceId, "session", "poll", {}).value("text").toString().isEmpty());
    QVERIFY(repository.sharedItems().isEmpty());
    server.clipboardExchange(deviceId, "session", "stop", {});
    server.clipboardExchange(deviceId, "next", "start", {});
    exchangeClip({}, "error"); // The previous connection cannot silently rejoin.
    server.clipboardExchange(deviceId, "next", "stop", {});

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

    const QString outgoingId = QUuid::createUuid().toString(QUuid::WithoutBraces);
    QVERIFY(repository.queueOutgoingShare({outgoingId, deviceId,
        QStringLiteral("text"), QStringLiteral("From desktop"), {}}));
    protocol::Envelope listShares;
    listShares.kind = QStringLiteral("request");
    listShares.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    listShares.operation = QStringLiteral("share.outgoing.list");
    client.write(protocol::encodeFrame(listShares));
    QTRY_VERIFY_WITH_TIMEOUT(client.bytesAvailable() > 0, 3000);
    received.clear();
    QVERIFY(decoder.feed(client.readAll(), &received, &error));
    QCOMPARE(received.front().kind, QStringLiteral("response"));
    const QJsonArray outgoing = received.front().body.value(QStringLiteral("items")).toArray();
    QCOMPARE(outgoing.size(), 1);
    QCOMPARE(outgoing.at(0).toObject().value(QStringLiteral("text")).toString(),
        QStringLiteral("From desktop"));
    protocol::Envelope acknowledge;
    acknowledge.kind = QStringLiteral("request");
    acknowledge.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    acknowledge.operation = QStringLiteral("share.outgoing.ack");
    acknowledge.body = {{QStringLiteral("itemId"), outgoingId}};
    client.write(protocol::encodeFrame(acknowledge));
    QTRY_VERIFY_WITH_TIMEOUT(client.bytesAvailable() > 0, 3000);
    received.clear();
    QVERIFY(decoder.feed(client.readAll(), &received, &error));
    QCOMPARE(received.front().kind, QStringLiteral("response"));
    QVERIFY(repository.outgoingShares(deviceId).isEmpty());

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

    QImage appIcon(64, 64, QImage::Format_ARGB32);
    appIcon.fill(Qt::blue);
    QByteArray iconPng;
    QBuffer iconBuffer(&iconPng);
    QVERIFY(iconBuffer.open(QIODevice::WriteOnly));
    QVERIFY(appIcon.save(&iconBuffer, "PNG"));
    QSignalSpy alertSpy(&server, &NetworkServer::notificationArrived);
    protocol::Envelope posted;
    posted.kind = QStringLiteral("request");
    posted.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    posted.operation = QStringLiteral("notification.upsert");
    posted.body = {{QStringLiteral("sourceKey"), QStringLiteral("chat-1")},
        {QStringLiteral("packageName"), QStringLiteral("org.example.chat")},
        {QStringLiteral("app"), QStringLiteral("Chat")},
        {QStringLiteral("title"), QStringLiteral("Hello")},
        {QStringLiteral("body"), QStringLiteral("Test body")},
        {QStringLiteral("appIconPng"), QString::fromLatin1(iconPng.toBase64())},
        {QStringLiteral("postedAtMs"), double(QDateTime::currentMSecsSinceEpoch())}};
    client.write(protocol::encodeFrame(posted));
    QTRY_VERIFY_WITH_TIMEOUT(client.bytesAvailable() > 0, 3000);
    received.clear();
    QVERIFY(decoder.feed(client.readAll(), &received, &error));
    QCOMPARE(received.front().kind, QStringLiteral("response"));
    QCOMPARE(repository.notifications().size(), 1);
    QCOMPARE(repository.notifications().first().appIconPng, iconPng);
    QCOMPARE(alertSpy.size(), 0);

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

    posted.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    // Android refreshed a reply token after reconnect. Keep it usable without
    // announcing the same message again, including on a timestamp-only refresh.
    const auto actionId = QUuid::createUuid().toString(QUuid::WithoutBraces);
    posted.body.insert("actions", QJsonArray{QJsonObject{{"id", actionId}, {"label", "Reply"}, {"reply", true}}});
    for (int i = 0; i < 2; ++i) {
        posted.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
        if (i) posted.body.insert("postedAtMs", posted.body.value("postedAtMs").toDouble() + 1);
        client.write(protocol::encodeFrame(posted));
        QTRY_VERIFY_WITH_TIMEOUT(client.bytesAvailable() > 0, 3000);
        received.clear();
        QVERIFY(decoder.feed(client.readAll(), &received, &error));
        QCOMPARE(received.front().kind, QStringLiteral("response"));
        QCOMPARE(alertSpy.size(), 0);
        QVERIFY(repository.notifications().first().actionsJson.contains(actionId));
    }
    posted.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    QVERIFY(repository.setNotificationMuted("org.example.chat", "Chat", true));
    posted.body.insert(QStringLiteral("title"), QStringLiteral("Muted alert"));
    client.write(protocol::encodeFrame(posted));
    QTRY_VERIFY_WITH_TIMEOUT(client.bytesAvailable() > 0, 3000);
    received.clear();
    QVERIFY(decoder.feed(client.readAll(), &received, &error));
    QCOMPARE(received.front().kind, QStringLiteral("response"));
    QCOMPARE(repository.notifications().first().title, QStringLiteral("Muted alert"));
    QCOMPARE(alertSpy.size(), 0);
    QVERIFY(repository.setNotificationMuted("org.example.chat", "Chat", false));
    posted.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    posted.body.insert(QStringLiteral("title"), QStringLiteral("Detailed alert"));
    client.write(protocol::encodeFrame(posted));
    QTRY_VERIFY_WITH_TIMEOUT(client.bytesAvailable() > 0, 3000);
    received.clear();
    QVERIFY(decoder.feed(client.readAll(), &received, &error));
    QCOMPARE(received.front().kind, QStringLiteral("response"));
    QCOMPARE(alertSpy.size(), 1);
    QCOMPARE(alertSpy.first().at(1).toString(), QStringLiteral("Detailed alert"));
    QCOMPARE(alertSpy.first().at(2).toString(), QStringLiteral("Test body"));
    QCOMPARE(alertSpy.first().at(3).toByteArray(), iconPng);

    for (const QString &invalidIcon : {QStringLiteral("not PNG"), QString(21849, QLatin1Char('A'))}) {
        auto invalid = posted;
        invalid.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
        invalid.body.insert(QStringLiteral("appIconPng"), invalidIcon);
        client.write(protocol::encodeFrame(invalid));
        QTRY_VERIFY_WITH_TIMEOUT(client.bytesAvailable() > 0, 3000);
        received.clear();
        QVERIFY(decoder.feed(client.readAll(), &received, &error));
        QCOMPARE(received.front().kind, QStringLiteral("error"));
        QCOMPARE(repository.notifications().first().appIconPng, iconPng);
        QCOMPARE(alertSpy.size(), 1);
    }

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

    const QByteArray fileBytes("LinkDeck approved transfer test\n");
    const QString transferId = QUuid::createUuid().toString(QUuid::WithoutBraces);
    protocol::Envelope offer;
    offer.kind = QStringLiteral("request");
    offer.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    offer.operation = QStringLiteral("transfer.offer");
    offer.body = {{QStringLiteral("transferId"), transferId},
        {QStringLiteral("fileName"), QStringLiteral("test.txt")},
        {QStringLiteral("size"), fileBytes.size()},
        {QStringLiteral("sha256"), QString::fromLatin1(
            QCryptographicHash::hash(fileBytes, QCryptographicHash::Sha256).toHex())}};
    client.write(protocol::encodeFrame(offer));
    QTRY_COMPARE_WITH_TIMEOUT(server.transfers().size(), 1, 3000);
    QCOMPARE(server.transfers().front().toMap().value(QStringLiteral("state")).toString(),
        QStringLiteral("awaiting_approval"));
    QCOMPARE(repository.devices().size(), 1);
    QTemporaryDir inbox;
    QVERIFY(inbox.isValid());
    QVERIFY(QFile::setPermissions(inbox.path(),
        QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner
        | QFileDevice::ReadGroup | QFileDevice::ExeGroup));
    const QFileDevice::Permissions originalPermissions = QFile::permissions(inbox.path());
    QVERIFY(server.approveTransfer(transferId, inbox.path()));
    QCOMPARE(QFile::permissions(inbox.path()), originalPermissions);
    QTRY_VERIFY_WITH_TIMEOUT(client.bytesAvailable() > 0, 3000);
    received.clear();
    QVERIFY(decoder.feed(client.readAll(), &received, &error));
    QCOMPARE(received.front().kind, QStringLiteral("response"));
    QCOMPARE(received.front().requestId, offer.id);
    QCOMPARE(received.front().body.value(QStringLiteral("offset")).toDouble(), 0.0);
    const qsizetype prefixSize = 10;
    client.write(fileBytes.first(prefixSize));
    QTRY_COMPARE_WITH_TIMEOUT(server.transfers().front().toMap()
        .value(QStringLiteral("confirmedBytes")).toLongLong(), prefixSize, 3000);
    QVERIFY(!server.stopIncomingFile("another-file"));
    QVERIFY(server.stopIncomingFile(transferId));
    QTRY_COMPARE_WITH_TIMEOUT(server.transfers().size(), 0, 3000);
    QCOMPARE(repository.transfers().first().state, QStringLiteral("interrupted"));

    QSslSocket resumed;
    configureClient(resumed, *phone);
    resumed.connectToHostEncrypted(QStringLiteral("127.0.0.1"), server.port());
    QTRY_VERIFY_WITH_TIMEOUT(resumed.isEncrypted(), 5000);
    hello.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    resumed.write(protocol::encodeFrame(hello));
    QTRY_VERIFY_WITH_TIMEOUT(resumed.bytesAvailable() > 0, 3000);
    protocol::FrameDecoder resumedDecoder;
    received.clear();
    QVERIFY(resumedDecoder.feed(resumed.readAll(), &received, &error));
    QCOMPARE(received.front().kind, QStringLiteral("hello"));
    offer.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    resumed.write(protocol::encodeFrame(offer));
    QTRY_COMPARE_WITH_TIMEOUT(server.transfers().size(), 1, 3000);
    QVERIFY(server.approveTransfer(transferId, inbox.path()));
    QTRY_VERIFY_WITH_TIMEOUT(resumed.bytesAvailable() > 0, 3000);
    received.clear();
    QVERIFY(resumedDecoder.feed(resumed.readAll(), &received, &error));
    QCOMPARE(received.front().body.value(QStringLiteral("offset")).toDouble(),
        double(prefixSize));
    resumed.write(fileBytes.mid(prefixSize));
    QTRY_COMPARE_WITH_TIMEOUT(server.transfers().front().toMap()
        .value(QStringLiteral("confirmedBytes")).toLongLong(), fileBytes.size(), 3000);
    protocol::Envelope finish;
    finish.kind = QStringLiteral("request");
    finish.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    finish.operation = QStringLiteral("transfer.finish");
    finish.body = {{QStringLiteral("transferId"), transferId}};
    resumed.write(protocol::encodeFrame(finish));
    QTRY_VERIFY_WITH_TIMEOUT(resumed.bytesAvailable() > 0, 3000);
    received.clear();
    QVERIFY(resumedDecoder.feed(resumed.readAll(), &received, &error));
    QCOMPARE(received.front().kind, QStringLiteral("response"));
    QFile saved(inbox.filePath(QStringLiteral("test.txt")));
    QVERIFY(saved.open(QIODevice::ReadOnly));
    QCOMPARE(saved.readAll(), fileBytes);
    QCOMPARE(repository.transfers().size(), 1);
    QCOMPARE(repository.transfers().first().state, QStringLiteral("completed"));
    QTRY_VERIFY_WITH_TIMEOUT(resumed.state() == QAbstractSocket::UnconnectedState, 3000);

    QVERIFY(repository.revokeDevice(deviceId));
    server.disconnectDevice(deviceId);
    QTRY_VERIFY_WITH_TIMEOUT(client.state() == QAbstractSocket::UnconnectedState, 3000);
    QCOMPARE(repository.devices().size(), 0);
    QCOMPARE(repository.sharedItems().size(), 0);
    QCOMPARE(repository.notifications().size(), 0);
    QVERIFY(repository.phoneContacts(0, 100).isEmpty());
    QVERIFY(repository.recentPhoneCalls().isEmpty());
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

void NetworkPairingTest::manualCodeSharesTheInvitationAndRequiresApproval()
{
    DeviceRepository repository(QStringLiteral(":memory:"));
    QString error;
    const auto desktop = generateDesktopIdentity(&error);
    const auto phone = generateDesktopIdentity(&error);
    QVERIFY(desktop.has_value());
    QVERIFY(phone.has_value());
    NetworkServer server(&repository);
    QVERIFY2(server.start(*desktop, &error, 0), qPrintable(error));
    const QString localhost = QStringLiteral("127.0.0.1");
    const QJsonObject invitation = QJsonDocument::fromJson(server.beginPairing(localhost).toUtf8()).object();
    const QString code = invitation.value(QStringLiteral("manualCode")).toString();
    QCOMPARE(code.size(), 29);
    constexpr QByteArrayView alphabet("0123456789ABCDEFGHJKMNPQRSTVWXYZ");
    QByteArray decoded;
    quint32 bits = 0;
    int available = 0;
    for (char symbol : code.toLatin1()) {
        if (symbol == '-')
            continue;
        const qsizetype digit = alphabet.indexOf(symbol);
        QVERIFY(digit >= 0);
        bits = (bits << 5) | quint32(digit);
        available += 5;
        if (available >= 8) {
            available -= 8;
            decoded.append(char((bits >> available) & 255));
        }
    }
    QCOMPARE(decoded.size(), 15);
    QCOMPARE(decoded.left(10).toHex(), desktop->certificateSha256.toLatin1().left(20));
    const QByteArray token = QByteArray::fromBase64(invitation.value(QStringLiteral("token"))
        .toString().toLatin1(), QByteArray::Base64UrlEncoding);
    QCOMPARE(decoded.mid(10), token.left(5));

    protocol::Envelope request = pairingRequest(invitation);
    request.body.remove(QStringLiteral("token"));
    QByteArray wrongToken = decoded.mid(10);
    wrongToken[0] ^= 1;
    request.body.insert(QStringLiteral("manualToken"), QString::fromLatin1(wrongToken.toBase64(
        QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals)));
    QSslSocket wrong;
    configureClient(wrong, *phone);
    wrong.connectToHostEncrypted(localhost, server.port());
    QTRY_VERIFY_WITH_TIMEOUT(wrong.isEncrypted(), 5000);
    wrong.write(protocol::encodeFrame(request));
    QTRY_COMPARE_WITH_TIMEOUT(wrong.state(), QAbstractSocket::UnconnectedState, 3000);
    QVERIFY(server.pendingPairing().isEmpty());

    request.body.insert(QStringLiteral("manualToken"), QString::fromLatin1(decoded.mid(10).toBase64(
        QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals)));
    QSslSocket client;
    configureClient(client, *phone);
    client.connectToHostEncrypted(localhost, server.port());
    QTRY_VERIFY_WITH_TIMEOUT(client.isEncrypted(), 5000);
    client.write(protocol::encodeFrame(request));
    QTRY_COMPARE_WITH_TIMEOUT(server.pendingPairing().value(QStringLiteral("requestId")).toString(),
        request.id, 3000);
    QVERIFY(repository.devices().isEmpty());
    QVERIFY(server.approvePairing(request.id));
    QCOMPARE(repository.devices().size(), 1);
    QVERIFY(server.pendingPairing().isEmpty());
}

void NetworkPairingTest::rePairsAlreadyTrustedPhoneWithFreshInvitation()
{
    DeviceRepository repository(QStringLiteral(":memory:"));
    QVERIFY(repository.isOpen());
    QString error;
    const auto desktop = generateDesktopIdentity(&error);
    const auto phone = generateDesktopIdentity(&error);
    QVERIFY(desktop.has_value());
    QVERIFY(phone.has_value());
    const QString deviceId = QUuid::createUuid().toString(QUuid::WithoutBraces);
    QVERIFY(repository.addDevice({deviceId, QStringLiteral("Test phone"),
        QStringLiteral("android"), phone->certificateSha256, {}}));
    NetworkServer server(&repository);
    QVERIFY2(server.start(*desktop, &error, 0), qPrintable(error));
    const QJsonObject invitation = QJsonDocument::fromJson(
        server.beginPairing(QStringLiteral("127.0.0.1")).toUtf8()).object();
    QVERIFY(!invitation.isEmpty());

    QSslSocket wrong;
    configureClient(wrong, *phone);
    wrong.connectToHostEncrypted(QStringLiteral("127.0.0.1"), server.port());
    QTRY_VERIFY_WITH_TIMEOUT(wrong.isEncrypted(), 5000);
    protocol::Envelope invalid = pairingRequest(invitation);
    invalid.body.insert(QStringLiteral("token"), QStringLiteral("wrong"));
    wrong.write(protocol::encodeFrame(invalid));
    QTRY_VERIFY_WITH_TIMEOUT(wrong.state() == QAbstractSocket::UnconnectedState, 3000);
    QVERIFY(server.pendingPairing().isEmpty());
    QCOMPARE(repository.devices().size(), 1);

    QSslSocket client;
    configureClient(client, *phone);
    client.connectToHostEncrypted(QStringLiteral("127.0.0.1"), server.port());
    QTRY_VERIFY_WITH_TIMEOUT(client.isEncrypted(), 5000);
    const protocol::Envelope request = pairingRequest(invitation);
    client.write(protocol::encodeFrame(request));
    QTRY_VERIFY_WITH_TIMEOUT(!server.pendingPairing().isEmpty(), 3000);
    QCOMPARE(server.pendingPairing().value(QStringLiteral("fingerprint")).toString(),
        phone->certificateSha256);
    QVERIFY(server.approvePairing(request.id));
    QTRY_VERIFY_WITH_TIMEOUT(client.bytesAvailable() > 0, 3000);
    protocol::FrameDecoder decoder;
    QVector<protocol::Envelope> received;
    QVERIFY(decoder.feed(client.readAll(), &received, &error));
    QCOMPARE(received.size(), 1);
    QCOMPARE(received.front().kind, QStringLiteral("response"));
    QCOMPARE(received.front().requestId, request.id);
    QCOMPARE(received.front().body.value(QStringLiteral("deviceId")).toString(), deviceId);
    QCOMPARE(repository.devices().size(), 1);

    protocol::Envelope hello;
    hello.kind = QStringLiteral("hello");
    hello.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    hello.body = {{QStringLiteral("deviceId"), deviceId}};
    client.write(protocol::encodeFrame(hello));
    QTRY_VERIFY_WITH_TIMEOUT(client.bytesAvailable() > 0, 3000);
    received.clear();
    QVERIFY(decoder.feed(client.readAll(), &received, &error));
    QCOMPARE(received.size(), 1);
    QCOMPARE(received.front().kind, QStringLiteral("hello"));
    QVERIFY(server.isConnected(deviceId));
}

void NetworkPairingTest::acceptsOnlyBoundedSelectedMediaMetadata()
{
    DeviceRepository repository(QStringLiteral(":memory:"));
    QVERIFY(repository.isOpen());
    QString error;
    const auto desktop = generateDesktopIdentity(&error);
    const auto phone = generateDesktopIdentity(&error);
    QVERIFY(desktop.has_value());
    QVERIFY(phone.has_value());
    const QString deviceId = QUuid::createUuid().toString(QUuid::WithoutBraces);
    QVERIFY(repository.addDevice({deviceId, QStringLiteral("Phone"),
        QStringLiteral("android"), phone->certificateSha256, {}}));
    NetworkServer server(&repository);
    QVERIFY2(server.start(*desktop, &error, 0), qPrintable(error));
    QSslSocket client;
    configureClient(client, *phone);
    client.connectToHostEncrypted(QStringLiteral("127.0.0.1"), server.port());
    QTRY_VERIFY_WITH_TIMEOUT(client.isEncrypted(), 5000);
    protocol::FrameDecoder decoder;
    QVector<protocol::Envelope> received;
    protocol::Envelope hello;
    hello.kind = QStringLiteral("hello");
    hello.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    hello.body = {{QStringLiteral("deviceId"), deviceId},
        {QStringLiteral("capabilities"), QJsonArray{QStringLiteral("media.selected")}}};
    client.write(protocol::encodeFrame(hello));
    QTRY_VERIFY_WITH_TIMEOUT(client.bytesAvailable() > 0, 3000);
    QVERIFY(decoder.feed(client.readAll(), &received, &error));
    QCOMPARE(received.front().kind, QStringLiteral("hello"));

    QImage image(2, 2, QImage::Format_RGB32);
    image.fill(Qt::red);
    QByteArray jpeg;
    QBuffer buffer(&jpeg);
    QVERIFY(buffer.open(QIODevice::WriteOnly));
    QVERIFY(image.save(&buffer, "JPEG"));
    protocol::Envelope record;
    record.kind = QStringLiteral("request");
    record.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    record.operation = QStringLiteral("media.catalog.upsert");
    const QString assetId = QUuid::createUuid().toString(QUuid::WithoutBraces);
    record.body = {{QStringLiteral("assetId"), assetId},
        {QStringLiteral("fileName"), QStringLiteral("selected.jpg")},
        {QStringLiteral("mime"), QStringLiteral("image/jpeg")},
        {QStringLiteral("size"), 42},
        {QStringLiteral("captureDate"), QStringLiteral("2026-10-25")},
        {QStringLiteral("thumbnailJpeg"), QString::fromLatin1(jpeg.toBase64())}};
    client.write(protocol::encodeFrame(record));
    QTRY_VERIFY_WITH_TIMEOUT(client.bytesAvailable() > 0, 3000);
    received.clear();
    QVERIFY(decoder.feed(client.readAll(), &received, &error));
    QCOMPARE(received.front().kind, QStringLiteral("response"));
    QCOMPARE(repository.selectedMediaCount(deviceId), 1);
    QCOMPARE(repository.selectedMedia(0, 1).first().thumbnailJpeg, jpeg);
    QVERIFY(server.queueSelectedMediaPreview(deviceId, assetId).isEmpty());

    protocol::Envelope unsupportedPreview;
    unsupportedPreview.kind = QStringLiteral("request");
    unsupportedPreview.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    unsupportedPreview.operation = QStringLiteral("media.preview.list");
    client.write(protocol::encodeFrame(unsupportedPreview));
    QTRY_VERIFY_WITH_TIMEOUT(client.bytesAvailable() > 0, 3000);
    received.clear();
    QVERIFY(decoder.feed(client.readAll(), &received, &error));
    QCOMPARE(received.front().kind, QStringLiteral("error"));
    QCOMPARE(received.front().body.value(QStringLiteral("code")).toString(),
        QStringLiteral("CAPABILITY_UNAVAILABLE"));

    record.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    record.body.insert(QStringLiteral("fileName"), QStringLiteral("../escape.jpg"));
    client.write(protocol::encodeFrame(record));
    QTRY_VERIFY_WITH_TIMEOUT(client.bytesAvailable() > 0, 3000);
    received.clear();
    QVERIFY(decoder.feed(client.readAll(), &received, &error));
    QCOMPARE(received.front().kind, QStringLiteral("error"));
    QCOMPARE(repository.selectedMediaCount(deviceId), 1);

    record.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    record.body.insert(QStringLiteral("fileName"), QStringLiteral("selected.jpg"));
    record.body.insert(QStringLiteral("thumbnailJpeg"), QStringLiteral("not-base64"));
    client.write(protocol::encodeFrame(record));
    QTRY_VERIFY_WITH_TIMEOUT(client.bytesAvailable() > 0, 3000);
    received.clear();
    QVERIFY(decoder.feed(client.readAll(), &received, &error));
    QCOMPARE(received.front().kind, QStringLiteral("error"));
    QCOMPARE(repository.selectedMedia(0, 1).first().thumbnailJpeg, jpeg);

    protocol::Envelope snapshot;
    snapshot.kind = QStringLiteral("request");
    snapshot.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    snapshot.operation = QStringLiteral("media.catalog.begin");
    client.write(protocol::encodeFrame(snapshot));
    QTRY_VERIFY_WITH_TIMEOUT(client.bytesAvailable() > 0, 3000);
    received.clear();
    QVERIFY(decoder.feed(client.readAll(), &received, &error));
    QCOMPARE(received.front().kind, QStringLiteral("response"));
    const QString snapshotId = received.front().body.value(
        QStringLiteral("snapshotId")).toString();
    QVERIFY(!snapshotId.isEmpty());

    protocol::Envelope endSnapshot;
    endSnapshot.kind = QStringLiteral("request");
    endSnapshot.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    endSnapshot.operation = QStringLiteral("media.catalog.end");
    endSnapshot.body = {{QStringLiteral("snapshotId"), snapshotId}};
    client.write(protocol::encodeFrame(endSnapshot));
    QTRY_VERIFY_WITH_TIMEOUT(client.bytesAvailable() > 0, 3000);
    received.clear();
    QVERIFY(decoder.feed(client.readAll(), &received, &error));
    QCOMPARE(received.front().kind, QStringLiteral("response"));
    QCOMPARE(repository.selectedMediaCount(deviceId), 0);

    protocol::Envelope clear;
    clear.kind = QStringLiteral("request");
    clear.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    clear.operation = QStringLiteral("media.catalog.clear");
    client.write(protocol::encodeFrame(clear));
    QTRY_VERIFY_WITH_TIMEOUT(client.bytesAvailable() > 0, 3000);
    received.clear();
    QVERIFY(decoder.feed(client.readAll(), &received, &error));
    QCOMPARE(received.front().kind, QStringLiteral("response"));
    QCOMPARE(repository.selectedMediaCount(deviceId), 0);
}

void NetworkPairingTest::importsOnlyRequestedSelectedOriginal()
{
    DeviceRepository repository(QStringLiteral(":memory:"));
    QVERIFY(repository.isOpen());
    QString error;
    const auto desktop = generateDesktopIdentity(&error);
    const auto phone = generateDesktopIdentity(&error);
    QVERIFY(desktop.has_value());
    QVERIFY(phone.has_value());
    const QString deviceId = QUuid::createUuid().toString(QUuid::WithoutBraces);
    const QString assetId = QUuid::createUuid().toString(QUuid::WithoutBraces);
    const QByteArray bytes = QByteArray::fromBase64(
        "iVBORw0KGgoAAAANSUhEUgAAAAIAAAACCAIAAAD91JpzAAAAFklEQVR4nGOUaSpgYGBgYmBgYGBgAAAMfgESgEk5LgAAAABJRU5ErkJggg==");
    const QString hash = QString::fromLatin1(QCryptographicHash::hash(
        bytes, QCryptographicHash::Sha256).toHex());
    const QDate captureDate = QDate::currentDate();
    QVERIFY(repository.addDevice({deviceId, QStringLiteral("Phone"),
        QStringLiteral("android"), phone->certificateSha256, {}}));
    QVERIFY(repository.upsertSelectedMedia({deviceId, assetId,
        QStringLiteral("selected.png"), QStringLiteral("image/png"), bytes.size(),
        captureDate.toString(QStringLiteral("yyyy-MM-dd")), {}, {}}));
    const QString requestId = repository.queueSelectedMediaImport(deviceId, assetId);
    QVERIFY(!requestId.isEmpty());
    QTemporaryDir pictures;
    QVERIFY(pictures.isValid());
    NetworkServer server(&repository, nullptr, pictures.path());
    QVERIFY2(server.start(*desktop, &error, 0), qPrintable(error));
    QSslSocket client;
    configureClient(client, *phone);
    client.connectToHostEncrypted(QStringLiteral("127.0.0.1"), server.port());
    QTRY_VERIFY_WITH_TIMEOUT(client.isEncrypted(), 5000);
    protocol::FrameDecoder decoder;
    QVector<protocol::Envelope> received;
    protocol::Envelope hello;
    hello.kind = QStringLiteral("hello");
    hello.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    hello.body = {{QStringLiteral("deviceId"), deviceId},
        {QStringLiteral("capabilities"), QJsonArray{QStringLiteral("media.selected"),
            QStringLiteral("transfer.send")}}};
    client.write(protocol::encodeFrame(hello));
    QTRY_VERIFY_WITH_TIMEOUT(client.bytesAvailable() > 0, 3000);
    QVERIFY(decoder.feed(client.readAll(), &received, &error));
    QCOMPARE(received.front().kind, QStringLiteral("hello"));

    protocol::Envelope list;
    list.kind = QStringLiteral("request");
    list.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    list.operation = QStringLiteral("media.import.list");
    client.write(protocol::encodeFrame(list));
    QTRY_VERIFY_WITH_TIMEOUT(client.bytesAvailable() > 0, 3000);
    received.clear();
    QVERIFY(decoder.feed(client.readAll(), &received, &error));
    QCOMPARE(received.front().body.value(QStringLiteral("requests")).toArray().size(), 1);

    protocol::Envelope offer;
    offer.kind = QStringLiteral("request");
    offer.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    offer.operation = QStringLiteral("transfer.offer");
    offer.body = {{QStringLiteral("transferId"), requestId},
        {QStringLiteral("fileName"), QStringLiteral("selected.png")},
        {QStringLiteral("size"), bytes.size()},
        {QStringLiteral("sha256"), hash},
        {QStringLiteral("purpose"), QStringLiteral("photo")},
        {QStringLiteral("captureDate"), captureDate.toString(QStringLiteral("yyyy-MM-dd"))},
        {QStringLiteral("assetId"), QUuid::createUuid().toString(QUuid::WithoutBraces)}};
    client.write(protocol::encodeFrame(offer));
    QTRY_VERIFY_WITH_TIMEOUT(client.bytesAvailable() > 0, 3000);
    received.clear();
    QVERIFY(decoder.feed(client.readAll(), &received, &error));
    QCOMPARE(received.front().kind, QStringLiteral("error"));
    QVERIFY(repository.transfers().isEmpty());

    offer.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    offer.body.insert(QStringLiteral("assetId"), assetId);
    client.write(protocol::encodeFrame(offer));
    QTRY_VERIFY_WITH_TIMEOUT(client.bytesAvailable() > 0, 3000);
    received.clear();
    QVERIFY(decoder.feed(client.readAll(), &received, &error));
    QCOMPARE(received.front().kind, QStringLiteral("response"));
    QCOMPARE(received.front().body.value(QStringLiteral("offset")).toDouble(), 0.0);
    QCOMPARE(repository.selectedMediaImportState(deviceId, assetId),
        QStringLiteral("processing"));
    client.write(bytes);
    QTRY_COMPARE_WITH_TIMEOUT(repository.transfers().first().confirmedBytes,
        bytes.size(), 3000);
    protocol::Envelope finish;
    finish.kind = QStringLiteral("request");
    finish.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    finish.operation = QStringLiteral("transfer.finish");
    finish.body = {{QStringLiteral("transferId"), requestId}};
    client.write(protocol::encodeFrame(finish));
    QTRY_VERIFY_WITH_TIMEOUT(client.bytesAvailable() > 0, 3000);
    received.clear();
    QVERIFY(decoder.feed(client.readAll(), &received, &error));
    QCOMPARE(received.front().kind, QStringLiteral("response"));
    QCOMPARE(repository.selectedMediaImportState(deviceId, assetId),
        QStringLiteral("completed"));
    QCOMPARE(repository.imports().first().assetId, assetId);
    QFile saved(QDir(pictures.path()).filePath(
        QStringLiteral("LinkDeck/%1/%2/selected.png").arg(
            captureDate.toString(QStringLiteral("yyyy")),
            captureDate.toString(QStringLiteral("MM")))));
    QVERIFY(saved.open(QIODevice::ReadOnly));
    QCOMPARE(saved.readAll(), bytes);
    saved.close();
    QTRY_VERIFY_WITH_TIMEOUT(client.state() == QAbstractSocket::UnconnectedState, 3000);

    const QString canceledId = repository.queueSelectedMediaImport(deviceId, assetId);
    QVERIFY(!canceledId.isEmpty());
    QVERIFY(canceledId != requestId);
    QSslSocket second;
    configureClient(second, *phone);
    second.connectToHostEncrypted(QStringLiteral("127.0.0.1"), server.port());
    QTRY_VERIFY_WITH_TIMEOUT(second.isEncrypted(), 5000);
    protocol::FrameDecoder secondDecoder;
    hello.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    second.write(protocol::encodeFrame(hello));
    QTRY_VERIFY_WITH_TIMEOUT(second.bytesAvailable() > 0, 3000);
    received.clear();
    QVERIFY(secondDecoder.feed(second.readAll(), &received, &error));
    QCOMPARE(received.front().kind, QStringLiteral("hello"));
    const QByteArray changed = bytes + QByteArray("changed");
    offer.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    offer.body.insert(QStringLiteral("transferId"), canceledId);
    offer.body.insert(QStringLiteral("fileName"), QStringLiteral("canceled.png"));
    offer.body.insert(QStringLiteral("size"), changed.size());
    offer.body.insert(QStringLiteral("sha256"), QString::fromLatin1(
        QCryptographicHash::hash(changed, QCryptographicHash::Sha256).toHex()));
    second.write(protocol::encodeFrame(offer));
    QTRY_VERIFY_WITH_TIMEOUT(second.bytesAvailable() > 0, 3000);
    received.clear();
    QVERIFY(secondDecoder.feed(second.readAll(), &received, &error));
    QCOMPARE(received.front().kind, QStringLiteral("response"));
    second.write(changed.left(10));
    QTRY_COMPARE_WITH_TIMEOUT(server.transfers().front().toMap()
        .value(QStringLiteral("confirmedBytes")).toLongLong(), 10, 3000);
    QVERIFY(server.clearSelectedMedia(deviceId));
    QTRY_VERIFY_WITH_TIMEOUT(second.state() == QAbstractSocket::UnconnectedState, 3000);
    QCOMPARE(repository.selectedMediaCount(deviceId), 0);
    QVERIFY(!QFileInfo::exists(QDir(pictures.path()).filePath(
        QStringLiteral("LinkDeck/%1/%2/canceled.png").arg(
            captureDate.toString(QStringLiteral("yyyy")),
            captureDate.toString(QStringLiteral("MM"))))));
    const QDir destination(QDir(pictures.path()).filePath(
        QStringLiteral("LinkDeck/%1/%2").arg(
            captureDate.toString(QStringLiteral("yyyy")),
            captureDate.toString(QStringLiteral("MM")))));
    for (const QString &name : destination.entryList(QDir::Files | QDir::Hidden))
        QVERIFY(!name.endsWith(QLatin1String(".part")));
}

void NetworkPairingTest::previewsOnlyRequestedSelectedImageWithoutImport()
{
    DeviceRepository repository(QStringLiteral(":memory:"));
    QVERIFY(repository.isOpen());
    QString error;
    const auto desktop = generateDesktopIdentity(&error);
    const auto phone = generateDesktopIdentity(&error);
    QVERIFY(desktop.has_value());
    QVERIFY(phone.has_value());
    const QString deviceId = QUuid::createUuid().toString(QUuid::WithoutBraces);
    const QString assetId = QUuid::createUuid().toString(QUuid::WithoutBraces);
    const QByteArray bytes = QByteArray::fromBase64(
        "iVBORw0KGgoAAAANSUhEUgAAAAIAAAACCAIAAAD91JpzAAAAFklEQVR4nGOUaSpgYGBgYmBgYGBgAAAMfgESgEk5LgAAAABJRU5ErkJggg==");
    const QString hash = QString::fromLatin1(QCryptographicHash::hash(
        bytes, QCryptographicHash::Sha256).toHex());
    QVERIFY(repository.addDevice({deviceId, QStringLiteral("Phone"),
        QStringLiteral("android"), phone->certificateSha256, {}}));
    QVERIFY(repository.upsertSelectedMedia({deviceId, assetId,
        QStringLiteral("preview.png"), QStringLiteral("image/png"), bytes.size(),
        {}, {}, {}}));
    NetworkServer server(&repository);
    QVERIFY2(server.start(*desktop, &error, 0), qPrintable(error));
    QVERIFY(server.queueSelectedMediaPreview(QStringLiteral("wrong-device"), assetId).isEmpty());
    const QString requestId = server.queueSelectedMediaPreview(deviceId, assetId);
    QVERIFY(!requestId.isEmpty());
    QCOMPARE(server.selectedMediaPreview(deviceId, assetId)
        .value(QStringLiteral("state")).toString(), QStringLiteral("queued"));

    QSslSocket client;
    configureClient(client, *phone);
    client.connectToHostEncrypted(QStringLiteral("127.0.0.1"), server.port());
    QTRY_VERIFY_WITH_TIMEOUT(client.isEncrypted(), 5000);
    protocol::FrameDecoder decoder;
    QVector<protocol::Envelope> received;
    protocol::Envelope hello;
    hello.kind = QStringLiteral("hello");
    hello.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    hello.body = {{QStringLiteral("deviceId"), deviceId},
        {QStringLiteral("capabilities"), QJsonArray{QStringLiteral("media.selected"),
            QStringLiteral("transfer.send"), QStringLiteral("media.preview")}}};
    client.write(protocol::encodeFrame(hello));
    QTRY_VERIFY_WITH_TIMEOUT(client.bytesAvailable() > 0, 3000);
    QVERIFY(decoder.feed(client.readAll(), &received, &error));
    QCOMPARE(received.front().kind, QStringLiteral("hello"));

    protocol::Envelope list;
    list.kind = QStringLiteral("request");
    list.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    list.operation = QStringLiteral("media.preview.list");
    client.write(protocol::encodeFrame(list));
    QTRY_VERIFY_WITH_TIMEOUT(client.bytesAvailable() > 0, 3000);
    received.clear();
    QVERIFY(decoder.feed(client.readAll(), &received, &error));
    const QJsonArray requests = received.front().body.value(
        QStringLiteral("requests")).toArray();
    QCOMPARE(requests.size(), 1);
    QCOMPARE(requests.at(0).toObject().value(QStringLiteral("id")).toString(), requestId);

    protocol::Envelope offer;
    offer.kind = QStringLiteral("request");
    offer.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    offer.operation = QStringLiteral("transfer.offer");
    offer.body = {{QStringLiteral("transferId"), requestId},
        {QStringLiteral("fileName"), QStringLiteral("preview.png")},
        {QStringLiteral("size"), bytes.size()},
        {QStringLiteral("sha256"), hash},
        {QStringLiteral("purpose"), QStringLiteral("preview")},
        {QStringLiteral("assetId"), QUuid::createUuid().toString(QUuid::WithoutBraces)}};
    client.write(protocol::encodeFrame(offer));
    QTRY_VERIFY_WITH_TIMEOUT(client.bytesAvailable() > 0, 3000);
    received.clear();
    QVERIFY(decoder.feed(client.readAll(), &received, &error));
    QCOMPARE(received.front().kind, QStringLiteral("error"));
    QVERIFY(repository.transfers().isEmpty());

    offer.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    offer.body.insert(QStringLiteral("assetId"), assetId);
    client.write(protocol::encodeFrame(offer));
    QTRY_VERIFY_WITH_TIMEOUT(client.bytesAvailable() > 0, 3000);
    received.clear();
    QVERIFY(decoder.feed(client.readAll(), &received, &error));
    QCOMPARE(received.front().kind, QStringLiteral("response"));
    QCOMPARE(received.front().body.value(QStringLiteral("offset")).toDouble(), 0.0);
    client.write(bytes);
    QTRY_COMPARE_WITH_TIMEOUT(server.transfers().front().toMap()
        .value(QStringLiteral("confirmedBytes")).toLongLong(), bytes.size(), 3000);
    protocol::Envelope finish;
    finish.kind = QStringLiteral("request");
    finish.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    finish.operation = QStringLiteral("transfer.finish");
    finish.body = {{QStringLiteral("transferId"), requestId}};
    client.write(protocol::encodeFrame(finish));
    QTRY_VERIFY_WITH_TIMEOUT(client.bytesAvailable() > 0, 3000);
    received.clear();
    QVERIFY(decoder.feed(client.readAll(), &received, &error));
    QCOMPARE(received.front().kind, QStringLiteral("response"));
    const QVariantMap preview = server.selectedMediaPreview(deviceId, assetId);
    QCOMPARE(preview.value(QStringLiteral("state")).toString(),
        QStringLiteral("completed"));
    const QString path = QUrl(preview.value(QStringLiteral("url")).toString()).toLocalFile();
    QFile saved(path);
    QVERIFY(saved.open(QIODevice::ReadOnly));
    QCOMPARE(saved.readAll(), bytes);
    saved.close();
    QVERIFY(repository.imports().isEmpty());
    QVERIFY(repository.transfers().isEmpty());
    QVERIFY(server.clearSelectedMedia(deviceId));
    QVERIFY(!QFileInfo::exists(path));
    QVERIFY(server.selectedMediaPreview(deviceId, assetId).isEmpty());
}

void NetworkPairingTest::importsAuthorizedMediaAndRejectsDuplicate()
{
    DeviceRepository repository(QStringLiteral(":memory:"));
    QVERIFY(repository.isOpen());
    QString error;
    const auto desktop = generateDesktopIdentity(&error);
    const auto phone = generateDesktopIdentity(&error);
    QVERIFY(desktop.has_value());
    QVERIFY(phone.has_value());
    const QString deviceId = QUuid::createUuid().toString(QUuid::WithoutBraces);
    QVERIFY(repository.addDevice({deviceId, QStringLiteral("Phone"),
        QStringLiteral("android"), phone->certificateSha256, {}}));
    NetworkServer server(&repository);
    QVERIFY2(server.start(*desktop, &error, 0), qPrintable(error));
    QSslSocket client;
    configureClient(client, *phone);
    client.connectToHostEncrypted(QStringLiteral("127.0.0.1"), server.port());
    QTRY_VERIFY_WITH_TIMEOUT(client.isEncrypted(), 5000);
    protocol::Envelope hello;
    hello.kind = QStringLiteral("hello");
    hello.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    hello.body = {{QStringLiteral("deviceId"), deviceId},
        {QStringLiteral("capabilities"), QJsonArray{QStringLiteral("transfer.send")}}};
    client.write(protocol::encodeFrame(hello));
    QTRY_VERIFY_WITH_TIMEOUT(client.bytesAvailable() > 0, 3000);
    protocol::FrameDecoder decoder;
    QVector<protocol::Envelope> received;
    QVERIFY(decoder.feed(client.readAll(), &received, &error));
    QCOMPARE(received.front().kind, QStringLiteral("hello"));

    const QByteArray bytes = QByteArray::fromBase64(
        "iVBORw0KGgoAAAANSUhEUgAAAAIAAAACCAIAAAD91JpzAAAAFklEQVR4nGOUaSpgYGBgYmBgYGBgAAAMfgESgEk5LgAAAABJRU5ErkJggg==");
    protocol::Envelope offer;
    offer.kind = QStringLiteral("request");
    offer.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    offer.operation = QStringLiteral("transfer.offer");
    offer.body = {{QStringLiteral("transferId"),
            QUuid::createUuid().toString(QUuid::WithoutBraces)},
        {QStringLiteral("fileName"), QStringLiteral("selected.png")},
        {QStringLiteral("size"), bytes.size()},
        {QStringLiteral("sha256"), QString::fromLatin1(QCryptographicHash::hash(
            bytes, QCryptographicHash::Sha256).toHex())},
        {QStringLiteral("purpose"), QStringLiteral("photo")},
        {QStringLiteral("captureDate"), QStringLiteral("not-a-date")}};
    client.write(protocol::encodeFrame(offer));
    QTRY_VERIFY_WITH_TIMEOUT(client.bytesAvailable() > 0, 3000);
    received.clear();
    QVERIFY(decoder.feed(client.readAll(), &received, &error));
    QCOMPARE(received.front().kind, QStringLiteral("error"));
    QVERIFY(server.transfers().isEmpty());

    offer.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    offer.body.insert(QStringLiteral("captureDate"),
        QDate::currentDate().toString(QStringLiteral("yyyy-MM-dd")));
    client.write(protocol::encodeFrame(offer));
    QTRY_COMPARE_WITH_TIMEOUT(server.transfers().size(), 1, 3000);
    QCOMPARE(server.transfers().front().toMap().value(QStringLiteral("purpose"))
        .toString(), QStringLiteral("photo"));
    QTemporaryDir pictures;
    QVERIFY(pictures.isValid());
    const QString transferId = offer.body.value(QStringLiteral("transferId")).toString();
    QVERIFY(server.approveTransfer(transferId, pictures.path()));
    QTRY_VERIFY_WITH_TIMEOUT(client.bytesAvailable() > 0, 3000);
    received.clear();
    QVERIFY(decoder.feed(client.readAll(), &received, &error));
    QCOMPARE(received.front().kind, QStringLiteral("response"));
    QCOMPARE(received.front().body.value(QStringLiteral("offset")).toDouble(), 0.0);
    client.write(bytes);
    QTRY_COMPARE_WITH_TIMEOUT(server.transfers().front().toMap()
        .value(QStringLiteral("confirmedBytes")).toLongLong(), bytes.size(), 3000);
    protocol::Envelope finish;
    finish.kind = QStringLiteral("request");
    finish.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    finish.operation = QStringLiteral("transfer.finish");
    finish.body = {{QStringLiteral("transferId"), transferId}};
    client.write(protocol::encodeFrame(finish));
    QTRY_VERIFY_WITH_TIMEOUT(client.bytesAvailable() > 0, 3000);
    received.clear();
    QVERIFY(decoder.feed(client.readAll(), &received, &error));
    QCOMPARE(received.front().kind, QStringLiteral("response"));
    QCOMPARE(repository.imports().size(), 1);
    QFile saved(pictures.filePath(QStringLiteral("selected.png")));
    QVERIFY(saved.open(QIODevice::ReadOnly));
    QCOMPARE(saved.readAll(), bytes);
    saved.close();
    QTRY_VERIFY_WITH_TIMEOUT(client.state() == QAbstractSocket::UnconnectedState, 3000);

    QSslSocket duplicate;
    configureClient(duplicate, *phone);
    duplicate.connectToHostEncrypted(QStringLiteral("127.0.0.1"), server.port());
    QTRY_VERIFY_WITH_TIMEOUT(duplicate.isEncrypted(), 5000);
    hello.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    duplicate.write(protocol::encodeFrame(hello));
    QTRY_VERIFY_WITH_TIMEOUT(duplicate.bytesAvailable() > 0, 3000);
    protocol::FrameDecoder duplicateDecoder;
    received.clear();
    QVERIFY(duplicateDecoder.feed(duplicate.readAll(), &received, &error));
    QCOMPARE(received.front().kind, QStringLiteral("hello"));
    offer.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    offer.body.insert(QStringLiteral("transferId"),
        QUuid::createUuid().toString(QUuid::WithoutBraces));
    duplicate.write(protocol::encodeFrame(offer));
    QTRY_VERIFY_WITH_TIMEOUT(duplicate.bytesAvailable() > 0, 3000);
    received.clear();
    QVERIFY(duplicateDecoder.feed(duplicate.readAll(), &received, &error));
    QCOMPARE(received.front().kind, QStringLiteral("error"));
    QCOMPARE(received.front().body.value(QStringLiteral("code")).toString(),
        QStringLiteral("CONFLICT"));
    QVERIFY(server.transfers().isEmpty());
    QCOMPARE(repository.imports().size(), 1);
}

void NetworkPairingTest::outgoingFileIsDeviceScopedAndStreamsFromOffset()
{
    DeviceRepository repository(QStringLiteral(":memory:"));
    QVERIFY(repository.isOpen());
    QString error;
    const auto desktop = generateDesktopIdentity(&error);
    const auto phoneA = generateDesktopIdentity(&error);
    const auto phoneB = generateDesktopIdentity(&error);
    QVERIFY(desktop.has_value());
    QVERIFY(phoneA.has_value());
    QVERIFY(phoneB.has_value());
    const QString idA = QUuid::createUuid().toString(QUuid::WithoutBraces);
    const QString idB = QUuid::createUuid().toString(QUuid::WithoutBraces);
    QVERIFY(repository.addDevice({idA, QStringLiteral("Phone A"),
        QStringLiteral("android"), phoneA->certificateSha256, {}}));
    QVERIFY(repository.addDevice({idB, QStringLiteral("Phone B"),
        QStringLiteral("android"), phoneB->certificateSha256, {}}));
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QByteArray bytes("Desktop to phone verified bytes\n");
    const QString path = directory.filePath(QStringLiteral("sample.txt"));
    QFile source(path);
    QVERIFY(source.open(QIODevice::WriteOnly));
    QCOMPARE(source.write(bytes), bytes.size());
    source.close();
    const QString sha256 = QString::fromLatin1(QCryptographicHash::hash(bytes,
        QCryptographicHash::Sha256).toHex());
    const QString fileId = QUuid::createUuid().toString(QUuid::WithoutBraces);
    QVERIFY(repository.queueOutgoingFile({fileId, idA, path,
        QStringLiteral("sample.txt"), bytes.size(), sha256,
        QFileInfo(path).lastModified().toMSecsSinceEpoch(), {}}));
    NetworkServer server(&repository);
    QVERIFY2(server.start(*desktop, &error, 0), qPrintable(error));

    QSslSocket a;
    configureClient(a, *phoneA);
    a.connectToHostEncrypted(QStringLiteral("127.0.0.1"), server.port());
    QTRY_VERIFY_WITH_TIMEOUT(a.isEncrypted(), 5000);
    protocol::Envelope hello;
    hello.kind = QStringLiteral("hello");
    hello.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    hello.body = {{QStringLiteral("deviceId"), idA},
        {QStringLiteral("capabilities"), QJsonArray{
            QStringLiteral("transfer.receive")}}};
    a.write(protocol::encodeFrame(hello));
    QTRY_VERIFY_WITH_TIMEOUT(a.bytesAvailable() > 0, 3000);
    protocol::FrameDecoder decoderA;
    QVector<protocol::Envelope> frames;
    QVERIFY(decoderA.feed(a.readAll(), &frames, &error));
    QCOMPARE(frames.front().kind, QStringLiteral("hello"));

    QSslSocket b;
    configureClient(b, *phoneB);
    b.connectToHostEncrypted(QStringLiteral("127.0.0.1"), server.port());
    QTRY_VERIFY_WITH_TIMEOUT(b.isEncrypted(), 5000);
    hello.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    hello.body.insert(QStringLiteral("deviceId"), idB);
    b.write(protocol::encodeFrame(hello));
    QTRY_VERIFY_WITH_TIMEOUT(b.bytesAvailable() > 0, 3000);
    protocol::FrameDecoder decoderB;
    frames.clear();
    QVERIFY(decoderB.feed(b.readAll(), &frames, &error));
    QCOMPARE(frames.front().kind, QStringLiteral("hello"));
    protocol::Envelope list;
    list.kind = QStringLiteral("request");
    list.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    list.operation = QStringLiteral("transfer.outgoing.list");
    b.write(protocol::encodeFrame(list));
    QTRY_VERIFY_WITH_TIMEOUT(b.bytesAvailable() > 0, 3000);
    frames.clear();
    QVERIFY(decoderB.feed(b.readAll(), &frames, &error));
    QCOMPARE(frames.front().body.value(QStringLiteral("items")).toArray().size(), 0);
    list.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    a.write(protocol::encodeFrame(list));
    QTRY_VERIFY_WITH_TIMEOUT(a.bytesAvailable() > 0, 3000);
    frames.clear();
    QVERIFY(decoderA.feed(a.readAll(), &frames, &error));
    const QJsonArray items = frames.front().body.value(QStringLiteral("items")).toArray();
    QCOMPARE(items.size(), 1);
    QCOMPARE(items.at(0).toObject().value(QStringLiteral("id")).toString(), fileId);

    protocol::Envelope get;
    get.kind = QStringLiteral("request");
    get.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    get.operation = QStringLiteral("transfer.outgoing.get");
    get.body = {{QStringLiteral("fileId"), fileId},
        {QStringLiteral("offset"), 5}};
    const auto queued = repository.outgoingFile(idA, fileId).value();
    QCOMPARE(server.outgoingBytesSent(queued), -1);
    qint64 startingOffset = -1;
    connect(&server, &NetworkServer::outgoingFilesChanged, this, [&]() {
        startingOffset = server.outgoingBytesSent(queued);
    });
    a.write(protocol::encodeFrame(get));
    QTRY_VERIFY_WITH_TIMEOUT(a.bytesAvailable() >= 4, 3000);
    const QByteArray header = a.read(4);
    QCOMPARE(header.size(), 4);
    const quint32 length = qFromBigEndian<quint32>(
        reinterpret_cast<const uchar *>(header.constData()));
    QVERIFY(length > 0 && length <= protocol::MaxControlBytes);
    QTRY_VERIFY_WITH_TIMEOUT(a.bytesAvailable() >= length, 3000);
    const auto response = protocol::decodePayload(a.read(length));
    QVERIFY2(response.envelope.has_value(), qPrintable(response.error));
    QCOMPARE(response.envelope->kind, QStringLiteral("response"));
    QCOMPARE(response.envelope->requestId, get.id);
    QCOMPARE(response.envelope->body.value(QStringLiteral("sha256")).toString(), sha256);
    QCOMPARE(response.envelope->body.value(QStringLiteral("offset")).toInt(), 5);
    QTRY_VERIFY_WITH_TIMEOUT(a.bytesAvailable() >= bytes.size() - 5, 3000);
    QCOMPARE(startingOffset, 5);
    QCOMPARE(a.read(bytes.size() - 5), bytes.mid(5));
    QTRY_VERIFY_WITH_TIMEOUT(a.state() == QAbstractSocket::UnconnectedState, 3000);

    protocol::Envelope ack;
    ack.kind = QStringLiteral("request");
    ack.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    ack.operation = QStringLiteral("transfer.outgoing.ack");
    ack.body = {{QStringLiteral("fileId"), fileId}};
    b.write(protocol::encodeFrame(ack));
    QTRY_VERIFY_WITH_TIMEOUT(b.bytesAvailable() > 0, 3000);
    frames.clear();
    QVERIFY(decoderB.feed(b.readAll(), &frames, &error));
    QCOMPARE(frames.front().kind, QStringLiteral("error"));
    QVERIFY(repository.outgoingFile(idA, fileId).has_value());

    QSslSocket aAgain;
    configureClient(aAgain, *phoneA);
    aAgain.connectToHostEncrypted(QStringLiteral("127.0.0.1"), server.port());
    QTRY_VERIFY_WITH_TIMEOUT(aAgain.isEncrypted(), 5000);
    hello.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    hello.body.insert(QStringLiteral("deviceId"), idA);
    aAgain.write(protocol::encodeFrame(hello));
    QTRY_VERIFY_WITH_TIMEOUT(aAgain.bytesAvailable() > 0, 3000);
    protocol::FrameDecoder decoderAgain;
    frames.clear();
    QVERIFY(decoderAgain.feed(aAgain.readAll(), &frames, &error));
    QCOMPARE(frames.front().kind, QStringLiteral("hello"));
    ack.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    aAgain.write(protocol::encodeFrame(ack));
    QTRY_VERIFY_WITH_TIMEOUT(aAgain.bytesAvailable() > 0, 3000);
    frames.clear();
    QVERIFY(decoderAgain.feed(aAgain.readAll(), &frames, &error));
    QCOMPARE(frames.front().kind, QStringLiteral("response"));
    QVERIFY(!repository.outgoingFile(idA, fileId).has_value());
    QCOMPARE(repository.transfers().first().state, QStringLiteral("completed"));

    const QString changedId = QUuid::createUuid().toString(QUuid::WithoutBraces);
    QVERIFY(repository.queueOutgoingFile({changedId, idA, path,
        QStringLiteral("sample.txt"), bytes.size(), sha256,
        QFileInfo(path).lastModified().toMSecsSinceEpoch(), {}}));
    QFile changed(path);
    QVERIFY(changed.open(QIODevice::ReadWrite | QIODevice::Truncate));
    QCOMPARE(changed.write(QByteArray(bytes.size(), 'x')), bytes.size());
    QVERIFY(changed.setFileTime(QDateTime::currentDateTimeUtc().addSecs(60),
        QFileDevice::FileModificationTime));
    changed.close();
    get.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    get.body.insert(QStringLiteral("fileId"), changedId);
    get.body.insert(QStringLiteral("offset"), 0);
    aAgain.write(protocol::encodeFrame(get));
    QTRY_VERIFY_WITH_TIMEOUT(aAgain.bytesAvailable() > 0, 3000);
    frames.clear();
    QVERIFY(decoderAgain.feed(aAgain.readAll(), &frames, &error));
    QCOMPARE(frames.front().kind, QStringLiteral("error"));
    QCOMPARE(frames.front().body.value(QStringLiteral("code")).toString(),
        QStringLiteral("CONFLICT"));

    // A writable parent can be replaced with a symlink after queueing. The
    // final filename is still a regular file, so checking isSymLink on it is
    // insufficient; the opened descriptor must resolve to the queued path.
    QDir root(directory.path());
    QVERIFY(root.mkdir(QStringLiteral("selected")));
    QVERIFY(root.mkdir(QStringLiteral("alternate")));
    const QString selectedDir = directory.filePath(QStringLiteral("selected"));
    const QString selectedPath = QDir(selectedDir).filePath(QStringLiteral("picked.txt"));
    const QString alternateDir = directory.filePath(QStringLiteral("alternate"));
    const QString alternatePath = QDir(alternateDir).filePath(QStringLiteral("picked.txt"));
    const QByteArray selectedBytes("private selected bytes");
    QFile selected(selectedPath);
    QVERIFY(selected.open(QIODevice::WriteOnly));
    QCOMPARE(selected.write(selectedBytes), selectedBytes.size());
    QVERIFY(selected.flush());
    QVERIFY(selected.setFileTime(QDateTime::fromSecsSinceEpoch(1700000000),
        QFileDevice::FileModificationTime));
    selected.close();
    const QDateTime selectedTime = QFileInfo(selectedPath).lastModified();
    const QString repointedId = QUuid::createUuid().toString(QUuid::WithoutBraces);
    QVERIFY(repository.queueOutgoingFile({repointedId, idA, selectedPath,
        QStringLiteral("picked.txt"), selectedBytes.size(),
        QString::fromLatin1(QCryptographicHash::hash(selectedBytes,
            QCryptographicHash::Sha256).toHex()), selectedTime.toMSecsSinceEpoch(), {}}));
    QFile alternate(alternatePath);
    QVERIFY(alternate.open(QIODevice::WriteOnly));
    QCOMPARE(alternate.write(QByteArray(selectedBytes.size(), 'z')),
        selectedBytes.size());
    QVERIFY(alternate.flush());
    QVERIFY(alternate.setFileTime(selectedTime, QFileDevice::FileModificationTime));
    alternate.close();
    QVERIFY(root.rename(QStringLiteral("selected"), QStringLiteral("selected-old")));
    QVERIFY(QFile::link(alternateDir, selectedDir));
    QCOMPARE(QFileInfo(selectedPath).lastModified().toMSecsSinceEpoch(),
        selectedTime.toMSecsSinceEpoch());
    get.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    get.body.insert(QStringLiteral("fileId"), repointedId);
    aAgain.write(protocol::encodeFrame(get));
    QTRY_VERIFY_WITH_TIMEOUT(aAgain.bytesAvailable() > 0, 3000);
    frames.clear();
    QVERIFY(decoderAgain.feed(aAgain.readAll(), &frames, &error));
    QCOMPARE(frames.front().kind, QStringLiteral("error"));
    QCOMPARE(frames.front().body.value(QStringLiteral("code")).toString(),
        QStringLiteral("CONFLICT"));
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


void NetworkPairingTest::phoneControlsRequireFreshAuthorizedStatus()
{
    DeviceRepository repository(QStringLiteral(":memory:"));
    QString error;
    const auto desktop = generateDesktopIdentity(&error);
    const auto phone = generateDesktopIdentity(&error);
    QVERIFY(desktop && phone);
    const QString deviceId = QUuid::createUuid().toString(QUuid::WithoutBraces);
    QVERIFY(repository.addDevice({deviceId, QStringLiteral("Phone"), QStringLiteral("android"), phone->certificateSha256, {}}));
    NetworkServer server(&repository);
    QVERIFY(server.start(*desktop, &error, 0));
    QVERIFY(!server.queuePhoneControl(deviceId, QStringLiteral("ring"), QStringLiteral("on")).isEmpty());
    QSslSocket client;
    configureClient(client, *phone);
    client.connectToHostEncrypted(QStringLiteral("127.0.0.1"), server.port());
    QTRY_VERIFY_WITH_TIMEOUT(client.isEncrypted(), 5000);
    protocol::FrameDecoder decoder;
    QVector<protocol::Envelope> received;
    auto exchange = [&](const QString &operation, const QJsonObject &body, const QString &kind = QStringLiteral("request")) {
        protocol::Envelope frame;
        frame.kind = kind; frame.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
        frame.operation = operation; frame.body = body;
        received.clear(); client.write(protocol::encodeFrame(frame));
        QTRY_VERIFY_WITH_TIMEOUT(client.bytesAvailable() > 0, 3000);
        QVERIFY(decoder.feed(client.readAll(), &received, &error));
        QVERIFY(!received.isEmpty());
    };
    exchange({}, {{QStringLiteral("deviceId"), deviceId},
        {QStringLiteral("capabilities"), QJsonArray{QStringLiteral("phone.controls"), QStringLiteral("phone.sync"), QStringLiteral("notifications.forward"), QStringLiteral("notifications.actions")}}}, QStringLiteral("hello"));
    QVERIFY(!server.isConnected(deviceId));
    QVERIFY(!server.phoneState(deviceId).value(QStringLiteral("controlsReady")).toBool());
    QJsonObject status{{QStringLiteral("battery"), 65}, {QStringLiteral("sound"), QStringLiteral("normal")},
        {QStringLiteral("mediaTitle"), QString()}, {QStringLiteral("mediaArtist"), QString()}};
    for (const QString &key : {QStringLiteral("dnd"), QStringLiteral("dndOwned"), QStringLiteral("policyAccess"),
        QStringLiteral("mediaEnabled"), QStringLiteral("mediaAccess"), QStringLiteral("mediaActive"),
        QStringLiteral("mediaPlaying"), QStringLiteral("ringing")}) status.insert(key, false);
    auto invalid = status; invalid.insert(QStringLiteral("battery"), 101);
    exchange(QStringLiteral("phone.status"), invalid);
    QCOMPARE(received.front().kind, QStringLiteral("error"));
    QVERIFY(repository.phoneStatus(deviceId).isEmpty());
    exchange(QStringLiteral("phone.status"), status);
    QCOMPARE(received.front().kind, QStringLiteral("response"));
    QVERIFY(server.phoneState(deviceId).value(QStringLiteral("controlsReady")).toBool());
    QImage wallpaper(128, 256, QImage::Format_RGB32);
    wallpaper.fill(Qt::darkCyan);
    QByteArray wallpaperJpeg;
    QBuffer wallpaperBuffer(&wallpaperJpeg);
    QVERIFY(wallpaperBuffer.open(QIODevice::WriteOnly));
    QVERIFY(wallpaper.save(&wallpaperBuffer, "JPEG"));
    status.insert(QStringLiteral("wallpaperState"), QStringLiteral("ready"));
    status.insert(QStringLiteral("wallpaperJpeg"), QString::fromLatin1(wallpaperJpeg.toBase64()));
    exchange(QStringLiteral("phone.status"), status);
    QCOMPARE(received.front().kind, QStringLiteral("response"));
    const auto wallpaperUrl = repository.phoneStatus(deviceId).value(QStringLiteral("wallpaperUrl")).toString();
    QVERIFY(wallpaperUrl.startsWith(QStringLiteral("data:image/jpeg;base64,")));
    for (const auto &badWallpaper : {QStringLiteral("invalid!"), QString(32769, QLatin1Char('A'))}) {
        auto bad = status; bad.insert(QStringLiteral("wallpaperJpeg"), badWallpaper);
        exchange(QStringLiteral("phone.status"), bad);
        QCOMPARE(received.front().kind, QStringLiteral("error"));
        QCOMPARE(repository.phoneStatus(deviceId).value(QStringLiteral("wallpaperUrl")).toString(), wallpaperUrl);
    }
    status.insert(QStringLiteral("wallpaperState"), QStringLiteral("permission"));
    status.insert(QStringLiteral("wallpaperJpeg"), QString());
    exchange(QStringLiteral("phone.status"), status);
    QCOMPARE(received.front().kind, QStringLiteral("response"));
    QVERIFY(repository.phoneStatus(deviceId).value(QStringLiteral("wallpaperUrl")).toString().isEmpty());
    QVERIFY(!server.queuePhoneControl(deviceId, QStringLiteral("unsupported"), QStringLiteral("on")).isEmpty());
    QVERIFY(!server.queuePhoneControl(QStringLiteral("other"), QStringLiteral("ring"), QStringLiteral("on")).isEmpty());
    QVERIFY(server.queuePhoneControl(deviceId, QStringLiteral("ring"), QStringLiteral("on")).isEmpty());
    QVERIFY(!server.queuePhoneControl(deviceId, QStringLiteral("ring"), QStringLiteral("on")).isEmpty());
    exchange(QStringLiteral("phone.status"), status);
    const QJsonArray commands = received.front().body.value(QStringLiteral("commands")).toArray();
    QCOMPARE(commands.size(), 1);
    const auto command = commands.first().toObject();
    QCOMPARE(command.value(QStringLiteral("action")).toString(), QStringLiteral("ring"));
    exchange(QStringLiteral("phone.status"), status);
    QVERIFY(received.front().body.value(QStringLiteral("commands")).toArray().isEmpty());
    exchange(QStringLiteral("phone.control.result"), {{QStringLiteral("id"), command.value(QStringLiteral("id"))},
        {QStringLiteral("error"), QStringLiteral("Permission required")}});
    QVERIFY(!server.phoneState(deviceId).value(QStringLiteral("pending")).toBool());
    QCOMPARE(server.phoneState(deviceId).value(QStringLiteral("controlError")).toString(), QStringLiteral("Permission required"));
    QVERIFY(server.queuePhoneControl(deviceId, QStringLiteral("sync"), QStringLiteral("all")).isEmpty());
    exchange(QStringLiteral("phone.status"), status);
    const auto sync = received.front().body.value(QStringLiteral("commands")).toArray().first().toObject();
    QCOMPARE(sync.value(QStringLiteral("action")).toString(), QStringLiteral("sync"));
    exchange(QStringLiteral("phone.control.result"), {{QStringLiteral("id"), sync.value(QStringLiteral("id"))}, {QStringLiteral("error"), QString()}});
    status.insert(QStringLiteral("syncing"), false);
    status.insert(QStringLiteral("syncError"), QString());
    status.insert(QStringLiteral("syncVersion"), QUuid::createUuid().toString(QUuid::WithoutBraces));
    exchange(QStringLiteral("phone.status"), status);
    QCOMPARE(repository.phoneStatus(deviceId).value(QStringLiteral("syncVersion")).toString(), status.value(QStringLiteral("syncVersion")).toString());

    const QString actionId = QUuid::createUuid().toString(QUuid::WithoutBraces);
    const QJsonObject action{{"id", actionId}, {"label", "Reply"}, {"reply", true}};
    QJsonObject notice{{"sourceKey", "action-note"}, {"packageName", "org.example.app"}, {"app", "Example"},
        {"title", "Test"}, {"body", "Test notification"}, {"postedAtMs", double(QDateTime::currentMSecsSinceEpoch())},
        {"actions", QJsonArray{action}}};
    exchange(QStringLiteral("notification.upsert"), notice);
    QCOMPARE(received.front().kind, QStringLiteral("response"));
    QVERIFY(repository.notifications().first().actionsJson.contains(actionId));
    auto malformed = notice; malformed.insert("actions", QJsonArray{action, action});
    exchange(QStringLiteral("notification.upsert"), malformed);
    QCOMPARE(received.front().kind, QStringLiteral("error"));
    QVERIFY(!server.queueNotificationAction(deviceId, "action-note", actionId, "").isEmpty());
    QVERIFY(!server.queueNotificationAction("another-phone", "action-note", actionId, "Test reply").isEmpty());
    QVERIFY(!server.queueNotificationAction(deviceId, "action-note", QUuid::createUuid().toString(QUuid::WithoutBraces), "Test reply").isEmpty());
    QVERIFY(server.queueNotificationAction(deviceId, "action-note", actionId, "Test reply").isEmpty());
    exchange(QStringLiteral("phone.status"), status);
    const auto notification = received.front().body.value("commands").toArray().first().toObject();
    QCOMPARE(notification.value("action").toString(), QStringLiteral("notification"));
    QCOMPARE(QJsonDocument::fromJson(notification.value("value").toString().toUtf8()).object().value("text").toString(), QStringLiteral("Test reply"));
    exchange(QStringLiteral("phone.status"), status);
    QVERIFY(received.front().body.value("commands").toArray().isEmpty());
    exchange(QStringLiteral("phone.control.result"), {{"id", notification.value("id")}, {"error", ""}});
    exchange(QStringLiteral("notification.remove"), {{"sourceKey", "action-note"}});
    QVERIFY(!server.queueNotificationAction(deviceId, "action-note", actionId, "Test reply").isEmpty());
    // An open TCP socket is not proof the phone is still reachable.
    QTRY_VERIFY_WITH_TIMEOUT(!server.isConnected(deviceId), 18000);
    QVERIFY(client.isEncrypted());
    QCOMPARE(server.phoneState(deviceId).value("connection").toString(), QStringLiteral("reconnecting"));
    QVERIFY(!server.phoneState(deviceId).value(QStringLiteral("controlsReady")).toBool());
    QVERIFY(!server.queuePhoneControl(deviceId, QStringLiteral("ring"), QStringLiteral("on")).isEmpty());
    exchange(QStringLiteral("phone.status"), status);
    QVERIFY(server.isConnected(deviceId));
    client.disconnectFromHost();
    QTRY_VERIFY(!server.isConnected(deviceId));
    QVERIFY(!server.phoneState(deviceId).value(QStringLiteral("controlsReady")).toBool());
    QCOMPARE(server.phoneState(deviceId).value(QStringLiteral("battery")).toInt(), 65);
    QVERIFY(!server.queuePhoneControl(deviceId, QStringLiteral("ring"), QStringLiteral("on")).isEmpty());
}

QTEST_GUILESS_MAIN(NetworkPairingTest)
#include "test_network_pairing.moc"
