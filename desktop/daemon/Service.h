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
    void setNetworkState(const QString &issue, const QString &detail);

public slots:
    QString Version() const;
    QVariantMap Status() const;
    void RetryNetwork();
    QVariantList Devices() const;
    QString RequestPhoneSync(const QString &deviceId);
    QString InvokeNotificationAction(const QString &deviceId, const QString &sourceKey, const QString &actionId, const QString &text);
    QVariantMap PhotoFile(const QString &deviceId, const QString &assetId) const;
    QString ControlPhone(const QString &deviceId, const QString &action, const QString &value);
    QVariantMap ClipboardExchange(const QString &deviceId, const QString &token,
        const QString &action, const QString &text);
    QVariantList SharedItems() const;
    bool ClearSharedItems();
    QString QueueShare(const QString &deviceId, const QString &text);
    QVariantList OutgoingShares() const;
    bool ClearOutgoingShares();
    QVariantList Notifications() const;
    bool ClearNotifications();
    bool DismissNotifications(const QStringList &tokens);
    bool SetNotificationMuted(const QString &packageName, const QString &app, bool muted);
    bool DismissNotification(const QString &deviceId, const QString &sourceKey);
    int NotificationRetentionDays() const;
    bool SetNotificationRetentionDays(int days);
    QVariantList Transfers() const;
    QString TransferInbox() const;
    bool SetTransferInbox(const QString &path);
    bool ApproveTransfer(const QString &transferId);
    bool StopIncomingFile(const QString &transferId);
    void RejectTransfer(const QString &transferId);
    bool ClearTransferHistory();
    QVariantList Photos() const;
    QVariantList SelectedMediaPage(int offset, int limit) const;
    QVariantList PhoneContactsPage(int offset, int limit, const QString &search) const;
    QVariantMap PhoneContactForNumber(const QString &number) const;
    QVariantList DialerContacts(const QString &number) const;
    QVariantList RecentPhoneCalls() const;
    bool ClearSelectedMedia();
    QString QueueSelectedMediaImport(const QString &deviceId,
        const QString &assetId);
    QString QueueSelectedMediaPreview(const QString &deviceId,
        const QString &assetId);
    QString QueueFile(const QString &deviceId, const QString &path,
        qint64 size, const QString &sha256, qint64 modifiedMs);
    QVariantList OutgoingFiles() const;
    bool CancelOutgoingFile(const QString &deviceId, const QString &fileId);
    bool CancelInvitation(const QString &token);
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
    void networkRetryRequested();
    void SharedItemsChanged();
    void OutgoingSharesChanged();
    void NotificationsChanged();
    void NotificationRetentionChanged();
    void TransfersChanged();
    void PhotosChanged();
    void SelectedMediaChanged();
    void PhonePeopleChanged();
    void OutgoingFilesChanged();

private:
    bool canRetryNetwork() const;
    DeviceRepository *m_repository;
    NetworkServer *m_network;
    QString m_state = QStringLiteral("initializing");
    QString m_networkIssue;
    QString m_detail = QStringLiteral("Checking secure credential storage");
    QTimer m_retentionTimer;
    QTemporaryDir m_notificationIcons;
};

} // namespace linkdeck
