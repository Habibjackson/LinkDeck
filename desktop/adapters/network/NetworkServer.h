#pragma once

#include "DesktopIdentity.h"
#include "DeviceRepository.h"
#include "Envelope.h"

#include <QDateTime>
#include <QHash>
#include <QObject>
#include <QSet>
#include <QSslServer>
#include <QVariantMap>

namespace linkdeck {

class NetworkServer final : public QObject {
    Q_OBJECT
public:
    explicit NetworkServer(DeviceRepository *repository, QObject *parent = nullptr);
    ~NetworkServer() override;

    bool start(const DesktopIdentity &identity, QString *error, quint16 listenPort = 24801);
    bool isListening() const;
    quint16 port() const;
    bool isConnected(const QString &deviceId) const;
    QString beginPairing(const QString &endpointHost = {});
    QVariantMap pendingPairing() const;
    bool approvePairing(const QString &requestId);
    void rejectPairing(const QString &requestId);
    void disconnectDevice(const QString &deviceId);

signals:
    void pendingPairingChanged();
    void devicesChanged();
    void sharedItemsChanged();
    void notificationsChanged();
    void notificationArrived(const QString &app);

private:
    struct Session {
        protocol::FrameDecoder decoder;
        QString fingerprint;
        QString deviceId;
        bool authenticated = false;
        bool helloReceived = false;
        QSet<QString> capabilities;
        bool snapshotOpen = false;
        QString snapshotId;
        QSet<QString> snapshotKeys;
    };

    static QString suggestedHost();
    void onConnectionAvailable();
    void onReadyRead(QSslSocket *socket);
    void handleFrame(QSslSocket *socket, const protocol::Envelope &frame);
    void send(QSslSocket *socket, const protocol::Envelope &frame);
    void sendError(QSslSocket *socket, const QString &requestId,
        const QString &code, const QString &message);
    void clearInvitation();

    DeviceRepository *m_repository;
    QSslServer m_server;
    QHash<QSslSocket *, Session> m_sessions;
    QString m_certificateSha256;
    QByteArray m_token;
    QDateTime m_expiresAt;
    QSslSocket *m_pendingSocket = nullptr;
    QString m_pendingRequestId;
    QString m_pendingName;
    QString m_pendingPlatform;
};

} // namespace linkdeck
