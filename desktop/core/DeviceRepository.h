#pragma once

#include <QList>
#include <QSet>
#include <QSqlDatabase>
#include <QString>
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
    NotificationWriteResult upsertNotification(const PhoneNotification &notification);
    NotificationWriteResult removeNotification(const QString &deviceId,
        const QString &sourceKey);
    bool removeNotificationsExcept(const QString &deviceId,
        const QSet<QString> &activeKeys);
    QList<PhoneNotification> notifications(int limit = 100) const;
    bool clearNotifications();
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
    bool upsertSelectedMedia(const SelectedMedia &media);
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

private:
    bool initialize();
    bool execute(const QString &sql);

    QString m_connectionName;
    QSqlDatabase m_database;
    QString m_error;
};

} // namespace linkdeck
