#include "DeviceRepository.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSqlError>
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
    while (notificationColumns.next()) {
        if (notificationColumns.value(1).toString() == QLatin1String("package_name"))
            hasPackageName = true;
    }
    if (!hasPackageName && !execute(QStringLiteral("ALTER TABLE notifications "
        "ADD COLUMN package_name TEXT NOT NULL DEFAULT ''")))
        return false;
    if (!execute(QStringLiteral("CREATE TABLE IF NOT EXISTS media_assets ("
        "device_id TEXT NOT NULL REFERENCES devices(id) ON DELETE CASCADE, "
        "asset_id TEXT NOT NULL, mime TEXT, size INTEGER, modified_at TEXT, "
        "PRIMARY KEY(device_id, asset_id))")))
        return false;
    if (!execute(QStringLiteral("CREATE TABLE IF NOT EXISTS imports ("
        "device_id TEXT NOT NULL REFERENCES devices(id) ON DELETE CASCADE, "
        "asset_id TEXT NOT NULL, sha256 TEXT NOT NULL, path TEXT NOT NULL, "
        "imported_at TEXT NOT NULL, PRIMARY KEY(device_id, asset_id, sha256))")))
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

NotificationWriteResult DeviceRepository::upsertNotification(
    const PhoneNotification &notification)
{
    if (!m_database.isOpen() || notification.deviceId.isEmpty()
        || notification.sourceKey.isEmpty() || notification.sourceKey.size() > 512
        || notification.packageName.isEmpty() || notification.packageName.size() > 256
        || notification.app.isEmpty() || notification.app.size() > 120
        || notification.title.size() > 512 || notification.body.size() > 2048
        || notification.postedAt.isEmpty())
        return NotificationWriteResult::Error;
    QSqlQuery previous(m_database);
    previous.prepare(QStringLiteral("SELECT package_name, app, title, body, "
        "posted_at, removed_at FROM notifications WHERE device_id = ? AND source_key = ?"));
    previous.addBindValue(notification.deviceId);
    previous.addBindValue(notification.sourceKey);
    if (!previous.exec()) {
        m_error = previous.lastError().text();
        return NotificationWriteResult::Error;
    }
    if (previous.next() && previous.value(0).toString() == notification.packageName
        && previous.value(1).toString() == notification.app
        && previous.value(2).toString() == notification.title
        && previous.value(3).toString() == notification.body
        && previous.value(4).toString() == notification.postedAt
        && previous.value(5).isNull())
        return NotificationWriteResult::Unchanged;
    QSqlQuery write(m_database);
    write.prepare(QStringLiteral("INSERT INTO notifications "
        "(device_id, source_key, package_name, app, title, body, posted_at, removed_at) "
        "VALUES (?, ?, ?, ?, ?, ?, ?, NULL) "
        "ON CONFLICT(device_id, source_key) DO UPDATE SET "
        "package_name=excluded.package_name, app=excluded.app, title=excluded.title, "
        "body=excluded.body, posted_at=excluded.posted_at, removed_at=NULL"));
    write.addBindValue(notification.deviceId);
    write.addBindValue(notification.sourceKey);
    write.addBindValue(notification.packageName);
    write.addBindValue(notification.app);
    write.addBindValue(notification.title);
    write.addBindValue(notification.body);
    write.addBindValue(notification.postedAt);
    if (write.exec())
        return NotificationWriteResult::Changed;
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
        "title, body, posted_at, COALESCE(removed_at, '') "
        "FROM notifications ORDER BY posted_at DESC LIMIT ?"));
    query.addBindValue(limit);
    if (!query.exec())
        return result;
    while (query.next()) {
        result.append({query.value(0).toString(), query.value(1).toString(),
            query.value(2).toString(), query.value(3).toString(),
            query.value(4).toString(), query.value(5).toString(),
            query.value(6).toString(), query.value(7).toString()});
    }
    return result;
}

bool DeviceRepository::clearNotifications()
{
    return execute(QStringLiteral("DELETE FROM notifications"));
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

} // namespace linkdeck
