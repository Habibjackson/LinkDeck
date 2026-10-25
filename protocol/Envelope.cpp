#include "Envelope.h"

#include <QJsonDocument>
#include <QJsonParseError>
#include <QUuid>
#include <QtEndian>

#include <cmath>

namespace linkdeck::protocol {
namespace {

bool validId(const QString &id)
{
    return !id.isEmpty() && !QUuid::fromString(id).isNull();
}

bool validKind(const QString &kind)
{
    return kind == QLatin1String("hello") || kind == QLatin1String("request")
        || kind == QLatin1String("response") || kind == QLatin1String("event")
        || kind == QLatin1String("error");
}

bool integerInRange(const QJsonValue &value, double low, double high)
{
    if (!value.isDouble())
        return false;
    const double number = value.toDouble();
    return std::isfinite(number) && number >= low && number <= high
        && std::trunc(number) == number;
}

} // namespace

QByteArray encodeFrame(const Envelope &envelope)
{
    QJsonObject object{
        {QStringLiteral("major"), envelope.major},
        {QStringLiteral("minor"), envelope.minor},
        {QStringLiteral("kind"), envelope.kind},
        {QStringLiteral("id"), envelope.id},
        {QStringLiteral("body"), envelope.body},
    };
    if (!envelope.operation.isEmpty())
        object.insert(QStringLiteral("operation"), envelope.operation);
    if (!envelope.requestId.isEmpty())
        object.insert(QStringLiteral("requestId"), envelope.requestId);
    if (!envelope.eventId.isEmpty()) {
        object.insert(QStringLiteral("eventId"), envelope.eventId);
        object.insert(QStringLiteral("cursor"), envelope.cursor);
    }
    const QByteArray payload = QJsonDocument(object).toJson(QJsonDocument::Compact);
    if (payload.size() > MaxControlBytes)
        return {};

    QByteArray frame(4, Qt::Uninitialized);
    qToBigEndian<quint32>(quint32(payload.size()), reinterpret_cast<uchar *>(frame.data()));
    frame.append(payload);
    return frame;
}

DecodeResult decodePayload(const QByteArray &payload)
{
    if (payload.isEmpty() || payload.size() > MaxControlBytes)
        return {{}, QStringLiteral("invalid frame size")};

    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(payload, &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject())
        return {{}, QStringLiteral("invalid JSON object")};

    const QJsonObject object = document.object();
    const QJsonValue major = object.value(QStringLiteral("major"));
    const QJsonValue minor = object.value(QStringLiteral("minor"));
    const QJsonValue kind = object.value(QStringLiteral("kind"));
    const QJsonValue id = object.value(QStringLiteral("id"));
    const QJsonValue body = object.value(QStringLiteral("body"));
    if (!major.isDouble() || !minor.isDouble() || !kind.isString() || !id.isString()
        || !body.isObject()) {
        return {{}, QStringLiteral("missing or invalid required field")};
    }
    if (!integerInRange(major, 1, 255) || !integerInRange(minor, 0, 255)
        || !validKind(kind.toString()) || !validId(id.toString())) {
        return {{}, QStringLiteral("invalid protocol version, kind, or id")};
    }

    Envelope result;
    result.major = major.toInt();
    result.minor = minor.toInt();
    result.kind = kind.toString();
    result.id = id.toString();
    result.body = body.toObject();
    const QJsonValue operation = object.value(QStringLiteral("operation"));
    if (!operation.isUndefined() && !operation.isString())
        return {{}, QStringLiteral("invalid operation")};
    result.operation = operation.toString();
    if ((result.kind == QLatin1String("request") || result.kind == QLatin1String("event"))
        && result.operation.isEmpty()) {
        return {{}, QStringLiteral("missing operation")};
    }

    const QJsonValue requestId = object.value(QStringLiteral("requestId"));
    if (!requestId.isUndefined()) {
        if (!requestId.isString() || !validId(requestId.toString()))
            return {{}, QStringLiteral("invalid requestId")};
        result.requestId = requestId.toString();
    }
    if ((result.kind == QLatin1String("response") || result.kind == QLatin1String("error"))
        && result.requestId.isEmpty()) {
        return {{}, QStringLiteral("missing requestId")};
    }

    if (result.kind == QLatin1String("event")) {
        const QJsonValue eventId = object.value(QStringLiteral("eventId"));
        const QJsonValue cursor = object.value(QStringLiteral("cursor"));
        if (!eventId.isString() || !validId(eventId.toString())
            || !integerInRange(cursor, 0, 9007199254740991.0)) {
            return {{}, QStringLiteral("invalid event identity")};
        }
        result.eventId = eventId.toString();
        result.cursor = qint64(cursor.toDouble());
    }
    return {result, {}};
}

bool FrameDecoder::feed(const QByteArray &bytes, QVector<Envelope> *frames, QString *error)
{
    if (!frames || !error)
        return false;
    qsizetype offset = 0;
    while (offset < bytes.size()) {
        if (m_buffer.size() < 4) {
            const qsizetype count = qMin(qsizetype(4 - m_buffer.size()), bytes.size() - offset);
            m_buffer.append(bytes.constData() + offset, count);
            offset += count;
            if (m_buffer.size() < 4)
                break;
        }
        const quint32 length = qFromBigEndian<quint32>(
            reinterpret_cast<const uchar *>(m_buffer.constData()));
        if (length == 0 || length > MaxControlBytes) {
            *error = QStringLiteral("invalid frame length");
            reset();
            return false;
        }
        const qsizetype missing = qsizetype(length) + 4 - m_buffer.size();
        if (missing > 0) {
            const qsizetype count = qMin(missing, bytes.size() - offset);
            m_buffer.append(bytes.constData() + offset, count);
            offset += count;
            if (m_buffer.size() < qsizetype(length) + 4)
                break;
        }
        const DecodeResult decoded = decodePayload(m_buffer.mid(4, length));
        m_buffer.clear();
        if (!decoded.envelope) {
            *error = decoded.error;
            reset();
            return false;
        }
        frames->append(*decoded.envelope);
    }
    return true;
}

void FrameDecoder::reset()
{
    m_buffer.clear();
}

} // namespace linkdeck::protocol
