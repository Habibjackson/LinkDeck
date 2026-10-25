#pragma once

#include <QByteArray>
#include <QJsonObject>
#include <QString>
#include <QVector>
#include <optional>

namespace linkdeck::protocol {

inline constexpr quint32 MaxControlBytes = 64 * 1024;

struct Envelope {
    int major = 1;
    int minor = 0;
    QString kind;
    QString id;
    QString operation;
    QString requestId;
    QString eventId;
    qint64 cursor = 0;
    QJsonObject body;
};

struct DecodeResult {
    std::optional<Envelope> envelope;
    QString error;
};

QByteArray encodeFrame(const Envelope &envelope);
DecodeResult decodePayload(const QByteArray &payload);

class FrameDecoder final {
public:
    bool feed(const QByteArray &bytes, QVector<Envelope> *frames, QString *error);
    void reset();

private:
    QByteArray m_buffer;
};

} // namespace linkdeck::protocol
