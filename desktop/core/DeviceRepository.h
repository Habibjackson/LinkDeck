#pragma once

#include <QList>
#include <QVariantMap>
#include <QSet>
#include <QSqlDatabase>
#include <QString>
#include <QStringList>
#include <optional>

namespace linkdeck {

struct Device {
    QString id;
    QString name;
    QString platform;
    QString publicKeyFingerprint;
    QString lastSeen;
};

struct SharedItem {
    QString id;
    QString deviceId;
    QString kind;
    QString text;
    QString receivedAt;
};

struct OutgoingShare {
    QString id;
    QString deviceId;
    QString kind;
    QString text;
    QString createdAt;
};

struct OutgoingFile {
    QString id;
    QString deviceId;
    QString path;
    QString fileName;
    qint64 size = 0;
    QString sha256;
    qint64 modifiedMs = 0;
    QString createdAt;
};

struct PhoneNotification {
    QString deviceId;
    QString sourceKey;
    QString packageName;
    QString app;
    QString title;
    QString body;
    QString postedAt;
    QString removedAt;
    QByteArray appIconPng;
    QString actionsJson = QStringLiteral("[]");
    QString dismissalToken() const;
};

enum class NotificationWriteResult { Error, Unchanged, Changed };

struct TransferRecord {
    QString id;
    QString deviceId;
    QString fileName;
    qint64 size = 0;
    QString sha256;
    qint64 confirmedBytes = 0;
    QString state;
    QString destination;
    QString errorCode;
    QString startedAt;
    QString endedAt;
    QString direction;
};

struct ImportedMedia {
    QString deviceId;
    QString assetId;
    QString sha256;
    QString path;
    QString importedAt;
};

struct SelectedMedia {
    QString deviceId;
    QString assetId;
    QString fileName;
    QString mime;
    qint64 size = 0;
    QString captureDate;
    QByteArray thumbnailJpeg;
    QString updatedAt;
};

struct SelectedMediaImportRequest {
    QString id;
    QString deviceId;
    QString assetId;
    QString state;
    QString errorCode;
};

struct PhoneContact {
    QString deviceId;
    QString id;
    QString name;
    QStringList numbers;
    QByteArray photoPng;
};

struct RecentPhoneCall {
    QString deviceId;
    QString id;
    QString name;
    QString number;
    QString type;
    qint64 atMs = 0;
};

enum class TransferOfferResult { Error, Accepted, AlreadyCompleted, Conflict };

class DeviceRepository final {
public:
    explicit DeviceRepository(const QString &databasePath);
    ~DeviceRepository();
    DeviceRepository(const DeviceRepository &) = delete;
    DeviceRepository &operator=(const DeviceRepository &) = delete;

    bool isOpen() const;
    QString error() const;
    QList<Device> devices() const;
    std::optional<Device> deviceByFingerprint(const QString &fingerprint) const;
    bool addDevice(const Device &device);
    bool revokeDevice(const QString &id);
    bool updateLastSeen(const QString &id);
    QVariantMap phoneStatus(const QString &id) const;
    bool savePhoneStatus(const QString &id, const QVariantMap &status);
    bool recordSharedText(const SharedItem &item);
    QList<SharedItem> sharedItems(int limit = 50) const;
    bool clearSharedItems();
    bool queueOutgoingShare(const OutgoingShare &item);
    QList<OutgoingShare> outgoingShares(const QString &deviceId,
        int limit = 2) const;
    bool acknowledgeOutgoingShare(const QString &deviceId, const QString &id);
    bool clearOutgoingShares();
    bool queueOutgoingFile(const OutgoingFile &file);
    QList<OutgoingFile> outgoingFiles(const QString &deviceId, int limit = 20) const;
    std::optional<OutgoingFile> outgoingFile(const QString &deviceId,
        const QString &fileId) const;
    bool removeOutgoingFile(const QString &deviceId, const QString &fileId,
        const QString &finalState = QStringLiteral("completed"));
    NotificationWriteResult upsertNotification(const PhoneNotification &notification,
        bool *newContent = nullptr);
    NotificationWriteResult removeNotification(const QString &deviceId,
        const QString &sourceKey);
    bool removeNotificationsExcept(const QString &deviceId,
        const QSet<QString> &activeKeys);
    QList<PhoneNotification> notifications(int limit = 100) const;
    bool clearNotifications();
    bool dismissNotifications(const QStringList &tokens);
    QVariantMap mutedNotificationApps() const;
    bool setNotificationMuted(const QString &packageName, const QString &app, bool muted);
    bool dismissNotification(const QString &deviceId, const QString &sourceKey);
    int notificationRetentionDays() const;
    bool setNotificationRetentionDays(int days);
    bool pruneNotificationHistory();
    TransferOfferResult recordIncomingOffer(const TransferRecord &transfer);
    bool updateTransfer(const QString &id, qint64 confirmedBytes,
        const QString &state, const QString &destination = {},
        const QString &errorCode = {});
    QList<TransferRecord> transfers(int limit = 50) const;
    bool clearTransferHistory();
    QString transferInboxOverride() const;
    bool setTransferInboxOverride(const QString &path);
    bool hasImportedHash(const QString &sha256) const;
    bool recordImport(const ImportedMedia &media);
    QList<ImportedMedia> imports(int limit = 100) const;
    QString importedMediaPath(const QString &deviceId, const QString &assetId) const;
    bool upsertSelectedMedia(const SelectedMedia &media,
        const QString &snapshotId = {});
    bool finishSelectedMediaSnapshot(const QString &deviceId,
        const QString &snapshotId);
    QList<SelectedMedia> selectedMedia(int offset, int limit) const;
    std::optional<SelectedMedia> selectedMediaById(const QString &deviceId,
        const QString &assetId) const;
    int selectedMediaCount(const QString &deviceId) const;
    bool hasSelectedMedia(const QString &deviceId, const QString &assetId) const;
    bool clearSelectedMedia(const QString &deviceId);
    bool clearAllSelectedMedia();
    QString queueSelectedMediaImport(const QString &deviceId,
        const QString &assetId);
    QList<SelectedMediaImportRequest> selectedMediaImportRequests(
        const QString &deviceId, int limit = 20) const;
    bool isSelectedMediaImportRequested(const QString &deviceId,
        const QString &requestId, const QString &assetId) const;
    bool updateSelectedMediaImport(const QString &deviceId,
        const QString &requestId, const QString &state,
        const QString &errorCode = {});
    bool failQueuedSelectedMediaImport(const QString &deviceId,
        const QString &requestId, const QString &errorCode);
    QString selectedMediaImportState(const QString &deviceId,
        const QString &assetId) const;
    bool upsertPhoneContacts(const QString &deviceId, const QString &snapshotId,
        const QList<PhoneContact> &contacts);
    bool finishPhoneContactsSnapshot(const QString &deviceId,
        const QString &snapshotId);
    bool clearPhoneContacts(const QString &deviceId);
    QList<PhoneContact> phoneContacts(int offset, int limit,
        const QString &search = {}) const;
    PhoneContact phoneContactForNumber(const QString &number) const;
    QVariantList dialerContacts(const QString &number) const;
    bool replaceRecentPhoneCalls(const QString &deviceId,
        const QList<RecentPhoneCall> &calls);
    QList<RecentPhoneCall> recentPhoneCalls(int limit = 100) const;

private:
    bool initialize();
    bool execute(const QString &sql);

    QString m_connectionName;
    QSqlDatabase m_database;
    QString m_error;
};

} // namespace linkdeck
