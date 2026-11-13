#include "DeviceRepository.h"
#include "ContactMatching.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonObject>
#include <QJsonDocument>
#include <QSqlError>
#include <QRegularExpression>
#include <QSqlQuery>
#include <QUuid>

namespace linkdeck {

DeviceRepository::DeviceRepository(const QString &databasePath)
    : m_connectionName(QUuid::createUuid().toString(QUuid::WithoutBraces))
{
    if (databasePath != QLatin1String(":memory:")) {
        const QString directory = QFileInfo(databasePath).absolutePath();
        if (!QDir().mkpath(directory)) {
            m_error = QStringLiteral("Cannot create data directory");
            return;
        }
        QFile::setPermissions(directory, QFileDevice::ReadOwner | QFileDevice::WriteOwner
            | QFileDevice::ExeOwner);
    }
    m_database = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), m_connectionName);
    m_database.setDatabaseName(databasePath);
    if (!m_database.open()) {
        m_error = m_database.lastError().text();
        return;
    }
    if (!initialize())
        m_database.close();
    if (databasePath != QLatin1String(":memory:")) {
        QFile::setPermissions(databasePath,
            QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    }
}

DeviceRepository::~DeviceRepository()
{
    if (m_database.isOpen())
        m_database.close();
    m_database = QSqlDatabase();
    QSqlDatabase::removeDatabase(m_connectionName);
}

bool DeviceRepository::isOpen() const
{
    return m_database.isOpen();
}

QString DeviceRepository::error() const
{
    return m_error;
}

bool DeviceRepository::execute(const QString &sql)
{
    QSqlQuery query(m_database);
    if (query.exec(sql))
        return true;
    m_error = query.lastError().text();
    return false;
}

bool DeviceRepository::initialize()
{
    if (!execute(QStringLiteral("PRAGMA foreign_keys = ON")))
        return false;
    if (!execute(QStringLiteral("CREATE TABLE IF NOT EXISTS schema_version (version INTEGER NOT NULL)")))
        return false;
    if (!execute(QStringLiteral("INSERT INTO schema_version(version) SELECT 1 WHERE NOT EXISTS (SELECT 1 FROM schema_version)")))
        return false;
    if (!execute(QStringLiteral("CREATE TABLE IF NOT EXISTS devices ("
        "id TEXT PRIMARY KEY, name TEXT NOT NULL, platform TEXT NOT NULL, "
        "public_key_fingerprint TEXT NOT NULL UNIQUE, last_seen TEXT, revoked_at TEXT)")))
        return false;
    if (!execute(QStringLiteral("CREATE TABLE IF NOT EXISTS phone_status ("
        "device_id TEXT PRIMARY KEY REFERENCES devices(id) ON DELETE CASCADE, "
        "status_json TEXT NOT NULL)")))
        return false;
    if (!execute(QStringLiteral("CREATE TABLE IF NOT EXISTS device_capabilities ("
        "device_id TEXT NOT NULL REFERENCES devices(id) ON DELETE CASCADE, "
        "capability TEXT NOT NULL, PRIMARY KEY(device_id, capability))")))
        return false;
    if (!execute(QStringLiteral("CREATE TABLE IF NOT EXISTS event_cursors ("
        "device_id TEXT PRIMARY KEY REFERENCES devices(id) ON DELETE CASCADE, "
        "cursor INTEGER NOT NULL DEFAULT 0)")))
        return false;
    if (!execute(QStringLiteral("CREATE TABLE IF NOT EXISTS request_receipts ("
        "device_id TEXT NOT NULL REFERENCES devices(id) ON DELETE CASCADE, "
        "request_id TEXT NOT NULL, completed_at TEXT NOT NULL, "
        "PRIMARY KEY(device_id, request_id))")))
        return false;
    if (!execute(QStringLiteral("CREATE TABLE IF NOT EXISTS notifications ("
        "device_id TEXT NOT NULL REFERENCES devices(id) ON DELETE CASCADE, "
        "source_key TEXT NOT NULL, package_name TEXT NOT NULL DEFAULT '', "
        "app TEXT NOT NULL, title TEXT, body TEXT, "
        "posted_at TEXT NOT NULL, removed_at TEXT, "
        "PRIMARY KEY(device_id, source_key))")))
        return false;
    // Early databases predate the package-name column. The listener uses this
    // immutable app identifier; labels alone cannot identify filter choices.
    QSqlQuery notificationColumns(m_database);
    if (!notificationColumns.exec(QStringLiteral("PRAGMA table_info(notifications)")))
        return false;
    bool hasPackageName = false;
    bool hasAppIcon = false;
    bool hasDismissedAt = false;
    bool hasActions = false;
    while (notificationColumns.next()) {
        if (notificationColumns.value(1).toString() == QLatin1String("actions_json")) hasActions = true;
        if (notificationColumns.value(1).toString() == QLatin1String("package_name"))
            hasPackageName = true;
        if (notificationColumns.value(1).toString() == QLatin1String("app_icon_png"))
            hasAppIcon = true;
        if (notificationColumns.value(1).toString() == QLatin1String("dismissed_at"))
            hasDismissedAt = true;
    }
    if (!hasActions && !execute(QStringLiteral("ALTER TABLE notifications ADD COLUMN actions_json TEXT NOT NULL DEFAULT '[]'"))) return false;
    if (!hasPackageName && !execute(QStringLiteral("ALTER TABLE notifications "
        "ADD COLUMN package_name TEXT NOT NULL DEFAULT ''")))
        return false;
    if (!hasAppIcon && !execute(QStringLiteral("ALTER TABLE notifications "
        "ADD COLUMN app_icon_png BLOB")))
        return false;
    if (!hasDismissedAt && !execute(QStringLiteral("ALTER TABLE notifications "
        "ADD COLUMN dismissed_at TEXT")))
        return false;
    if (!execute(QStringLiteral("CREATE TABLE IF NOT EXISTS media_assets ("
        "device_id TEXT NOT NULL REFERENCES devices(id) ON DELETE CASCADE, "
        "asset_id TEXT NOT NULL, mime TEXT, size INTEGER, modified_at TEXT, "
        "PRIMARY KEY(device_id, asset_id))")))
        return false;
    if (!execute(QStringLiteral("CREATE TABLE IF NOT EXISTS selected_media ("
        "device_id TEXT NOT NULL REFERENCES devices(id) ON DELETE CASCADE, "
        "asset_id TEXT NOT NULL, file_name TEXT NOT NULL, mime TEXT NOT NULL, "
        "size INTEGER NOT NULL, capture_date TEXT, thumbnail_jpeg BLOB NOT NULL, "
        "updated_at TEXT NOT NULL, sync_id TEXT NOT NULL DEFAULT '', "
        "PRIMARY KEY(device_id, asset_id))")))
        return false;
    QSqlQuery mediaColumns(m_database);
    if (!mediaColumns.exec(QStringLiteral("PRAGMA table_info(selected_media)")))
        return false;
    bool hasMediaSyncId = false;
    while (mediaColumns.next()) {
        if (mediaColumns.value(1).toString() == QLatin1String("sync_id"))
            hasMediaSyncId = true;
    }
    if (!hasMediaSyncId && !execute(QStringLiteral("ALTER TABLE selected_media "
        "ADD COLUMN sync_id TEXT NOT NULL DEFAULT ''")))
        return false;
    if (!execute(QStringLiteral("CREATE TABLE IF NOT EXISTS selected_media_import_requests ("
        "id TEXT PRIMARY KEY, device_id TEXT NOT NULL, asset_id TEXT NOT NULL, "
        "state TEXT NOT NULL, error_code TEXT, created_at TEXT NOT NULL, "
        "FOREIGN KEY(device_id, asset_id) REFERENCES selected_media(device_id, asset_id) "
        "ON DELETE CASCADE)")))
        return false;
    if (!execute(QStringLiteral("CREATE TABLE IF NOT EXISTS imports ("
        "device_id TEXT NOT NULL REFERENCES devices(id) ON DELETE CASCADE, "
        "asset_id TEXT NOT NULL, sha256 TEXT NOT NULL, path TEXT NOT NULL, "
        "imported_at TEXT NOT NULL, PRIMARY KEY(device_id, asset_id, sha256))")))
        return false;
    if (!execute(QStringLiteral("CREATE INDEX IF NOT EXISTS imports_sha256_idx "
        "ON imports(sha256)")))
        return false;
    if (!execute(QStringLiteral("CREATE TABLE IF NOT EXISTS transfers ("
        "id TEXT PRIMARY KEY, device_id TEXT NOT NULL REFERENCES devices(id), "
        "direction TEXT NOT NULL, source_name TEXT NOT NULL, destination TEXT, "
        "size INTEGER, sha256 TEXT, confirmed_bytes INTEGER NOT NULL DEFAULT 0, "
        "state TEXT NOT NULL, error_code TEXT, started_at TEXT, ended_at TEXT)")))
        return false;
    if (!execute(QStringLiteral("CREATE TABLE IF NOT EXISTS shared_items ("
        "id TEXT NOT NULL, device_id TEXT NOT NULL REFERENCES devices(id) ON DELETE CASCADE, "
        "kind TEXT NOT NULL, body TEXT NOT NULL, received_at TEXT NOT NULL, "
        "PRIMARY KEY(device_id, id))")))
        return false;
    if (!execute(QStringLiteral("CREATE TABLE IF NOT EXISTS outgoing_shares ("
        "id TEXT PRIMARY KEY, device_id TEXT NOT NULL REFERENCES devices(id) ON DELETE CASCADE, "
        "kind TEXT NOT NULL, body TEXT NOT NULL, created_at TEXT NOT NULL)")))
        return false;
    if (!execute(QStringLiteral("CREATE TABLE IF NOT EXISTS outgoing_files ("
        "id TEXT PRIMARY KEY, device_id TEXT NOT NULL REFERENCES devices(id) ON DELETE CASCADE, "
        "path TEXT NOT NULL, file_name TEXT NOT NULL, size INTEGER NOT NULL, "
        "sha256 TEXT NOT NULL, "
        "modified_ms INTEGER NOT NULL, created_at TEXT NOT NULL)")))
        return false;
    if (!execute(QStringLiteral("CREATE TABLE IF NOT EXISTS phone_contacts ("
        "device_id TEXT NOT NULL REFERENCES devices(id) ON DELETE CASCADE, "
        "contact_id TEXT NOT NULL, name TEXT NOT NULL, numbers_json TEXT NOT NULL, "
        "sync_id TEXT NOT NULL, PRIMARY KEY(device_id, contact_id))")))
        return false;
    QSqlQuery contactColumns(m_database);
    if (!contactColumns.exec(QStringLiteral("PRAGMA table_info(phone_contacts)"))) return false;
    bool hasContactPhoto = false;
    while (contactColumns.next()) hasContactPhoto |= contactColumns.value(1).toString() == QLatin1String("photo_png");
    if (!hasContactPhoto && !execute(QStringLiteral("ALTER TABLE phone_contacts ADD COLUMN photo_png BLOB"))) return false;
    if (!execute(QStringLiteral("CREATE INDEX IF NOT EXISTS phone_contacts_name_idx "
        "ON phone_contacts(name)")))
        return false;
    if (!execute(QStringLiteral("CREATE TABLE IF NOT EXISTS recent_phone_calls ("
        "device_id TEXT NOT NULL REFERENCES devices(id) ON DELETE CASCADE, "
        "call_id TEXT NOT NULL, name TEXT NOT NULL, number TEXT NOT NULL, "
        "type TEXT NOT NULL, at_ms INTEGER NOT NULL, "
        "PRIMARY KEY(device_id, call_id))")))
        return false;
    return execute(QStringLiteral("CREATE TABLE IF NOT EXISTS settings ("
        "key TEXT PRIMARY KEY, value TEXT NOT NULL)"));
}

QList<Device> DeviceRepository::devices() const
{
    QList<Device> result;
    if (!m_database.isOpen())
        return result;
    QSqlQuery query(m_database);
    if (!query.exec(QStringLiteral("SELECT id, name, platform, public_key_fingerprint, "
        "COALESCE(last_seen, '') FROM devices WHERE revoked_at IS NULL ORDER BY name")))
        return result;
    while (query.next()) {
        result.append({query.value(0).toString(), query.value(1).toString(),
            query.value(2).toString(), query.value(3).toString(), query.value(4).toString()});
    }
    return result;
}

std::optional<Device> DeviceRepository::deviceByFingerprint(const QString &fingerprint) const
{
    if (!m_database.isOpen() || fingerprint.isEmpty())
        return std::nullopt;
    QSqlQuery query(m_database);
    query.prepare(QStringLiteral("SELECT id, name, platform, public_key_fingerprint, "
        "COALESCE(last_seen, '') FROM devices WHERE public_key_fingerprint = ? "
        "AND revoked_at IS NULL"));
    query.addBindValue(fingerprint);
    if (!query.exec() || !query.next())
        return std::nullopt;
    return Device{query.value(0).toString(), query.value(1).toString(),
        query.value(2).toString(), query.value(3).toString(), query.value(4).toString()};
}

bool DeviceRepository::addDevice(const Device &device)
{
    if (!m_database.isOpen() || device.id.isEmpty() || device.name.isEmpty()
        || device.publicKeyFingerprint.isEmpty())
        return false;
    QSqlQuery query(m_database);
    query.prepare(QStringLiteral("INSERT INTO devices(id, name, platform, public_key_fingerprint, "
        "last_seen) VALUES (?, ?, ?, ?, ?)"));
    query.addBindValue(device.id);
    query.addBindValue(device.name);
    query.addBindValue(device.platform);
    query.addBindValue(device.publicKeyFingerprint);
    query.addBindValue(device.lastSeen);
    if (query.exec())
        return true;
    m_error = query.lastError().text();
    return false;
}

bool DeviceRepository::revokeDevice(const QString &id)
{
    if (!m_database.isOpen() || !m_database.transaction())
        return false;
    QSqlQuery transfers(m_database);
    transfers.prepare(QStringLiteral("DELETE FROM transfers WHERE device_id = ?"));
    transfers.addBindValue(id);
    if (!transfers.exec()) {
        m_error = transfers.lastError().text();
        m_database.rollback();
        return false;
    }
    QSqlQuery device(m_database);
    device.prepare(QStringLiteral("DELETE FROM devices WHERE id = ? AND revoked_at IS NULL"));
    device.addBindValue(id);
    if (!device.exec()) {
        m_error = device.lastError().text();
        m_database.rollback();
        return false;
    }
    if (device.numRowsAffected() != 1) {
        m_database.rollback();
        return false;
    }
    return m_database.commit();
}

bool DeviceRepository::updateLastSeen(const QString &id)
{
    if (!m_database.isOpen())
        return false;
    QSqlQuery query(m_database);
    query.prepare(QStringLiteral("UPDATE devices SET last_seen = "
        "strftime('%Y-%m-%dT%H:%M:%fZ', 'now') WHERE id = ? AND revoked_at IS NULL"));
    query.addBindValue(id);
    return query.exec() && query.numRowsAffected() == 1;
}

QVariantMap DeviceRepository::phoneStatus(const QString &id) const
{
    QSqlQuery query(m_database);
    query.prepare(QStringLiteral("SELECT status_json FROM phone_status WHERE device_id = ?"));
    query.addBindValue(id);
    if (!query.exec() || !query.next()) return {};
    return QJsonDocument::fromJson(query.value(0).toByteArray()).object().toVariantMap();
}

bool DeviceRepository::savePhoneStatus(const QString &id, const QVariantMap &status)
{
    if (phoneStatus(id) == status) return true;
    QSqlQuery query(m_database);
    query.prepare(QStringLiteral("INSERT INTO phone_status(device_id, status_json) VALUES(?, ?) "
        "ON CONFLICT(device_id) DO UPDATE SET status_json = excluded.status_json"));
    query.addBindValue(id);
    query.addBindValue(QString::fromUtf8(QJsonDocument(QJsonObject::fromVariantMap(status))
        .toJson(QJsonDocument::Compact)));
    return query.exec();
}

bool DeviceRepository::recordSharedText(const SharedItem &item)
{
    if (!m_database.isOpen() || item.id.isEmpty() || item.deviceId.isEmpty()
        || (item.kind != QLatin1String("text") && item.kind != QLatin1String("url"))
        || item.text.isEmpty() || item.text.toUtf8().size() > 16384)
        return false;
    QSqlQuery query(m_database);
    query.prepare(QStringLiteral("INSERT OR IGNORE INTO shared_items"
        "(id, device_id, kind, body, received_at) "
        "VALUES (?, ?, ?, ?, strftime('%Y-%m-%dT%H:%M:%fZ', 'now'))"));
    query.addBindValue(item.id);
    query.addBindValue(item.deviceId);
    query.addBindValue(item.kind);
    query.addBindValue(item.text);
    if (query.exec())
        return true;
    m_error = query.lastError().text();
    return false;
}

QList<SharedItem> DeviceRepository::sharedItems(int limit) const
{
    QList<SharedItem> result;
    if (!m_database.isOpen() || limit < 1 || limit > 500)
        return result;
    QSqlQuery query(m_database);
    query.prepare(QStringLiteral("SELECT id, device_id, kind, body, received_at "
        "FROM shared_items ORDER BY received_at DESC LIMIT ?"));
    query.addBindValue(limit);
    if (!query.exec())
        return result;
    while (query.next()) {
        result.append({query.value(0).toString(), query.value(1).toString(),
            query.value(2).toString(), query.value(3).toString(),
            query.value(4).toString()});
    }
    return result;
}

bool DeviceRepository::clearSharedItems()
{
    return execute(QStringLiteral("DELETE FROM shared_items"));
}

bool DeviceRepository::queueOutgoingShare(const OutgoingShare &item)
{
    if (!m_database.isOpen() || item.id.isEmpty() || item.deviceId.isEmpty()
        || (item.kind != QLatin1String("text") && item.kind != QLatin1String("url"))
        || item.text.isEmpty() || item.text.toUtf8().size() > 16384)
        return false;
    QSqlQuery count(m_database);
    count.prepare(QStringLiteral("SELECT COUNT(*) FROM outgoing_shares WHERE device_id = ?"));
    count.addBindValue(item.deviceId);
    if (!count.exec() || !count.next() || count.value(0).toInt() >= 100)
        return false;
    QSqlQuery query(m_database);
    query.prepare(QStringLiteral("INSERT INTO outgoing_shares(id, device_id, kind, body, "
        "created_at) VALUES (?, ?, ?, ?, "
        "strftime('%Y-%m-%dT%H:%M:%fZ', 'now'))"));
    query.addBindValue(item.id);
    query.addBindValue(item.deviceId);
    query.addBindValue(item.kind);
    query.addBindValue(item.text);
    if (query.exec())
        return true;
    m_error = query.lastError().text();
    return false;
}

QList<OutgoingShare> DeviceRepository::outgoingShares(const QString &deviceId,
    int limit) const
{
    QList<OutgoingShare> result;
    if (!m_database.isOpen() || deviceId.isEmpty() || limit < 1 || limit > 20)
        return result;
    QSqlQuery query(m_database);
    query.prepare(QStringLiteral("SELECT id, device_id, kind, body, created_at "
        "FROM outgoing_shares WHERE device_id = ? ORDER BY created_at LIMIT ?"));
    query.addBindValue(deviceId);
    query.addBindValue(limit);
    if (!query.exec())
        return result;
    while (query.next()) {
        result.append({query.value(0).toString(), query.value(1).toString(),
            query.value(2).toString(), query.value(3).toString(),
            query.value(4).toString()});
    }
    return result;
}

bool DeviceRepository::acknowledgeOutgoingShare(const QString &deviceId,
    const QString &id)
{
    if (!m_database.isOpen() || deviceId.isEmpty() || id.isEmpty())
        return false;
    QSqlQuery query(m_database);
    query.prepare(QStringLiteral("DELETE FROM outgoing_shares "
        "WHERE device_id = ? AND id = ?"));
    query.addBindValue(deviceId);
    query.addBindValue(id);
    if (!query.exec()) {
        m_error = query.lastError().text();
        return false;
    }
    return query.numRowsAffected() == 1;
}

bool DeviceRepository::queueOutgoingFile(const OutgoingFile &file)
{
    if (!m_database.isOpen() || file.id.isEmpty() || file.deviceId.isEmpty()
        || file.path.isEmpty() || file.fileName.isEmpty() || file.size < 0
        || file.size > 100000000000LL || file.sha256.size() != 64
        || file.modifiedMs <= 0)
        return false;
    QSqlQuery count(m_database);
    count.prepare(QStringLiteral("SELECT COUNT(*) FROM outgoing_files WHERE device_id = ?"));
    count.addBindValue(file.deviceId);
    if (!count.exec() || !count.next() || count.value(0).toInt() >= 20)
        return false;
    if (!m_database.transaction())
        return false;
    QSqlQuery query(m_database);
    query.prepare(QStringLiteral("INSERT INTO outgoing_files(id, device_id, path, file_name, "
        "size, sha256, modified_ms, created_at) VALUES (?, ?, ?, ?, ?, ?, ?, "
        "strftime('%Y-%m-%dT%H:%M:%fZ', 'now'))"));
    query.addBindValue(file.id);
    query.addBindValue(file.deviceId);
    query.addBindValue(file.path);
    query.addBindValue(file.fileName);
    query.addBindValue(file.size);
    query.addBindValue(file.sha256);
    query.addBindValue(file.modifiedMs);
    if (!query.exec()) {
        m_error = query.lastError().text();
        m_database.rollback();
        return false;
    }
    QSqlQuery history(m_database);
    history.prepare(QStringLiteral("INSERT INTO transfers(id, device_id, direction, "
        "source_name, size, sha256, state, started_at) "
        "VALUES (?, ?, 'outgoing', ?, ?, ?, 'queued', "
        "strftime('%Y-%m-%dT%H:%M:%fZ', 'now'))"));
    history.addBindValue(file.id);
    history.addBindValue(file.deviceId);
    history.addBindValue(file.fileName);
    history.addBindValue(file.size);
    history.addBindValue(file.sha256);
    if (!history.exec()) {
        m_error = history.lastError().text();
        m_database.rollback();
        return false;
    }
    return m_database.commit();
}

QList<OutgoingFile> DeviceRepository::outgoingFiles(const QString &deviceId,
    int limit) const
{
    QList<OutgoingFile> result;
    if (!m_database.isOpen() || deviceId.isEmpty() || limit < 1 || limit > 20)
        return result;
    QSqlQuery query(m_database);
    query.prepare(QStringLiteral("SELECT id, device_id, path, file_name, size, "
        "sha256, modified_ms, created_at FROM outgoing_files WHERE device_id = ? "
        "ORDER BY created_at LIMIT ?"));
    query.addBindValue(deviceId);
    query.addBindValue(limit);
    if (!query.exec())
        return result;
    while (query.next()) {
        result.append({query.value(0).toString(), query.value(1).toString(),
            query.value(2).toString(), query.value(3).toString(),
            query.value(4).toLongLong(), query.value(5).toString(),
            query.value(6).toLongLong(), query.value(7).toString()});
    }
    return result;
}

std::optional<OutgoingFile> DeviceRepository::outgoingFile(
    const QString &deviceId, const QString &fileId) const
{
    if (deviceId.isEmpty() || fileId.isEmpty())
        return std::nullopt;
    QSqlQuery query(m_database);
    query.prepare(QStringLiteral("SELECT id, device_id, path, file_name, size, "
        "sha256, modified_ms, created_at FROM outgoing_files WHERE device_id = ? AND id = ?"));
    query.addBindValue(deviceId);
    query.addBindValue(fileId);
    if (!query.exec() || !query.next())
        return std::nullopt;
    return OutgoingFile{query.value(0).toString(), query.value(1).toString(),
        query.value(2).toString(), query.value(3).toString(),
        query.value(4).toLongLong(), query.value(5).toString(),
        query.value(6).toLongLong(), query.value(7).toString()};
}

bool DeviceRepository::removeOutgoingFile(const QString &deviceId, const QString &fileId,
    const QString &finalState)
{
    if (!m_database.isOpen() || deviceId.isEmpty() || fileId.isEmpty()
        || (finalState != QLatin1String("completed")
            && finalState != QLatin1String("declined"))
        || !m_database.transaction())
        return false;
    QSqlQuery query(m_database);
    query.prepare(QStringLiteral("DELETE FROM outgoing_files WHERE device_id = ? AND id = ?"));
    query.addBindValue(deviceId);
    query.addBindValue(fileId);
    if (!query.exec()) {
        m_error = query.lastError().text();
        m_database.rollback();
        return false;
    }
    if (query.numRowsAffected() != 1) {
        m_database.rollback();
        return false;
    }
    QSqlQuery history(m_database);
    history.prepare(QStringLiteral("UPDATE transfers SET state = ?, "
        "confirmed_bytes = CASE WHEN ? = 'completed' THEN size ELSE 0 END, "
        "ended_at = strftime('%Y-%m-%dT%H:%M:%fZ', 'now') "
        "WHERE id = ? AND device_id = ? AND direction = 'outgoing'"));
    history.addBindValue(finalState);
    history.addBindValue(finalState);
    history.addBindValue(fileId);
    history.addBindValue(deviceId);
    if (!history.exec() || history.numRowsAffected() != 1) {
        m_error = history.lastError().text();
        m_database.rollback();
        return false;
    }
    return m_database.commit();
}

bool DeviceRepository::clearOutgoingShares()
{
    return execute(QStringLiteral("DELETE FROM outgoing_shares"));
}

NotificationWriteResult DeviceRepository::upsertNotification(
    const PhoneNotification &notification)
{
    if (!m_database.isOpen() || notification.deviceId.isEmpty()
        || notification.sourceKey.isEmpty() || notification.sourceKey.size() > 512
        || notification.packageName.isEmpty() || notification.packageName.size() > 256
        || notification.app.isEmpty() || notification.app.size() > 120
        || notification.title.size() > 512 || notification.body.size() > 2048
        || notification.postedAt.isEmpty() || notification.appIconPng.size() > 16384
        || notification.actionsJson.size() > 4096)
        return NotificationWriteResult::Error;
    QSqlQuery previous(m_database);
    previous.prepare(QStringLiteral("SELECT package_name, app, title, body, "
        "posted_at, removed_at, app_icon_png, dismissed_at, actions_json FROM notifications WHERE device_id = ? AND source_key = ?"));
    previous.addBindValue(notification.deviceId);
    previous.addBindValue(notification.sourceKey);
    if (!previous.exec()) {
        m_error = previous.lastError().text();
        return NotificationWriteResult::Error;
    }
    const bool exists = previous.next();
    const bool dismissed = exists && !previous.value(7).isNull()
        && previous.value(4).toString() == notification.postedAt;
    if (exists && previous.value(0).toString() == notification.packageName
        && previous.value(1).toString() == notification.app
        && previous.value(2).toString() == notification.title
        && previous.value(3).toString() == notification.body
        && previous.value(4).toString() == notification.postedAt
        && previous.value(5).isNull()
        && previous.value(6).toByteArray() == notification.appIconPng
        && previous.value(8).toString() == notification.actionsJson)
        return NotificationWriteResult::Unchanged;
    QSqlQuery write(m_database);
    write.prepare(QStringLiteral("INSERT INTO notifications "
        "(device_id, source_key, package_name, app, title, body, posted_at, removed_at, app_icon_png, actions_json) "
        "VALUES (?, ?, ?, ?, ?, ?, ?, NULL, ?, ?) "
        "ON CONFLICT(device_id, source_key) DO UPDATE SET "
        "dismissed_at=CASE WHEN notifications.posted_at=excluded.posted_at "
        "THEN notifications.dismissed_at ELSE NULL END, "
        "package_name=excluded.package_name, app=excluded.app, title=excluded.title, "
        "body=excluded.body, posted_at=excluded.posted_at, removed_at=NULL, "
        "app_icon_png=excluded.app_icon_png, actions_json=excluded.actions_json"));
    write.addBindValue(notification.deviceId);
    write.addBindValue(notification.sourceKey);
    write.addBindValue(notification.packageName);
    write.addBindValue(notification.app);
    write.addBindValue(notification.title);
    write.addBindValue(notification.body);
    write.addBindValue(notification.postedAt);
    write.addBindValue(notification.appIconPng);
    write.addBindValue(notification.actionsJson);
    if (write.exec())
        return dismissed ? NotificationWriteResult::Unchanged : NotificationWriteResult::Changed;
    m_error = write.lastError().text();
    return NotificationWriteResult::Error;
}

NotificationWriteResult DeviceRepository::removeNotification(
    const QString &deviceId, const QString &sourceKey)
{
    if (!m_database.isOpen() || deviceId.isEmpty() || sourceKey.isEmpty())
        return NotificationWriteResult::Error;
    QSqlQuery query(m_database);
    query.prepare(QStringLiteral("UPDATE notifications SET removed_at = "
        "strftime('%Y-%m-%dT%H:%M:%fZ', 'now') WHERE device_id = ? "
        "AND source_key = ? AND removed_at IS NULL"));
    query.addBindValue(deviceId);
    query.addBindValue(sourceKey);
    if (!query.exec()) {
        m_error = query.lastError().text();
        return NotificationWriteResult::Error;
    }
    return query.numRowsAffected() == 0
        ? NotificationWriteResult::Unchanged : NotificationWriteResult::Changed;
}

bool DeviceRepository::removeNotificationsExcept(const QString &deviceId,
    const QSet<QString> &activeKeys)
{
    if (!m_database.isOpen() || deviceId.isEmpty() || activeKeys.size() > 512
        || !m_database.transaction())
        return false;
    QSqlQuery active(m_database);
    active.prepare(QStringLiteral("SELECT source_key FROM notifications "
        "WHERE device_id = ? AND removed_at IS NULL"));
    active.addBindValue(deviceId);
    if (!active.exec()) {
        m_error = active.lastError().text();
        m_database.rollback();
        return false;
    }
    QStringList missing;
    while (active.next()) {
        const QString key = active.value(0).toString();
        if (!activeKeys.contains(key))
            missing.append(key);
    }
    for (const QString &key : missing) {
        QSqlQuery remove(m_database);
        remove.prepare(QStringLiteral("UPDATE notifications SET removed_at = "
            "strftime('%Y-%m-%dT%H:%M:%fZ', 'now') WHERE device_id = ? "
            "AND source_key = ? AND removed_at IS NULL"));
        remove.addBindValue(deviceId);
        remove.addBindValue(key);
        if (!remove.exec()) {
            m_error = remove.lastError().text();
            m_database.rollback();
            return false;
        }
    }
    if (m_database.commit())
        return true;
    m_error = m_database.lastError().text();
    return false;
}

QList<PhoneNotification> DeviceRepository::notifications(int limit) const
{
    QList<PhoneNotification> result;
    if (!m_database.isOpen() || limit < 1 || limit > 500)
        return result;
    QSqlQuery query(m_database);
    query.prepare(QStringLiteral("SELECT device_id, source_key, package_name, app, "
        "title, body, posted_at, COALESCE(removed_at, ''), app_icon_png, actions_json "
        "FROM notifications WHERE dismissed_at IS NULL ORDER BY posted_at DESC LIMIT ?"));
    query.addBindValue(limit);
    if (!query.exec())
        return result;
    while (query.next()) {
        result.append({query.value(0).toString(), query.value(1).toString(),
            query.value(2).toString(), query.value(3).toString(),
            query.value(4).toString(), query.value(5).toString(),
            query.value(6).toString(), query.value(7).toString(), query.value(8).toByteArray(), query.value(9).toString()});
    }
    return result;
}

bool DeviceRepository::clearNotifications()
{
    return execute(QStringLiteral("DELETE FROM notifications"));
}

bool DeviceRepository::dismissNotification(const QString &deviceId, const QString &sourceKey)
{
    if (deviceId.isEmpty() || sourceKey.isEmpty() || sourceKey.size() > 512) return false;
    QSqlQuery query(m_database);
    query.prepare(QStringLiteral("UPDATE notifications SET dismissed_at = "
        "strftime('%Y-%m-%dT%H:%M:%fZ', 'now') WHERE device_id = ? AND source_key = ?"));
    query.addBindValue(deviceId);
    query.addBindValue(sourceKey);
    return query.exec() && query.numRowsAffected() > 0;
}

int DeviceRepository::notificationRetentionDays() const
{
    if (!m_database.isOpen())
        return 7;
    QSqlQuery query(m_database);
    query.prepare(QStringLiteral("SELECT value FROM settings WHERE key = "
        "'notification_retention_days'"));
    if (!query.exec() || !query.next())
        return 7;
    bool valid = false;
    const int days = query.value(0).toString().toInt(&valid);
    return valid && (days == 0 || days == 7 || days == 30) ? days : 7;
}

QString DeviceRepository::transferInboxOverride() const
{
    if (!m_database.isOpen())
        return {};
    QSqlQuery query(m_database);
    query.prepare(QStringLiteral("SELECT value FROM settings WHERE key = 'transfer_inbox'"));
    if (!query.exec() || !query.next())
        return {};
    return query.value(0).toString();
}

bool DeviceRepository::setTransferInboxOverride(const QString &path)
{
    if (!m_database.isOpen())
        return false;
    QSqlQuery query(m_database);
    if (path.isEmpty()) {
        query.prepare(QStringLiteral("DELETE FROM settings WHERE key = 'transfer_inbox'"));
    } else {
        query.prepare(QStringLiteral("INSERT INTO settings(key, value) "
            "VALUES ('transfer_inbox', ?) "
            "ON CONFLICT(key) DO UPDATE SET value=excluded.value"));
        query.addBindValue(path);
    }
    if (query.exec())
        return true;
    m_error = query.lastError().text();
    return false;
}

bool DeviceRepository::setNotificationRetentionDays(int days)
{
    if (!m_database.isOpen() || (days != 0 && days != 7 && days != 30))
        return false;
    QSqlQuery query(m_database);
    query.prepare(QStringLiteral("INSERT INTO settings(key, value) "
        "VALUES ('notification_retention_days', ?) "
        "ON CONFLICT(key) DO UPDATE SET value=excluded.value"));
    query.addBindValue(QString::number(days));
    if (!query.exec()) {
        m_error = query.lastError().text();
        return false;
    }
    return pruneNotificationHistory();
}

bool DeviceRepository::pruneNotificationHistory()
{
    if (!m_database.isOpen())
        return false;
    const int days = notificationRetentionDays();
    QSqlQuery query(m_database);
    if (days == 0) {
        return execute(QStringLiteral("DELETE FROM notifications "
            "WHERE removed_at IS NOT NULL"));
    }
    query.prepare(QStringLiteral("DELETE FROM notifications WHERE removed_at IS NOT NULL "
        "AND removed_at < strftime('%Y-%m-%dT%H:%M:%fZ', 'now', ?)"));
    query.addBindValue(QStringLiteral("-%1 days").arg(days));
    if (query.exec())
        return true;
    m_error = query.lastError().text();
    return false;
}

TransferOfferResult DeviceRepository::recordIncomingOffer(const TransferRecord &transfer)
{
    if (!m_database.isOpen() || transfer.id.isEmpty() || transfer.deviceId.isEmpty()
        || transfer.fileName.isEmpty() || transfer.size < 0
        || transfer.sha256.size() != 64)
        return TransferOfferResult::Error;
    QSqlQuery existing(m_database);
    existing.prepare(QStringLiteral("SELECT device_id, source_name, size, sha256, state "
        "FROM transfers WHERE id = ?"));
    existing.addBindValue(transfer.id);
    if (!existing.exec()) {
        m_error = existing.lastError().text();
        return TransferOfferResult::Error;
    }
    if (existing.next()) {
        if (existing.value(0).toString() != transfer.deviceId
            || existing.value(1).toString() != transfer.fileName
            || existing.value(2).toLongLong() != transfer.size
            || existing.value(3).toString() != transfer.sha256)
            return TransferOfferResult::Conflict;
        if (existing.value(4).toString() == QLatin1String("completed"))
            return TransferOfferResult::AlreadyCompleted;
        QSqlQuery retry(m_database);
        retry.prepare(QStringLiteral("UPDATE transfers SET state='awaiting_approval', "
            "error_code=NULL, ended_at=NULL WHERE id = ?"));
        retry.addBindValue(transfer.id);
        if (retry.exec())
            return TransferOfferResult::Accepted;
        m_error = retry.lastError().text();
        return TransferOfferResult::Error;
    }
    QSqlQuery insert(m_database);
    insert.prepare(QStringLiteral("INSERT INTO transfers(id, device_id, direction, "
        "source_name, size, sha256, state, started_at) "
        "VALUES (?, ?, 'incoming', ?, ?, ?, 'awaiting_approval', "
        "strftime('%Y-%m-%dT%H:%M:%fZ', 'now'))"));
    insert.addBindValue(transfer.id);
    insert.addBindValue(transfer.deviceId);
    insert.addBindValue(transfer.fileName);
    insert.addBindValue(transfer.size);
    insert.addBindValue(transfer.sha256);
    if (insert.exec())
        return TransferOfferResult::Accepted;
    m_error = insert.lastError().text();
    return TransferOfferResult::Error;
}

bool DeviceRepository::updateTransfer(const QString &id, qint64 confirmedBytes,
    const QString &state, const QString &destination, const QString &errorCode)
{
    if (!m_database.isOpen() || id.isEmpty() || confirmedBytes < 0
        || (state != QLatin1String("awaiting_approval")
            && state != QLatin1String("receiving")
            && state != QLatin1String("completed")
            && state != QLatin1String("interrupted")
            && state != QLatin1String("declined")
            && state != QLatin1String("failed")))
        return false;
    QSqlQuery query(m_database);
    query.prepare(QStringLiteral("UPDATE transfers SET confirmed_bytes = ?, state = ?, "
        "destination = CASE WHEN ? = '' THEN destination ELSE ? END, "
        "error_code = CASE WHEN ? = '' THEN NULL ELSE ? END, "
        "ended_at = CASE WHEN ? IN ('completed', 'interrupted', 'declined', 'failed') "
        "THEN strftime('%Y-%m-%dT%H:%M:%fZ', 'now') ELSE NULL END "
        "WHERE id = ?"));
    query.addBindValue(confirmedBytes);
    query.addBindValue(state);
    query.addBindValue(destination);
    query.addBindValue(destination);
    query.addBindValue(errorCode);
    query.addBindValue(errorCode);
    query.addBindValue(state);
    query.addBindValue(id);
    if (query.exec() && query.numRowsAffected() == 1)
        return true;
    m_error = query.lastError().text();
    return false;
}

QList<TransferRecord> DeviceRepository::transfers(int limit) const
{
    QList<TransferRecord> result;
    if (!m_database.isOpen() || limit < 1 || limit > 500)
        return result;
    QSqlQuery query(m_database);
    query.prepare(QStringLiteral("SELECT id, device_id, source_name, COALESCE(size, 0), "
        "COALESCE(sha256, ''), confirmed_bytes, state, COALESCE(destination, ''), "
        "COALESCE(error_code, ''), COALESCE(started_at, ''), COALESCE(ended_at, ''), "
        "direction "
        "FROM transfers ORDER BY started_at DESC LIMIT ?"));
    query.addBindValue(limit);
    if (!query.exec())
        return result;
    while (query.next()) {
        result.append({query.value(0).toString(), query.value(1).toString(),
            query.value(2).toString(), query.value(3).toLongLong(),
            query.value(4).toString(), query.value(5).toLongLong(),
            query.value(6).toString(), query.value(7).toString(),
            query.value(8).toString(), query.value(9).toString(),
            query.value(10).toString(), query.value(11).toString()});
    }
    return result;
}

bool DeviceRepository::clearTransferHistory()
{
    return execute(QStringLiteral("DELETE FROM transfers WHERE state IN "
        "('completed', 'interrupted', 'declined', 'failed')"));
}

bool DeviceRepository::hasImportedHash(const QString &sha256) const
{
    if (!m_database.isOpen() || sha256.size() != 64)
        return false;
    QSqlQuery query(m_database);
    query.prepare(QStringLiteral("SELECT path FROM imports WHERE sha256 = ?"));
    query.addBindValue(sha256);
    if (!query.exec())
        return false;
    while (query.next()) {
        if (QFileInfo::exists(query.value(0).toString()))
            return true;
    }
    return false;
}

bool DeviceRepository::recordImport(const ImportedMedia &media)
{
    if (!m_database.isOpen() || media.deviceId.isEmpty() || media.assetId.isEmpty()
        || media.sha256.size() != 64 || media.path.isEmpty())
        return false;
    QSqlQuery query(m_database);
    query.prepare(QStringLiteral("INSERT OR IGNORE INTO imports "
        "(device_id, asset_id, sha256, path, imported_at) "
        "VALUES (?, ?, ?, ?, strftime('%Y-%m-%dT%H:%M:%fZ', 'now'))"));
    query.addBindValue(media.deviceId);
    query.addBindValue(media.assetId);
    query.addBindValue(media.sha256);
    query.addBindValue(media.path);
    if (query.exec())
        return true;
    m_error = query.lastError().text();
    return false;
}

QList<ImportedMedia> DeviceRepository::imports(int limit) const
{
    QList<ImportedMedia> result;
    if (!m_database.isOpen() || limit < 1 || limit > 500)
        return result;
    QSqlQuery query(m_database);
    query.prepare(QStringLiteral("SELECT device_id, asset_id, sha256, path, imported_at "
        "FROM imports ORDER BY imported_at DESC LIMIT ?"));
    query.addBindValue(limit);
    if (!query.exec())
        return result;
    while (query.next()) {
        result.append({query.value(0).toString(), query.value(1).toString(),
            query.value(2).toString(), query.value(3).toString(),
            query.value(4).toString()});
    }
    return result;
}

QString DeviceRepository::importedMediaPath(const QString &deviceId, const QString &assetId) const
{
    QSqlQuery query(m_database);
    query.prepare(QStringLiteral("SELECT path FROM imports WHERE device_id = ? AND asset_id = ? ORDER BY imported_at DESC LIMIT 1"));
    query.addBindValue(deviceId); query.addBindValue(assetId);
    return query.exec() && query.next() ? query.value(0).toString() : QString();
}

bool DeviceRepository::upsertSelectedMedia(const SelectedMedia &media,
    const QString &snapshotId)
{
    if (!m_database.isOpen() || media.deviceId.isEmpty() || media.assetId.isEmpty()
        || media.fileName.isEmpty() || media.mime.isEmpty() || media.size < 0
        || media.thumbnailJpeg.size() > 32768)
        return false;
    QSqlQuery query(m_database);
    query.prepare(QStringLiteral("INSERT INTO selected_media "
        "(device_id, asset_id, file_name, mime, size, capture_date, "
        "thumbnail_jpeg, updated_at, sync_id) VALUES (?, ?, ?, ?, ?, ?, "
        "CASE WHEN ? = 1 THEN zeroblob(0) ELSE ? END, "
        "strftime('%Y-%m-%dT%H:%M:%fZ', 'now'), ?) "
        "ON CONFLICT(device_id, asset_id) DO UPDATE SET "
        "file_name = excluded.file_name, mime = excluded.mime, size = excluded.size, "
        "capture_date = excluded.capture_date, thumbnail_jpeg = excluded.thumbnail_jpeg, "
        "updated_at = excluded.updated_at, sync_id = excluded.sync_id"));
    query.addBindValue(media.deviceId);
    query.addBindValue(media.assetId);
    query.addBindValue(media.fileName);
    query.addBindValue(media.mime);
    query.addBindValue(media.size);
    query.addBindValue(media.captureDate);
    query.addBindValue(media.thumbnailJpeg.isEmpty() ? 1 : 0);
    query.addBindValue(media.thumbnailJpeg);
    query.addBindValue(snapshotId.isNull() ? QStringLiteral("") : snapshotId);
    if (query.exec())
        return true;
    m_error = query.lastError().text();
    return false;
}

bool DeviceRepository::finishSelectedMediaSnapshot(const QString &deviceId,
    const QString &snapshotId)
{
    if (!m_database.isOpen() || deviceId.isEmpty() || snapshotId.isEmpty())
        return false;
    QSqlQuery query(m_database);
    query.prepare(QStringLiteral("DELETE FROM selected_media "
        "WHERE device_id = ? AND sync_id != ?"));
    query.addBindValue(deviceId);
    query.addBindValue(snapshotId);
    if (query.exec()) return true;
    m_error = query.lastError().text();
    return false;
}

QList<SelectedMedia> DeviceRepository::selectedMedia(int offset, int limit) const
{
    QList<SelectedMedia> result;
    if (!m_database.isOpen() || offset < 0 || limit < 1 || limit > 50)
        return result;
    QSqlQuery query(m_database);
    query.prepare(QStringLiteral("SELECT device_id, asset_id, file_name, mime, size, "
        "COALESCE(capture_date, ''), thumbnail_jpeg, updated_at "
        "FROM selected_media ORDER BY capture_date DESC, asset_id DESC LIMIT ? OFFSET ?"));
    query.addBindValue(limit);
    query.addBindValue(offset);
    if (!query.exec())
        return result;
    while (query.next()) {
        result.append({query.value(0).toString(), query.value(1).toString(),
            query.value(2).toString(), query.value(3).toString(),
            query.value(4).toLongLong(), query.value(5).toString(),
            query.value(6).toByteArray(), query.value(7).toString()});
    }
    return result;
}

std::optional<SelectedMedia> DeviceRepository::selectedMediaById(
    const QString &deviceId, const QString &assetId) const
{
    if (!m_database.isOpen() || deviceId.isEmpty() || assetId.isEmpty())
        return std::nullopt;
    QSqlQuery query(m_database);
    query.prepare(QStringLiteral("SELECT device_id, asset_id, file_name, mime, size, "
        "COALESCE(capture_date, ''), thumbnail_jpeg, updated_at "
        "FROM selected_media WHERE device_id = ? AND asset_id = ?"));
    query.addBindValue(deviceId);
    query.addBindValue(assetId);
    if (!query.exec() || !query.next())
        return std::nullopt;
    return SelectedMedia{query.value(0).toString(), query.value(1).toString(),
        query.value(2).toString(), query.value(3).toString(),
        query.value(4).toLongLong(), query.value(5).toString(),
        query.value(6).toByteArray(), query.value(7).toString()};
}

int DeviceRepository::selectedMediaCount(const QString &deviceId) const
{
    if (!m_database.isOpen() || deviceId.isEmpty())
        return 0;
    QSqlQuery query(m_database);
    query.prepare(QStringLiteral("SELECT COUNT(*) FROM selected_media WHERE device_id = ?"));
    query.addBindValue(deviceId);
    return query.exec() && query.next() ? query.value(0).toInt() : 0;
}

bool DeviceRepository::hasSelectedMedia(const QString &deviceId,
    const QString &assetId) const
{
    if (!m_database.isOpen() || deviceId.isEmpty() || assetId.isEmpty())
        return false;
    QSqlQuery query(m_database);
    query.prepare(QStringLiteral("SELECT 1 FROM selected_media "
        "WHERE device_id = ? AND asset_id = ?"));
    query.addBindValue(deviceId);
    query.addBindValue(assetId);
    return query.exec() && query.next();
}

bool DeviceRepository::clearSelectedMedia(const QString &deviceId)
{
    if (!m_database.isOpen() || deviceId.isEmpty())
        return false;
    QSqlQuery query(m_database);
    query.prepare(QStringLiteral("DELETE FROM selected_media WHERE device_id = ?"));
    query.addBindValue(deviceId);
    if (query.exec())
        return true;
    m_error = query.lastError().text();
    return false;
}

bool DeviceRepository::clearAllSelectedMedia()
{
    return execute(QStringLiteral("DELETE FROM selected_media"));
}

QString DeviceRepository::queueSelectedMediaImport(const QString &deviceId,
    const QString &assetId)
{
    if (!m_database.isOpen() || !hasSelectedMedia(deviceId, assetId))
        return {};
    QSqlQuery active(m_database);
    active.prepare(QStringLiteral("SELECT id FROM selected_media_import_requests "
        "WHERE device_id = ? AND asset_id = ? AND state IN ('queued', 'processing') "
        "ORDER BY created_at DESC LIMIT 1"));
    active.addBindValue(deviceId);
    active.addBindValue(assetId);
    if (!active.exec())
        return {};
    if (active.next())
        return active.value(0).toString();
    QSqlQuery count(m_database);
    count.prepare(QStringLiteral("SELECT COUNT(*) FROM selected_media_import_requests "
        "WHERE device_id = ? AND state IN ('queued', 'processing')"));
    count.addBindValue(deviceId);
    if (!count.exec() || !count.next() || count.value(0).toInt() >= 20)
        return {};
    const QString id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    QSqlQuery insert(m_database);
    insert.prepare(QStringLiteral("INSERT INTO selected_media_import_requests "
        "(id, device_id, asset_id, state, created_at) "
        "VALUES (?, ?, ?, 'queued', strftime('%Y-%m-%dT%H:%M:%fZ', 'now'))"));
    insert.addBindValue(id);
    insert.addBindValue(deviceId);
    insert.addBindValue(assetId);
    return insert.exec() ? id : QString();
}

QList<SelectedMediaImportRequest> DeviceRepository::selectedMediaImportRequests(
    const QString &deviceId, int limit) const
{
    QList<SelectedMediaImportRequest> result;
    if (!m_database.isOpen() || deviceId.isEmpty() || limit < 1 || limit > 20)
        return result;
    QSqlQuery query(m_database);
    query.prepare(QStringLiteral("SELECT id, device_id, asset_id, state, "
        "COALESCE(error_code, '') FROM selected_media_import_requests "
        "WHERE device_id = ? AND state IN ('queued', 'processing') "
        "ORDER BY created_at LIMIT ?"));
    query.addBindValue(deviceId);
    query.addBindValue(limit);
    if (!query.exec())
        return result;
    while (query.next()) {
        result.append({query.value(0).toString(), query.value(1).toString(),
            query.value(2).toString(), query.value(3).toString(),
            query.value(4).toString()});
    }
    return result;
}

bool DeviceRepository::isSelectedMediaImportRequested(const QString &deviceId,
    const QString &requestId, const QString &assetId) const
{
    if (!m_database.isOpen() || deviceId.isEmpty() || requestId.isEmpty()
        || assetId.isEmpty())
        return false;
    QSqlQuery query(m_database);
    query.prepare(QStringLiteral("SELECT 1 FROM selected_media_import_requests "
        "WHERE id = ? AND device_id = ? AND asset_id = ? "
        "AND state IN ('queued', 'processing')"));
    query.addBindValue(requestId);
    query.addBindValue(deviceId);
    query.addBindValue(assetId);
    return query.exec() && query.next();
}

bool DeviceRepository::updateSelectedMediaImport(const QString &deviceId,
    const QString &requestId, const QString &state, const QString &errorCode)
{
    if (!m_database.isOpen() || deviceId.isEmpty() || requestId.isEmpty()
        || (state != QLatin1String("queued")
            && state != QLatin1String("processing")
            && state != QLatin1String("completed")
            && state != QLatin1String("failed")))
        return false;
    QSqlQuery query(m_database);
    query.prepare(QStringLiteral("UPDATE selected_media_import_requests "
        "SET state = ?, error_code = ? WHERE id = ? AND device_id = ? "
        "AND state IN ('queued', 'processing')"));
    query.addBindValue(state);
    query.addBindValue(errorCode);
    query.addBindValue(requestId);
    query.addBindValue(deviceId);
    return query.exec() && query.numRowsAffected() == 1;
}

bool DeviceRepository::failQueuedSelectedMediaImport(const QString &deviceId,
    const QString &requestId, const QString &errorCode)
{
    if (!m_database.isOpen() || deviceId.isEmpty() || requestId.isEmpty()
        || (errorCode != QLatin1String("NOT_FOUND")
            && errorCode != QLatin1String("PERMISSION_DENIED")))
        return false;
    QSqlQuery query(m_database);
    query.prepare(QStringLiteral("UPDATE selected_media_import_requests "
        "SET state = 'failed', error_code = ? WHERE id = ? AND device_id = ? "
        "AND state = 'queued'"));
    query.addBindValue(errorCode);
    query.addBindValue(requestId);
    query.addBindValue(deviceId);
    return query.exec() && query.numRowsAffected() == 1;
}

QString DeviceRepository::selectedMediaImportState(const QString &deviceId,
    const QString &assetId) const
{
    if (!m_database.isOpen() || deviceId.isEmpty() || assetId.isEmpty())
        return {};
    QSqlQuery query(m_database);
    query.prepare(QStringLiteral("SELECT state FROM selected_media_import_requests "
        "WHERE device_id = ? AND asset_id = ? ORDER BY rowid DESC LIMIT 1"));
    query.addBindValue(deviceId);
    query.addBindValue(assetId);
    return query.exec() && query.next() ? query.value(0).toString() : QString();
}

bool DeviceRepository::upsertPhoneContacts(const QString &deviceId,
    const QString &snapshotId, const QList<PhoneContact> &contacts)
{
    if (!m_database.isOpen() || deviceId.isEmpty() || snapshotId.isEmpty()
        || !m_database.transaction()) return false;
    QSqlQuery query(m_database);
    query.prepare(QStringLiteral("INSERT INTO phone_contacts "
        "(device_id, contact_id, name, numbers_json, sync_id, photo_png) "
        "VALUES (?, ?, ?, ?, ?, ?) ON CONFLICT(device_id, contact_id) DO UPDATE SET "
        "name = excluded.name, numbers_json = excluded.numbers_json, "
        "sync_id = excluded.sync_id, photo_png = excluded.photo_png"));
    for (const PhoneContact &contact : contacts) {
        QJsonArray numbers;
        for (const QString &number : contact.numbers) numbers.append(number);
        query.bindValue(0, deviceId);
        query.bindValue(1, contact.id);
        query.bindValue(2, contact.name);
        query.bindValue(3, QString::fromUtf8(
            QJsonDocument(numbers).toJson(QJsonDocument::Compact)));
        query.bindValue(4, snapshotId);
        query.bindValue(5, contact.photoPng);
        if (!query.exec()) {
            m_error = query.lastError().text();
            m_database.rollback();
            return false;
        }
    }
    if (m_database.commit()) return true;
    m_error = m_database.lastError().text();
    return false;
}

bool DeviceRepository::finishPhoneContactsSnapshot(const QString &deviceId,
    const QString &snapshotId)
{
    if (!m_database.isOpen() || deviceId.isEmpty() || snapshotId.isEmpty())
        return false;
    QSqlQuery query(m_database);
    query.prepare(QStringLiteral("DELETE FROM phone_contacts "
        "WHERE device_id = ? AND sync_id != ?"));
    query.addBindValue(deviceId);
    query.addBindValue(snapshotId);
    if (query.exec()) return true;
    m_error = query.lastError().text();
    return false;
}

bool DeviceRepository::clearPhoneContacts(const QString &deviceId)
{
    if (!m_database.isOpen() || deviceId.isEmpty()) return false;
    QSqlQuery query(m_database);
    query.prepare(QStringLiteral("DELETE FROM phone_contacts WHERE device_id = ?"));
    query.addBindValue(deviceId);
    if (query.exec()) return true;
    m_error = query.lastError().text();
    return false;
}

QList<PhoneContact> DeviceRepository::phoneContacts(int offset, int limit,
    const QString &search) const
{
    QList<PhoneContact> result;
    if (!m_database.isOpen() || offset < 0 || limit < 1 || limit > 100
        || search.size() > 100) return result;
    QSqlQuery query(m_database);
    query.prepare(QStringLiteral("SELECT device_id, contact_id, name, numbers_json, photo_png "
        "FROM phone_contacts WHERE COALESCE(?, '') = '' "
        "OR instr(lower(name), lower(?)) > 0 "
        "OR instr(numbers_json, ?) > 0 ORDER BY name COLLATE NOCASE, contact_id "
        "LIMIT ? OFFSET ?"));
    query.addBindValue(search);
    query.addBindValue(search);
    query.addBindValue(search);
    query.addBindValue(limit);
    query.addBindValue(offset);
    if (!query.exec()) return result;
    while (query.next()) {
        QStringList numbers;
        for (const QJsonValue &number : QJsonDocument::fromJson(
            query.value(3).toByteArray()).array()) numbers.append(number.toString());
        result.append({query.value(0).toString(), query.value(1).toString(),
            query.value(2).toString(), numbers, query.value(4).toByteArray()});
    }
    return result;
}

QVariantList DeviceRepository::dialerContacts(const QString &number) const
{
    if (!m_database.isOpen() || dialerDigits(number).size() < 2) return {};
    QSqlQuery query(m_database);
    if (!query.exec(QStringLiteral("SELECT device_id, contact_id, name, numbers_json FROM phone_contacts ORDER BY name COLLATE NOCASE, contact_id"))) return {};
    QVariantList contacts;
    while (query.next()) {
        QStringList numbers;
        for (const auto &value : QJsonDocument::fromJson(query.value(3).toByteArray()).array()) numbers.append(value.toString());
        contacts.append(QVariantMap{{QStringLiteral("deviceId"), query.value(0)},
            {QStringLiteral("id"), query.value(1)}, {QStringLiteral("name"), query.value(2)},
            {QStringLiteral("numbers"), numbers}});
    }
    auto matches = dialerSuggestions(contacts, number);
    for (QVariant &value : matches) {
        auto contact = value.toMap();
        QSqlQuery photo(m_database);
        photo.prepare(QStringLiteral("SELECT photo_png FROM phone_contacts WHERE device_id = ? AND contact_id = ?"));
        photo.addBindValue(contact.value(QStringLiteral("deviceId"))); photo.addBindValue(contact.value(QStringLiteral("id")));
        if (photo.exec() && photo.next() && !photo.value(0).toByteArray().isEmpty())
            contact.insert(QStringLiteral("photoUrl"), QStringLiteral("data:image/png;base64,")
                + QString::fromLatin1(photo.value(0).toByteArray().toBase64()));
        value = contact;
    }
    return matches;
}

PhoneContact DeviceRepository::phoneContactForNumber(const QString &number) const
{
    // Exact normalized matches only. Ambiguous contacts must not identify a caller.
    auto normalized = [](QString value) {
        value.remove(QRegularExpression(QStringLiteral("[ ().-]")));
        return QRegularExpression(QStringLiteral("^\\+?[0-9]{1,32}$")).match(value).hasMatch() ? value : QString();
    };
    const QString key = normalized(number);
    if (key.isEmpty() || !m_database.isOpen()) return {};
    QSqlQuery query(m_database);
    if (!query.exec(QStringLiteral("SELECT device_id, contact_id, name, numbers_json FROM phone_contacts"))) return {};
    PhoneContact result;
    while (query.next()) {
        QStringList numbers;
        bool match = false;
        for (const auto &value : QJsonDocument::fromJson(query.value(3).toByteArray()).array()) {
            numbers.append(value.toString());
            match |= normalized(value.toString()) == key;
        }
        if (!match) continue;
        if (!result.id.isEmpty()) return {};
        result = {query.value(0).toString(), query.value(1).toString(), query.value(2).toString(), numbers, {}};
    }
    if (!result.id.isEmpty()) {
        QSqlQuery photo(m_database);
        photo.prepare(QStringLiteral("SELECT photo_png FROM phone_contacts WHERE device_id = ? AND contact_id = ?"));
        photo.addBindValue(result.deviceId); photo.addBindValue(result.id);
        if (photo.exec() && photo.next()) result.photoPng = photo.value(0).toByteArray();
    }
    return result;
}

bool DeviceRepository::replaceRecentPhoneCalls(const QString &deviceId,
    const QList<RecentPhoneCall> &calls)
{
    if (!m_database.isOpen() || deviceId.isEmpty() || !m_database.transaction())
        return false;
    QSqlQuery clear(m_database);
    clear.prepare(QStringLiteral("DELETE FROM recent_phone_calls WHERE device_id = ?"));
    clear.addBindValue(deviceId);
    if (!clear.exec()) {
        m_error = clear.lastError().text();
        m_database.rollback();
        return false;
    }
    QSqlQuery query(m_database);
    query.prepare(QStringLiteral("INSERT INTO recent_phone_calls "
        "(device_id, call_id, name, number, type, at_ms) VALUES (?, ?, ?, ?, ?, ?)"));
    for (const RecentPhoneCall &call : calls) {
        query.bindValue(0, deviceId);
        query.bindValue(1, call.id);
        query.bindValue(2, call.name);
        query.bindValue(3, call.number);
        query.bindValue(4, call.type);
        query.bindValue(5, call.atMs);
        if (!query.exec()) {
            m_error = query.lastError().text();
            m_database.rollback();
            return false;
        }
    }
    if (m_database.commit()) return true;
    m_error = m_database.lastError().text();
    return false;
}

QList<RecentPhoneCall> DeviceRepository::recentPhoneCalls(int limit) const
{
    QList<RecentPhoneCall> result;
    if (!m_database.isOpen() || limit < 1 || limit > 100) return result;
    QSqlQuery query(m_database);
    query.prepare(QStringLiteral("SELECT device_id, call_id, name, number, type, at_ms "
        "FROM recent_phone_calls ORDER BY at_ms DESC LIMIT ?"));
    query.addBindValue(limit);
    if (!query.exec()) return result;
    while (query.next()) result.append({query.value(0).toString(),
        query.value(1).toString(), query.value(2).toString(),
        query.value(3).toString(), query.value(4).toString(),
        query.value(5).toLongLong()});
    return result;
}

} // namespace linkdeck
