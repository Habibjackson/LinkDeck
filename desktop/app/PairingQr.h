#pragma once

#include <QQuickPaintedItem>
#include <QtQml/qqmlregistration.h>

namespace linkdeck {

class PairingQr : public QQuickPaintedItem {
    Q_OBJECT
    QML_NAMED_ELEMENT(PairingQr)
    Q_PROPERTY(QString payload READ payload WRITE setPayload NOTIFY payloadChanged)

public:
    explicit PairingQr(QQuickItem *parent = nullptr);
    QString payload() const;
    void setPayload(const QString &payload);
    void paint(QPainter *painter) override;

signals:
    void payloadChanged();

private:
    QString m_payload;
};

} // namespace linkdeck
