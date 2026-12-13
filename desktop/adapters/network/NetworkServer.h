#pragma once

#include "DesktopIdentity.h"
#include "DeviceRepository.h"
#include "Envelope.h"
#include "SafeFileReceiver.h"

#include <QDeadlineTimer>
#include <QElapsedTimer>
#include <QTimer>
#include <QFile>
#include <QHash>
#include <QJsonObject>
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
    QVariantMap phoneState(const QString &deviceId) const;
    QString queueNotificationAction(const QString &deviceId, const QString &sourceKey, const QString &actionId, const QString &text);
    QString queuePhoneControl(const QString &deviceId, const QString &action, const QString &value);
    QString beginPairing(const QString &endpointHost = {});
    bool cancelInvitation(const QString &token);
    QVariantMap pendingPairing() const;
    bool approvePairing(const QString &requestId);
    void rejectPairing(const QString &requestId);
    QVariantMap clipboardExchange(const QString &deviceId, const QString &token,
        const QString &action, const QString &text);
    void disconnectDevice(const QString &deviceId);
    QVariantList transfers() const;
    bool approveTransfer(const QString &transferId, const QString &destinationDirectory);
    bool stopIncomingFile(const QString &transferId);
    void rejectTransfer(const QString &transferId);
    std::optional<FileOffer> transferOffer(const QString &transferId) const;
    qint64 outgoingBytesSent(const OutgoingFile &file) const;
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
    void notificationArrived(const QString &app, const QString &title,
        const QString &body, const QByteArray &appIconPng);
    void transfersChanged();
    void importsChanged();
    void selectedMediaChanged();
    void phonePeopleChanged();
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

    struct PhoneCommand {
        QString id;
        QString action;
        QString value;
        qint64 createdAt = 0;
        bool delivered = false;
    };
    struct Session {
        protocol::FrameDecoder decoder;
        QString fingerprint;
        QString deviceId;
        QString clipboardToken;
        bool authenticated = false;
        bool helloReceived = false;
        qint64 lastActivity = 0;
        qint64 lastPhoneStatus = -1;
        QSet<QString> capabilities;
        bool snapshotOpen = false;
        QString snapshotId;
        QSet<QString> snapshotKeys;
        QString mediaSnapshotId;
        int mediaUpdates = 0;
        QString contactsSnapshotId;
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

    // A request handler runs only for an authenticated session that has
    // completed hello. Handlers live in NetworkServer<Feature>.cpp.
    using RequestHandler = void (NetworkServer::*)(QSslSocket *socket, Session &session,
        const protocol::Envelope &frame);
    static RequestHandler requestHandler(const QString &operation);

    static QString suggestedHost();
    void onConnectionAvailable();
    void onReadyRead(QSslSocket *socket);
    void pumpOutgoingFile(QSslSocket *socket);
    void handleFrame(QSslSocket *socket, const protocol::Envelope &frame);
    void send(QSslSocket *socket, const protocol::Envelope &frame);
    void respond(QSslSocket *socket, const QString &requestId, const QJsonObject &body = {});
    void sendError(QSslSocket *socket, const QString &requestId,
        const QString &code, const QString &message);

    // Session setup (NetworkServer.cpp)
    void handlePairBegin(QSslSocket *socket, const protocol::Envelope &frame);
    void handleHello(QSslSocket *socket, Session &session, const protocol::Envelope &frame);
    void handleSessionPing(QSslSocket *socket, Session &session, const protocol::Envelope &frame);

    // Phone state and controls (NetworkServerPhone.cpp)
    void handlePhoneRequest(QSslSocket *socket, Session &session, const protocol::Envelope &frame);
    bool handlePhoneStatus(QSslSocket *socket, Session &session, const protocol::Envelope &frame,
        QJsonObject *responseBody);
    bool handlePhoneControlResult(QSslSocket *socket, Session &session,
        const protocol::Envelope &frame);

    // Phone media catalog, imports and previews (NetworkServerMedia.cpp)
    void handleMediaCatalogBegin(QSslSocket *socket, Session &session, const protocol::Envelope &frame);
    void handleMediaCatalogEnd(QSslSocket *socket, Session &session, const protocol::Envelope &frame);
    void handleMediaCatalogClear(QSslSocket *socket, Session &session, const protocol::Envelope &frame);
    void handleMediaCatalogUpsert(QSslSocket *socket, Session &session, const protocol::Envelope &frame);
    void handleMediaImportList(QSslSocket *socket, Session &session, const protocol::Envelope &frame);
    void handleMediaImportFail(QSslSocket *socket, Session &session, const protocol::Envelope &frame);
    void handleMediaPreviewList(QSslSocket *socket, Session &session, const protocol::Envelope &frame);
    void handleMediaPreviewFail(QSslSocket *socket, Session &session, const protocol::Envelope &frame);

    // Contacts and recent calls (NetworkServerPeople.cpp)
    void handleContactsBegin(QSslSocket *socket, Session &session, const protocol::Envelope &frame);
    void handleContactsBatch(QSslSocket *socket, Session &session, const protocol::Envelope &frame);
    void handleContactsEnd(QSslSocket *socket, Session &session, const protocol::Envelope &frame);
    void handleContactsClear(QSslSocket *socket, Session &session, const protocol::Envelope &frame);
    void handleCallsReplace(QSslSocket *socket, Session &session, const protocol::Envelope &frame);

    // File transfers in both directions (NetworkServerTransfer.cpp)
    void handleOutgoingFileList(QSslSocket *socket, Session &session, const protocol::Envelope &frame);
    void handleOutgoingFileGet(QSslSocket *socket, Session &session, const protocol::Envelope &frame);
    void handleOutgoingFileAck(QSslSocket *socket, Session &session, const protocol::Envelope &frame);
    void handleTransferOffer(QSslSocket *socket, Session &session, const protocol::Envelope &frame);
    void handleTransferFinish(QSslSocket *socket, Session &session, const protocol::Envelope &frame);
    bool offerAllowed(const Session &session, const FileOffer &offer, double declaredSize,
        const QDate &captureDate) const;
    QString automaticDestination(const FileOffer &offer, const QDate &captureDate) const;
    void failVerifiedTransfer(Session &session, const QString &code);

    // Text and link sharing (NetworkServerShare.cpp)
    void handleClipboard(QSslSocket *socket, Session &session, const protocol::Envelope &frame);
    void handleShareText(QSslSocket *socket, Session &session, const protocol::Envelope &frame);
    void handleOutgoingShareList(QSslSocket *socket, Session &session, const protocol::Envelope &frame);
    void handleOutgoingShareAck(QSslSocket *socket, Session &session, const protocol::Envelope &frame);

    // Notification forwarding (NetworkServerNotifications.cpp)
    void handleNotificationRequest(QSslSocket *socket, Session &session,
        const protocol::Envelope &frame);
    void handleNotificationSnapshotEnd(QSslSocket *socket, Session &session,
        const protocol::Envelope &frame);
    void handleNotificationRemove(QSslSocket *socket, Session &session,
        const protocol::Envelope &frame, const QString &sourceKey);
    void handleNotificationUpsert(QSslSocket *socket, Session &session,
        const protocol::Envelope &frame, const QString &sourceKey);
    void clearInvitation();
    void clearPreview();

    DeviceRepository *m_repository;
    QString m_selectedPhotoRoot;
    QSslServer m_server;
    QHash<QSslSocket *, Session> m_sessions;
    QElapsedTimer m_clock;
    struct ClipboardSession {
        QString deviceId, token;
        QSslSocket *phone = nullptr;
        QString toDesktop, toPhone;
        QDeadlineTimer desktopLease, phoneLease, expiry;
        bool expired() const {
            return expiry.hasExpired() || desktopLease.hasExpired() || (phone && phoneLease.hasExpired());
        }
    } m_clipboard;
    QTimer m_presenceTimer;
    QHash<QString, PhoneCommand> m_phoneCommands;
    QHash<QString, QString> m_phoneControlErrors;
    QHash<QString, QSslSocket *> m_pendingTransfers;
    QSet<QString> m_photoHashesInProgress;
    QString m_certificateSha256;
    QByteArray m_token;
    QDeadlineTimer m_invitationDeadline;
    QSslSocket *m_pendingSocket = nullptr;
    QString m_pendingRequestId;
    QString m_pendingName;
    QString m_pendingPlatform;
    QTemporaryDir m_previewDirectory;
    std::optional<PreviewRequest> m_preview;
};

} // namespace linkdeck
