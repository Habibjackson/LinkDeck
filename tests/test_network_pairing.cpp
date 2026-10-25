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
    void importsAuthorizedMediaAndRejectsDuplicate();
    void acceptsOnlyBoundedSelectedMediaMetadata();
    void importsOnlyRequestedSelectedOriginal();
    void previewsOnlyRequestedSelectedImageWithoutImport();
    void outgoingFileIsDeviceScopedAndStreamsFromOffset();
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
            QJsonArray{QStringLiteral("notifications.forward"),
                QStringLiteral("transfer.send"), QStringLiteral("share.receive")}}};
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
    client.abort();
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

QTEST_GUILESS_MAIN(NetworkPairingTest)
#include "test_network_pairing.moc"
