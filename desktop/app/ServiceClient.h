#pragma once

#include "DeviceListModel.h"

#include <QCache>
#include <QElapsedTimer>
#include <QDBusServiceWatcher>
#include <QObject>
#include <QTimer>
#include <QUrl>
#include <QFuture>
#include <QtQml/qqmlregistration.h>

namespace linkdeck {

class ServiceClient final : public QObject {
    Q_OBJECT
    QML_NAMED_ELEMENT(Service)
    QML_SINGLETON
    Q_PROPERTY(QString syncStatus READ syncStatus NOTIFY stateChanged)
    Q_PROPERTY(QString notificationActionKey READ notificationActionKey NOTIFY notificationsChanged)
    Q_PROPERTY(QString notificationActionStatus READ notificationActionStatus NOTIFY notificationsChanged)
    Q_PROPERTY(bool photoOpening READ photoOpening NOTIFY selectedMediaChanged)
    Q_PROPERTY(int listeningPort READ listeningPort NOTIFY stateChanged)
    Q_PROPERTY(QString networkIssue READ networkIssue NOTIFY stateChanged)
    Q_PROPERTY(bool canRetryNetwork READ canRetryNetwork NOTIFY stateChanged)
    Q_PROPERTY(bool devicesCurrent READ devicesCurrent NOTIFY stateChanged)
    Q_PROPERTY(bool available READ available NOTIFY stateChanged)
    Q_PROPERTY(QString state READ state NOTIFY stateChanged)
    Q_PROPERTY(QVariantList deviceInfo READ deviceInfo NOTIFY stateChanged)
    Q_PROPERTY(QString phoneControlStatus READ phoneControlStatus NOTIFY stateChanged)
    Q_PROPERTY(QString detail READ detail NOTIFY stateChanged)
    Q_PROPERTY(int deviceCount READ deviceCount NOTIFY stateChanged)
    Q_PROPERTY(QAbstractItemModel *devices READ devices CONSTANT)
    Q_PROPERTY(QString invitation READ invitation NOTIFY pairingChanged)
    Q_PROPERTY(QString manualPairingCode READ manualPairingCode NOTIFY pairingChanged)
    Q_PROPERTY(QVariantMap pendingPairing READ pendingPairing NOTIFY pairingChanged)
    Q_PROPERTY(QString pairingError READ pairingError NOTIFY pairingChanged)
    Q_PROPERTY(QVariantList sharedItems READ sharedItems NOTIFY sharedItemsChanged)
    Q_PROPERTY(QVariantList outgoingShares READ outgoingShares NOTIFY outgoingSharesChanged)
    Q_PROPERTY(QString shareStatus READ shareStatus NOTIFY outgoingSharesChanged)
    Q_PROPERTY(QVariantMap mutedNotificationApps READ mutedNotificationApps NOTIFY stateChanged)
    Q_PROPERTY(QVariantList notifications READ notifications NOTIFY notificationsChanged)
    Q_PROPERTY(int notificationRetentionDays READ notificationRetentionDays
        NOTIFY notificationRetentionChanged)
    Q_PROPERTY(QVariantList transfers READ transfers NOTIFY transfersChanged)
    Q_PROPERTY(QString transferInbox READ transferInbox NOTIFY transfersChanged)
    Q_PROPERTY(QString inboxStatus READ inboxStatus NOTIFY transfersChanged)
    Q_PROPERTY(QVariantList photos READ photos NOTIFY photosChanged)
    Q_PROPERTY(QVariantList selectedMedia READ selectedMedia NOTIFY selectedMediaChanged)
    Q_PROPERTY(QVariantList phoneContacts READ phoneContacts NOTIFY phonePeopleChanged)
    Q_PROPERTY(QVariantList dialerMatches READ dialerMatches NOTIFY dialerMatchesChanged)
    Q_PROPERTY(QString dialerQuery READ dialerQuery NOTIFY dialerMatchesChanged)
    Q_PROPERTY(bool phoneContactsHasMore READ phoneContactsHasMore
        NOTIFY phonePeopleChanged)
    Q_PROPERTY(QVariantList recentPhoneCalls READ recentPhoneCalls
        NOTIFY phonePeopleChanged)
    Q_PROPERTY(bool selectedMediaHasMore READ selectedMediaHasMore
        NOTIFY selectedMediaChanged)
    Q_PROPERTY(QString photoImportStatus READ photoImportStatus
        NOTIFY selectedMediaChanged)
    Q_PROPERTY(QString photoPreviewStatus READ photoPreviewStatus
        NOTIFY selectedMediaChanged)
    Q_PROPERTY(QVariantList outgoingFiles READ outgoingFiles NOTIFY outgoingFilesChanged)
    Q_PROPERTY(QVariantList selectedFiles READ selectedFiles NOTIFY fileSelectionChanged)
    Q_PROPERTY(QString selectionMessage READ selectionMessage NOTIFY fileSelectionChanged)
    Q_PROPERTY(bool preparingFiles READ preparingFiles NOTIFY fileSelectionChanged)
    Q_PROPERTY(int fileProgress READ fileProgress NOTIFY fileProgressChanged)
    Q_PROPERTY(QString fileStatus READ fileStatus NOTIFY outgoingFilesChanged)
    Q_PROPERTY(bool startupAvailable READ startupAvailable NOTIFY startupChanged)
    Q_PROPERTY(bool startupEnabled READ startupEnabled NOTIFY startupChanged)
    Q_PROPERTY(bool startupBusy READ startupBusy NOTIFY startupChanged)
    Q_PROPERTY(QString startupStatus READ startupStatus NOTIFY startupChanged)

public:
    explicit ServiceClient(QObject *parent = nullptr);
    ~ServiceClient() override;
    int listeningPort() const { return m_listeningPort; }
    QString networkIssue() const { return m_networkIssue; }
    bool canRetryNetwork() const { return m_canRetryNetwork; }
    bool devicesCurrent() const { return m_devicesCurrent; }
    bool available() const;
    QString syncStatus() const { return m_syncStatus; }
    QString notificationActionKey() const { return m_notificationActionKey; }
    QString notificationActionStatus() const { return m_notificationActionStatus; }
    bool photoOpening() const { return !m_openPhotoAsset.isEmpty(); }
    QVariantList deviceInfo() const { return m_deviceInfo; }
    QString phoneControlStatus() const { return m_phoneControlStatus; }
    QString state() const;
    QString detail() const;
    int deviceCount() const;
    QAbstractItemModel *devices();
    QString invitation() const;
    QString manualPairingCode() const;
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
    QVariantList phoneContacts() const;
    QVariantList dialerMatches() const { return m_dialerMatches; }
    QString dialerQuery() const { return m_dialerQuery; }
    Q_INVOKABLE void findDialerContacts(const QString &number);
    bool phoneContactsHasMore() const;
    QVariantList recentPhoneCalls() const;
    bool selectedMediaHasMore() const;
    QString photoImportStatus() const;
    QString photoPreviewStatus() const;
    QVariantList outgoingFiles() const;
    QString fileStatus() const;
    bool startupAvailable() const;
    bool startupEnabled() const;
    bool startupBusy() const;
    QString startupStatus() const;

    Q_INVOKABLE void checkConnection();
    Q_INVOKABLE void recoverConnection();
    Q_INVOKABLE void refresh();
    Q_INVOKABLE void syncPhone(const QString &deviceId);
    Q_INVOKABLE void invokeNotificationAction(const QString &deviceId, const QString &sourceKey, const QString &actionId, const QString &text = {});
    Q_INVOKABLE void openPhonePhoto(const QString &deviceId, const QString &assetId);
    Q_INVOKABLE void cancelPhotoOpen();
    Q_INVOKABLE void controlPhone(const QString &deviceId, const QString &action, const QString &value);
    Q_INVOKABLE void revokeDevice(const QString &id);
    Q_INVOKABLE void beginPairing(const QString &endpointHost = {});
    Q_INVOKABLE void copyPairingCode() const;
    Q_INVOKABLE void approvePairing();
    Q_INVOKABLE void rejectPairing();
    Q_INVOKABLE void clearInvitation();
    Q_INVOKABLE void clearSharedItems();
    Q_INVOKABLE void copyText(const QString &text);
    Q_INVOKABLE void queueShare(const QString &deviceId, const QString &text);
    Q_INVOKABLE void clearOutgoingShares();
    QVariantMap mutedNotificationApps() const { return m_mutedNotificationApps; }
    Q_INVOKABLE void setNotificationMuted(const QString &packageName, const QString &app, bool muted);
    Q_INVOKABLE void dismissNotifications(const QStringList &tokens);
    Q_INVOKABLE void clearNotifications();
    Q_INVOKABLE void dismissNotification(const QString &deviceId, const QString &sourceKey);
    Q_INVOKABLE void setNotificationRetentionDays(int days);
    Q_INVOKABLE void approveTransfer(const QString &id);
    Q_INVOKABLE void stopIncomingFile(const QString &id);
    Q_INVOKABLE void reviewRetry(const QString &id);
    Q_INVOKABLE void rejectTransfer(const QString &id);
    Q_INVOKABLE void clearTransferHistory();
    Q_INVOKABLE void refreshSelectedMedia();
    Q_INVOKABLE void clearSelectedMedia();
    Q_INVOKABLE void queueSelectedMediaImport(const QString &deviceId,
        const QString &assetId);
    Q_INVOKABLE void queueSelectedMediaPreview(const QString &deviceId,
        const QString &assetId);
    Q_INVOKABLE void loadMoreSelectedMedia();
    Q_INVOKABLE void lookupSearchContacts(const QString &query);
    Q_INVOKABLE void searchPhoneContacts(const QString &search);
    Q_INVOKABLE void refreshPhonePeople();
    Q_INVOKABLE void loadMorePhoneContacts();
    Q_INVOKABLE void chooseTransferInbox();
    Q_INVOKABLE void resetTransferInbox();
    QVariantList selectedFiles() const { return m_selectedFiles; }
    QString selectionMessage() const { return m_selectionMessage; }
    bool preparingFiles() const { return !m_fileTarget.isEmpty(); }
    int fileProgress() const { return m_fileProgress; }
    Q_INVOKABLE void chooseFiles();
    Q_INVOKABLE void addFiles(const QList<QUrl> &urls);
    Q_INVOKABLE void removeFile(int index);
    Q_INVOKABLE void resetFiles();
    Q_INVOKABLE void queueFiles(const QString &deviceId);
    Q_INVOKABLE void stopPreparingFiles();
    Q_INVOKABLE void cancelOutgoingFile(const QString &deviceId, const QString &fileId);
    Q_INVOKABLE void refreshStartup();
    Q_INVOKABLE void setStartupEnabled(bool enabled);
    Q_INVOKABLE void quitAll();

signals:
    void dialerMatchesChanged();
    void connectionChecked();
    void stateChanged();
    void pairingChanged();
    void sharedItemsChanged();
    void outgoingSharesChanged();
    void shareQueued(bool success);
    void notificationUpdateFinished(bool success);
    void notificationsChanged();
    void notificationRetentionChanged();
    void transfersChanged();
    void photosChanged();
    void photoImportRequested(const QString &deviceId, const QString &assetId, bool accepted);
    void selectedMediaChanged();
    void searchContactsReady(const QVariantList &contacts);
    void phonePeopleChanged();
    void fileSelectionChanged();
    void fileProgressChanged();
    void filesQueued();
    void outgoingFilesChanged();
    void startupChanged();

private slots:
    void fetchStatus();
    void onDevicesChanged();
    void fetchPendingPairing();
    void onSelectedMediaChanged();
    void onPhonePeopleChanged();

private:
    void setOffline();
    void checkPhotoFile();
    void finishPhotoOpen(const QString &status);
    void restoreCache();
    void saveCache();
    void fetchDevices();
    void fetchSharedItems();
    void fetchOutgoingShares();
    void fetchNotifications();
    void fetchNotificationRetention();
    void fetchTransfers();
    void updateTransferInbox(const QString &path);
    void fetchPhotos();
    void fetchRecentPhoneCalls();
    void fetchOutgoingFiles();
    void prepareNextFile();
    void finishFileBatch(const QString &error);

    DeviceListModel m_devices;
    QVariantList m_deviceInfo;
    QVariantList m_cachedPhoneContacts;
    QString m_phoneControlStatus;
    QString m_cachePath;
    QTimer m_cacheTimer;
    QTimer m_dialerSearchTimer;
    QVariantList m_dialerMatches;
    QString m_dialerQuery;
    quint64 m_dialerRequest = 0;
    bool m_phoneContactsReplacing = false;
    bool m_selectedMediaReplacing = false;
    QVariantList m_selectedMediaRefreshBuffer;
    int m_selectedMediaRefreshTarget = 50;
    QDBusServiceWatcher m_watcher;
    QTimer m_timer;
    QTimer m_invitationTimer;
    int m_listeningPort = -1;
    QString m_networkIssue;
    bool m_canRetryNetwork = false;
    bool m_devicesCurrent = false;
    bool m_checkRequested = false;
    bool m_recoveryPending = false;
    QTimer m_serviceStartTimeout;
    void finishConnectionCheck();
    bool m_available = false;
    bool m_statusLoading = false;
    bool m_statusQueued = false;
    bool m_devicesLoading = false;
    quint64 m_serviceEpoch = 0;
    QString m_state = QStringLiteral("offline");
    QString m_detail = QStringLiteral("Background service is not running");
    int m_deviceCount = 0;
    QString m_invitation;
    QVariantMap m_pendingPairing;
    QString m_pairingError;
    QVariantList m_sharedItems;
    QVariantList m_outgoingShares;
    QString m_shareStatus;
    void updateNotifications(const QString &method, const QVariantList &arguments);
    QVariantMap m_mutedNotificationApps;
    QVariantList m_notifications;
    int m_notificationRetentionDays = 7;
    struct Sample {
        qint64 bytes;
        qint64 time;
        qint64 rate;
    };
    void measureTransfers(QVariantList &items, bool outgoing);
    QHash<QString, Sample> m_uploads, m_downloads;
    QElapsedTimer m_progressClock;
    QCache<QString, QVariantMap> m_retrySources{50};
    QVariantList m_transfers;
    QString m_transferInbox;
    QString m_inboxStatus;
    QVariantList m_photos;
    QVariantList m_selectedMedia;
    QVariantList m_phoneContacts;
    QVariantList m_phoneContactsRefreshBuffer;
    int m_phoneContactsRefreshTarget = 100;
    QString m_loadedContactSearch;
    QVariantList m_recentPhoneCalls;
    quint64 m_searchRequest = 0;
    QString m_contactSearch;
    bool m_phoneContactsHasMore = false;
    bool m_phoneContactsLoading = false;
    bool m_phoneContactsRefreshPending = false;
    bool m_selectedMediaHasMore = false;
    bool m_selectedMediaLoading = false;
    bool m_selectedMediaRefreshPending = false;
    QString m_syncStatus;
    QString m_syncDevice;
    QString m_syncVersion;
    qint64 m_syncDeadline = 0;
    QString m_notificationActionKey;
    QString m_notificationActionStatus;
    QString m_openPhotoDevice;
    QString m_openPhotoAsset;
    quint64 m_openPhotoRequest = 0;
    qint64 m_openPhotoDeadline = 0;
    bool m_photoFileLoading = false;
    bool m_photoRequested = false;
    QTimer m_photoOpenTimer;
    QTimer m_galleryRefreshTimer;
    QString m_photoImportStatus;
    QString m_photoPreviewStatus;
    QVariantList m_selectedFiles;
    QString m_selectionMessage;
    QString m_fileTarget;
    int m_batchSize = 0;
    int m_fileProgress = 0;
    bool m_stopFiles = false;
    QFuture<QByteArray> m_hash;
    QVariantList m_outgoingFiles;
    QString m_fileStatus;
    bool m_startupAvailable = false;
    bool m_startupEnabled = false;
    bool m_startupBusy = false;
    QString m_startupStatus;
};

} // namespace linkdeck
