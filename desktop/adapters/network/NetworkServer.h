#pragma once

#include "DesktopIdentity.h"
#include "DeviceRepository.h"
#include "Envelope.h"
#include "SafeFileReceiver.h"

#include <QDateTime>
#include <QFile>
#include <QHash>
#include <QObject>
#include <QSet>
#include <QSharedPointer>
#include <QSslServer>
#include <QTemporaryDir>
#include <QVariantMap>
#include <QVariantList>

#include <optional>

namespace linkdeck {

class NetworkServer final : public QObject {
    Q_OBJECT
public:
    explicit NetworkServer(DeviceRepository *repository, QObject *parent = nullptr,
        const QString &selectedPhotoRoot = {});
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
    QVariantList transfers() const;
    bool approveTransfer(const QString &transferId, const QString &destinationDirectory);
    void rejectTransfer(const QString &transferId);
    std::optional<FileOffer> transferOffer(const QString &transferId) const;
    bool cancelOutgoingFile(const QString &deviceId, const QString &fileId);
    bool clearSelectedMedia(const QString &deviceId = {});
    QString queueSelectedMediaPreview(const QString &deviceId,
        const QString &assetId);
    QVariantMap selectedMediaPreview(const QString &deviceId,
        const QString &assetId) const;

signals:
    void pendingPairingChanged();
    void devicesChanged();
    void sharedItemsChanged();
    void outgoingSharesChanged();
    void notificationsChanged();
    void notificationArrived(const QString &app);
    void transfersChanged();
    void importsChanged();
    void selectedMediaChanged();
    void outgoingFilesChanged();

private:
    struct PreviewRequest {
        QString id;
        QString deviceId;
        QString assetId;
        QString state;
        QString path;
        QString errorCode;
    };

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
        FileOffer transferOffer;
        QString transferRequestId;
        bool transferAwaitingApproval = false;
        bool transferReceiving = false;
        QSharedPointer<SafeFileReceiver> receiver;
        qint64 lastCheckpoint = 0;
        bool photoHashReserved = false;
        QSharedPointer<QFile> outgoingSource;
        QString outgoingFileId;
        qint64 outgoingRemaining = 0;
    };

    static QString suggestedHost();
    void onConnectionAvailable();
    void onReadyRead(QSslSocket *socket);
    void pumpOutgoingFile(QSslSocket *socket);
    void handleFrame(QSslSocket *socket, const protocol::Envelope &frame);
    void send(QSslSocket *socket, const protocol::Envelope &frame);
    void sendError(QSslSocket *socket, const QString &requestId,
        const QString &code, const QString &message);
    void clearInvitation();
    void clearPreview();

    DeviceRepository *m_repository;
    QString m_selectedPhotoRoot;
    QSslServer m_server;
    QHash<QSslSocket *, Session> m_sessions;
    QHash<QString, QSslSocket *> m_pendingTransfers;
    QSet<QString> m_photoHashesInProgress;
    QString m_certificateSha256;
    QByteArray m_token;
    QDateTime m_expiresAt;
    QSslSocket *m_pendingSocket = nullptr;
    QString m_pendingRequestId;
    QString m_pendingName;
    QString m_pendingPlatform;
    QTemporaryDir m_previewDirectory;
    std::optional<PreviewRequest> m_preview;
};

} // namespace linkdeck
