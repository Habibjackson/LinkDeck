#include "CommunicationFormat.h"
#include <QRegularExpression>
#include <QTest>
using namespace linkdeck;
class CommunicationFormatTest : public QObject {
    Q_OBJECT
private slots:
    void validatesNumbers() {
        QCOMPARE(normalizedPhoneNumber(QStringLiteral("+44 (20) 1234-5678")), QStringLiteral("+442012345678"));
        for (const QString &number : {QStringLiteral(""), QStringLiteral("12\r\nTEL:99"),
            QStringLiteral("*123#"), QStringLiteral("tel:123"), QString(90, QLatin1Char('1'))})
            QVERIFY(normalizedPhoneNumber(number).isEmpty());
    }
    void encodesUnicodeAndEscapesMessageDelimiters() {
        const QByteArray message = smsBMessage(QStringLiteral("+15550101234"),
            QString::fromUtf8("Hello 👋\nEND:MSG\n/END:MSG\nlast line"));
        QVERIFY(message.contains("TEL:+15550101234\r\n"));
        QVERIFY(message.contains("\r\n/END:MSG\r\n//END:MSG\r\n"));
        const qsizetype start = message.indexOf("BEGIN:MSG\r\n");
        const qsizetype end = message.lastIndexOf("END:MSG\r\n") + 9;
        const auto match = QRegularExpression(QStringLiteral("LENGTH:(\\d+)")).match(QString::fromUtf8(message));
        QVERIFY(match.hasMatch());
        QCOMPARE(match.captured(1).toLongLong(), end - start);
        QCOMPARE(message.count("BEGIN:BMSG\r\n"), 1);
        QCOMPARE(message.count("\r\nEND:MSG\r\n"), 1);
    }
    void rejectsInvalidMessages() {
        QVERIFY(smsBMessage(QStringLiteral("123"), QStringLiteral("  ")).isEmpty());
        QVERIFY(smsBMessage(QStringLiteral("123"), QString(1601, QLatin1Char('a'))).isEmpty());
        QVERIFY(smsBMessage(QStringLiteral("123"), QString(QChar::Null)).isEmpty());
        QVERIFY(smsBMessage(QStringLiteral("12\nN:evil"), QStringLiteral("Hi")).isEmpty());
    }
};
QTEST_GUILESS_MAIN(CommunicationFormatTest)
#include "test_communication_format.moc"
