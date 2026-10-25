#pragma once

#include "DeviceRepository.h"
#include "NetworkServer.h"

#include <QObject>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>

namespace linkdeck {

class Service final : public QObject {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.linkdeck.Service1")

public:
    explicit Service(DeviceRepository *repository, NetworkServer *network,
        QObject *parent = nullptr);
    void setNetworkState(bool ready, const QString &detail);

public slots:
    QString Version() const;
    QVariantMap Status() const;
    QVariantList Devices() const;
    QVariantList SharedItems() const;
    bool ClearSharedItems();
    QString QueueShare(const QString &deviceId, const QString &text);
    QVariantList OutgoingShares() const;
    bool ClearOutgoingShares();
    QVariantList Notifications() const;
    bool ClearNotifications();
    int NotificationRetentionDays() const;
    bool SetNotificationRetentionDays(int days);
    QVariantList Transfers() const;
    QString TransferInbox() const;
    bool SetTransferInbox(const QString &path);
    bool ApproveTransfer(const QString &transferId);
    void RejectTransfer(const QString &transferId);
    bool ClearTransferHistory();
    QVariantList Photos() const;
    QVariantList SelectedMediaPage(int offset, int limit) const;
    bool ClearSelectedMedia();
    QString QueueSelectedMediaImport(const QString &deviceId,
        const QString &assetId);
    QString QueueSelectedMediaPreview(const QString &deviceId,
        const QString &assetId);
    QString QueueFile(const QString &deviceId, const QString &path,
        qint64 size, const QString &sha256, qint64 modifiedMs);
    QVariantList OutgoingFiles() const;
    bool CancelOutgoingFile(const QString &deviceId, const QString &fileId);
    QString BeginPairing(const QString &endpointHost);
    QVariantMap PendingPairing() const;
    bool ApprovePairing(const QString &requestId);
    void RejectPairing(const QString &requestId);
    bool RevokeDevice(const QString &id);
    void Quit();

signals:
    void DevicesChanged();
    void PendingPairingChanged();
    void StatusChanged();
    void SharedItemsChanged();
    void OutgoingSharesChanged();
    void NotificationsChanged();
    void NotificationRetentionChanged();
    void TransfersChanged();
    void PhotosChanged();
    void SelectedMediaChanged();
    void OutgoingFilesChanged();

private:
    DeviceRepository *m_repository;
    NetworkServer *m_network;
    QString m_state = QStringLiteral("initializing");
    QString m_detail = QStringLiteral("Checking secure credential storage");
    QTimer m_retentionTimer;
};

} // namespace linkdeck
