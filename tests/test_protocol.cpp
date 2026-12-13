#include "Envelope.h"

#include <QTest>
#include <QFile>
#include <QUuid>
#include <QtEndian>

using namespace linkdeck::protocol;

class ProtocolTest : public QObject {
    Q_OBJECT

private slots:
    void fragmentedRoundTrip();
    void rejectsOversizedFrame();
    void rejectsMalformedEvent();
    void rejectsFractionalVersion();
    void decodesMultipleFramesFromOneRead();
    void sharedFixtures();
};

void ProtocolTest::fragmentedRoundTrip()
{
    Envelope input;
    input.kind = QStringLiteral("request");
    input.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    input.operation = QStringLiteral("device.hello");
    input.body = {{QStringLiteral("name"), QStringLiteral("phone")}};
    const QByteArray encoded = encodeFrame(input);
    QVERIFY(!encoded.isEmpty());

    FrameDecoder decoder;
    QVector<Envelope> frames;
    QString error;
    QVERIFY(decoder.feed(encoded.left(3), &frames, &error));
    QCOMPARE(frames.size(), 0);
    QVERIFY(decoder.feed(encoded.mid(3), &frames, &error));
    QCOMPARE(frames.size(), 1);
    QCOMPARE(frames.front().operation, input.operation);
    QCOMPARE(frames.front().body.value(QStringLiteral("name")).toString(), QStringLiteral("phone"));
}

void ProtocolTest::rejectsOversizedFrame()
{
    QByteArray frame(4, '\0');
    qToBigEndian<quint32>(MaxControlBytes + 1, reinterpret_cast<uchar *>(frame.data()));
    FrameDecoder decoder;
    QVector<Envelope> frames;
    QString error;
    QVERIFY(!decoder.feed(frame, &frames, &error));
    QCOMPARE(error, QStringLiteral("invalid frame length"));
}

void ProtocolTest::rejectsMalformedEvent()
{
    const QByteArray payload = R"({"major":1,"minor":0,"kind":"event","id":"11111111-1111-1111-1111-111111111111","operation":"notification.posted","body":{}})";
    const DecodeResult decoded = decodePayload(payload);
    QVERIFY(!decoded.envelope.has_value());
    QCOMPARE(decoded.error, QStringLiteral("invalid event identity"));
}

void ProtocolTest::rejectsFractionalVersion()
{
    const QByteArray payload = R"({"major":1.5,"minor":0,"kind":"hello","id":"11111111-1111-1111-1111-111111111111","body":{}})";
    const DecodeResult decoded = decodePayload(payload);
    QVERIFY(!decoded.envelope.has_value());
    QCOMPARE(decoded.error, QStringLiteral("invalid protocol version, kind, or id"));
}

void ProtocolTest::decodesMultipleFramesFromOneRead()
{
    Envelope input;
    input.kind = QStringLiteral("hello");
    input.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    const QByteArray frame = encodeFrame(input);
    FrameDecoder decoder;
    QVector<Envelope> frames;
    QString error;
    QVERIFY(decoder.feed(frame + frame, &frames, &error));
    QCOMPARE(frames.size(), 2);
    QCOMPARE(frames[0].id, input.id);
    QCOMPARE(frames[1].id, input.id);
}

void ProtocolTest::sharedFixtures()
{
    for (const QString &fileName : {QStringLiteral("hello-v1.json"),
             QStringLiteral("event-v1.json"), QStringLiteral("clipboard-v1.json")}) {
        QFile file(QStringLiteral(LINKDECK_FIXTURE_DIR) + QLatin1Char('/') + fileName);
        QVERIFY(file.open(QIODevice::ReadOnly));
        const DecodeResult decoded = decodePayload(file.readAll());
        QVERIFY2(decoded.envelope.has_value(), qPrintable(decoded.error));
        QCOMPARE(decoded.envelope->major, 1);
    }
}

QTEST_MAIN(ProtocolTest)
#include "test_protocol.moc"
