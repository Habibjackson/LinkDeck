#include "PairingQr.h"

#include <QPainter>

#include <qrencode.h>

namespace linkdeck {

PairingQr::PairingQr(QQuickItem *parent) : QQuickPaintedItem(parent)
{
    setAntialiasing(false);
}

QString PairingQr::payload() const { return m_payload; }

void PairingQr::setPayload(const QString &payload)
{
    if (m_payload == payload)
        return;
    m_payload = payload;
    emit payloadChanged();
    update();
}

void PairingQr::paint(QPainter *painter)
{
    painter->fillRect(boundingRect(), Qt::white);
    const QByteArray encoded = m_payload.toUtf8().toBase64(
        QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals);
    const QByteArray bytes = QByteArrayLiteral("linkdeck://pair?data=") + encoded;
    if (bytes.isEmpty() || bytes.size() > 2048)
        return;
    QRcode *code = QRcode_encodeData(bytes.size(),
        reinterpret_cast<const unsigned char *>(bytes.constData()), 0, QR_ECLEVEL_M);
    if (!code)
        return;
    constexpr int quietZone = 4;
    const int modules = code->width + quietZone * 2;
    const qreal pixel = qFloor(qMin(width(), height()) / modules);
    if (pixel >= 1) {
        const QPointF origin((width() - pixel * modules) / 2,
            (height() - pixel * modules) / 2);
        painter->setPen(Qt::NoPen);
        painter->setBrush(Qt::black);
        for (int y = 0; y < code->width; ++y) {
            for (int x = 0; x < code->width; ++x) {
                if (code->data[y * code->width + x] & 1)
                    painter->drawRect(QRectF(origin.x() + (x + quietZone) * pixel,
                        origin.y() + (y + quietZone) * pixel, pixel, pixel));
            }
        }
    }
    QRcode_free(code);
}

} // namespace linkdeck
