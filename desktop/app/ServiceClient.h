#pragma once

#include "DeviceListModel.h"

#include <QDBusServiceWatcher>
#include <QObject>
#include <QTimer>
#include <QtQml/qqmlregistration.h>

namespace linkdeck {

class ServiceClient final : public QObject {
    Q_OBJECT
    QML_NAMED_ELEMENT(Service)
    QML_SINGLETON
    Q_PROPERTY(bool available READ available NOTIFY stateChanged)
    Q_PROPERTY(QString state READ state NOTIFY stateChanged)
    Q_PROPERTY(QString detail READ detail NOTIFY stateChanged)
    Q_PROPERTY(int deviceCount READ deviceCount NOTIFY stateChanged)
    Q_PROPERTY(QAbstractItemModel *devices READ devices CONSTANT)
    Q_PROPERTY(QString invitation READ invitation NOTIFY pairingChanged)
    Q_PROPERTY(QVariantMap pendingPairing READ pendingPairing NOTIFY pairingChanged)
    Q_PROPERTY(QString pairingError READ pairingError NOTIFY pairingChanged)
    Q_PROPERTY(QVariantList sharedItems READ sharedItems NOTIFY sharedItemsChanged)
    Q_PROPERTY(QVariantList outgoingShares READ outgoingShares NOTIFY outgoingSharesChanged)
    Q_PROPERTY(QString shareStatus READ shareStatus NOTIFY outgoingSharesChanged)
    Q_PROPERTY(QVariantList notifications READ notifications NOTIFY notificationsChanged)
    Q_PROPERTY(int notificationRetentionDays READ notificationRetentionDays
        NOTIFY notificationRetentionChanged)
    Q_PROPERTY(QVariantList transfers READ transfers NOTIFY transfersChanged)
    Q_PROPERTY(QString transferInbox READ transferInbox NOTIFY transfersChanged)
    Q_PROPERTY(QString inboxStatus READ inboxStatus NOTIFY transfersChanged)
    Q_PROPERTY(QVariantList photos READ photos NOTIFY photosChanged)
    Q_PROPERTY(QVariantList selectedMedia READ selectedMedia NOTIFY selectedMediaChanged)
    Q_PROPERTY(bool selectedMediaHasMore READ selectedMediaHasMore
        NOTIFY selectedMediaChanged)
    Q_PROPERTY(QString photoImportStatus READ photoImportStatus
        NOTIFY selectedMediaChanged)
    Q_PROPERTY(QString photoPreviewStatus READ photoPreviewStatus
        NOTIFY selectedMediaChanged)
    Q_PROPERTY(QVariantList outgoingFiles READ outgoingFiles NOTIFY outgoingFilesChanged)
    Q_PROPERTY(QString fileStatus READ fileStatus NOTIFY outgoingFilesChanged)
    Q_PROPERTY(bool startupAvailable READ startupAvailable NOTIFY startupChanged)
    Q_PROPERTY(bool startupEnabled READ startupEnabled NOTIFY startupChanged)
    Q_PROPERTY(bool startupBusy READ startupBusy NOTIFY startupChanged)
    Q_PROPERTY(QString startupStatus READ startupStatus NOTIFY startupChanged)

public:
    explicit ServiceClient(QObject *parent = nullptr);
    bool available() const;
    QString state() const;
    QString detail() const;
    int deviceCount() const;
    QAbstractItemModel *devices();
    QString invitation() const;
    QVariantMap pendingPairing() const;
    QString pairingError() const;
    QVariantList sharedItems() const;
    QVariantList outgoingShares() const;
    QString shareStatus() const;
    QVariantList notifications() const;
    int notificationRetentionDays() const;
    QVariantList transfers() const;
    QString transferInbox() const;
    QString inboxStatus() const;
    QVariantList photos() const;
    QVariantList selectedMedia() const;
    bool selectedMediaHasMore() const;
    QString photoImportStatus() const;
    QString photoPreviewStatus() const;
    QVariantList outgoingFiles() const;
    QString fileStatus() const;
    bool startupAvailable() const;
    bool startupEnabled() const;
    bool startupBusy() const;
    QString startupStatus() const;

    Q_INVOKABLE void refresh();
    Q_INVOKABLE void revokeDevice(const QString &id);
    Q_INVOKABLE void beginPairing(const QString &endpointHost = {});
    Q_INVOKABLE void approvePairing();
    Q_INVOKABLE void rejectPairing();
    Q_INVOKABLE void clearInvitation();
    Q_INVOKABLE void clearSharedItems();
    Q_INVOKABLE void copyText(const QString &text);
    Q_INVOKABLE void queueShare(const QString &deviceId, const QString &text);
    Q_INVOKABLE void clearOutgoingShares();
    Q_INVOKABLE void clearNotifications();
    Q_INVOKABLE void setNotificationRetentionDays(int days);
    Q_INVOKABLE void approveTransfer(const QString &id);
    Q_INVOKABLE void rejectTransfer(const QString &id);
    Q_INVOKABLE void clearTransferHistory();
    Q_INVOKABLE void refreshSelectedMedia();
    Q_INVOKABLE void clearSelectedMedia();
    Q_INVOKABLE void queueSelectedMediaImport(const QString &deviceId,
        const QString &assetId);
    Q_INVOKABLE void queueSelectedMediaPreview(const QString &deviceId,
        const QString &assetId);
    Q_INVOKABLE void loadMoreSelectedMedia();
    Q_INVOKABLE void chooseTransferInbox();
    Q_INVOKABLE void resetTransferInbox();
    Q_INVOKABLE void chooseFile(const QString &deviceId);
    Q_INVOKABLE void cancelOutgoingFile(const QString &deviceId, const QString &fileId);
    Q_INVOKABLE void refreshStartup();
    Q_INVOKABLE void setStartupEnabled(bool enabled);
    Q_INVOKABLE void quitAll();

signals:
    void stateChanged();
    void pairingChanged();
    void sharedItemsChanged();
    void outgoingSharesChanged();
    void notificationsChanged();
    void notificationRetentionChanged();
    void transfersChanged();
    void photosChanged();
    void selectedMediaChanged();
    void outgoingFilesChanged();
    void startupChanged();

private slots:
    void onSelectedMediaChanged();

private:
    void setOffline();
    void fetchStatus();
    void fetchDevices();
    void fetchPendingPairing();
    void fetchSharedItems();
    void fetchOutgoingShares();
    void fetchNotifications();
    void fetchNotificationRetention();
    void fetchTransfers();
    void updateTransferInbox(const QString &path);
    void fetchPhotos();
    void fetchOutgoingFiles();

    DeviceListModel m_devices;
    QDBusServiceWatcher m_watcher;
    QTimer m_timer;
    QTimer m_invitationTimer;
    bool m_available = false;
    QString m_state = QStringLiteral("offline");
    QString m_detail = QStringLiteral("Background service is not running");
    int m_deviceCount = 0;
    QString m_invitation;
    QVariantMap m_pendingPairing;
    QString m_pairingError;
    QVariantList m_sharedItems;
    QVariantList m_outgoingShares;
    QString m_shareStatus;
    QVariantList m_notifications;
    int m_notificationRetentionDays = 7;
    QVariantList m_transfers;
    QString m_transferInbox;
    QString m_inboxStatus;
    QVariantList m_photos;
    QVariantList m_selectedMedia;
    bool m_selectedMediaHasMore = false;
    bool m_selectedMediaLoading = false;
    bool m_selectedMediaRefreshPending = false;
    QString m_photoImportStatus;
    QString m_photoPreviewStatus;
    QVariantList m_outgoingFiles;
    QString m_fileStatus;
    bool m_startupAvailable = false;
    bool m_startupEnabled = false;
    bool m_startupBusy = false;
    QString m_startupStatus;
};

} // namespace linkdeck
