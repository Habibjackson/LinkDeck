#include "CommunicationFormat.h"
#include <QRegularExpression>
namespace linkdeck {
QString normalizedPhoneNumber(const QString &input)
{
    if (input.size() > 80) return {};
    QString number = input;
    number.remove(QRegularExpression(QStringLiteral("[ ().-]")));
    static const QRegularExpression valid(QStringLiteral("^\\+?[0-9]{1,32}$"));
    return valid.match(number).hasMatch() ? number : QString();
}
QByteArray smsBMessage(const QString &input, const QString &text)
{
    const QString number = normalizedPhoneNumber(input);
    if (number.isEmpty() || text.trimmed().isEmpty() || text.size() > 1600
        || text.contains(QChar::Null)) return {};
    QString body = text;
    body.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
    body.replace(QLatin1Char('\r'), QLatin1Char('\n'));
    auto lines = body.split(QLatin1Char('\n'));
    const QRegularExpression marker(QStringLiteral("^/*END:MSG"));
    for (QString &line : lines)
        if (marker.match(line).hasMatch()) line.prepend(QLatin1Char('/'));
    const QByteArray bytes = lines.join(QStringLiteral("\r\n")).toUtf8();
    return QByteArray("BEGIN:BMSG\r\nVERSION:1.0\r\nSTATUS:UNREAD\r\nTYPE:SMS_GSM\r\n"
        "FOLDER:telecom/msg/outbox\r\nBEGIN:BENV\r\nBEGIN:VCARD\r\nVERSION:2.1\r\nN:\r\nTEL:")
        + number.toUtf8() + "\r\nEND:VCARD\r\nBEGIN:BBODY\r\nCHARSET:UTF-8\r\nLENGTH:"
        + QByteArray::number(bytes.size() + 22) + "\r\nBEGIN:MSG\r\n" + bytes
        + "\r\nEND:MSG\r\nEND:BBODY\r\nEND:BENV\r\nEND:BMSG\r\n";
}
}
