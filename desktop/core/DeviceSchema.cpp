#include "DeviceSchema.h"

#include <QSqlError>
#include <QSqlQuery>
#include <QStringList>
#include <QVariant>

namespace linkdeck {

namespace {

// Tables as first created. Columns added afterwards are listed in
// baselineColumns so that databases of any earlier shape converge.
const char *const baselineTables[] = {
    "CREATE TABLE IF NOT EXISTS devices ("
    "id TEXT PRIMARY KEY, name TEXT NOT NULL, platform TEXT NOT NULL, "
    "public_key_fingerprint TEXT NOT NULL UNIQUE, last_seen TEXT, revoked_at TEXT)",

    "CREATE TABLE IF NOT EXISTS phone_status ("
    "device_id TEXT PRIMARY KEY REFERENCES devices(id) ON DELETE CASCADE, "
    "status_json TEXT NOT NULL)",

    "CREATE TABLE IF NOT EXISTS device_capabilities ("
    "device_id TEXT NOT NULL REFERENCES devices(id) ON DELETE CASCADE, "
    "capability TEXT NOT NULL, PRIMARY KEY(device_id, capability))",

    "CREATE TABLE IF NOT EXISTS event_cursors ("
    "device_id TEXT PRIMARY KEY REFERENCES devices(id) ON DELETE CASCADE, "
    "cursor INTEGER NOT NULL DEFAULT 0)",

    "CREATE TABLE IF NOT EXISTS request_receipts ("
    "device_id TEXT NOT NULL REFERENCES devices(id) ON DELETE CASCADE, "
    "request_id TEXT NOT NULL, completed_at TEXT NOT NULL, "
    "PRIMARY KEY(device_id, request_id))",

    "CREATE TABLE IF NOT EXISTS notifications ("
    "device_id TEXT NOT NULL REFERENCES devices(id) ON DELETE CASCADE, "
    "source_key TEXT NOT NULL, package_name TEXT NOT NULL DEFAULT '', "
    "app TEXT NOT NULL, title TEXT, body TEXT, "
    "posted_at TEXT NOT NULL, removed_at TEXT, "
    "PRIMARY KEY(device_id, source_key))",

    "CREATE TABLE IF NOT EXISTS media_assets ("
    "device_id TEXT NOT NULL REFERENCES devices(id) ON DELETE CASCADE, "
    "asset_id TEXT NOT NULL, mime TEXT, size INTEGER, modified_at TEXT, "
    "PRIMARY KEY(device_id, asset_id))",

    "CREATE TABLE IF NOT EXISTS selected_media ("
    "device_id TEXT NOT NULL REFERENCES devices(id) ON DELETE CASCADE, "
    "asset_id TEXT NOT NULL, file_name TEXT NOT NULL, mime TEXT NOT NULL, "
    "size INTEGER NOT NULL, capture_date TEXT, thumbnail_jpeg BLOB NOT NULL, "
    "updated_at TEXT NOT NULL, sync_id TEXT NOT NULL DEFAULT '', "
    "PRIMARY KEY(device_id, asset_id))",

    "CREATE TABLE IF NOT EXISTS selected_media_import_requests ("
    "id TEXT PRIMARY KEY, device_id TEXT NOT NULL, asset_id TEXT NOT NULL, "
    "state TEXT NOT NULL, error_code TEXT, created_at TEXT NOT NULL, "
    "FOREIGN KEY(device_id, asset_id) REFERENCES selected_media(device_id, asset_id) "
    "ON DELETE CASCADE)",

    "CREATE TABLE IF NOT EXISTS imports ("
    "device_id TEXT NOT NULL REFERENCES devices(id) ON DELETE CASCADE, "
    "asset_id TEXT NOT NULL, sha256 TEXT NOT NULL, path TEXT NOT NULL, "
    "imported_at TEXT NOT NULL, PRIMARY KEY(device_id, asset_id, sha256))",

    "CREATE INDEX IF NOT EXISTS imports_sha256_idx ON imports(sha256)",

    "CREATE TABLE IF NOT EXISTS transfers ("
    "id TEXT PRIMARY KEY, device_id TEXT NOT NULL REFERENCES devices(id), "
    "direction TEXT NOT NULL, source_name TEXT NOT NULL, destination TEXT, "
    "size INTEGER, sha256 TEXT, confirmed_bytes INTEGER NOT NULL DEFAULT 0, "
    "state TEXT NOT NULL, error_code TEXT, started_at TEXT, ended_at TEXT)",

    "CREATE TABLE IF NOT EXISTS shared_items ("
    "id TEXT NOT NULL, device_id TEXT NOT NULL REFERENCES devices(id) ON DELETE CASCADE, "
    "kind TEXT NOT NULL, body TEXT NOT NULL, received_at TEXT NOT NULL, "
    "PRIMARY KEY(device_id, id))",

    "CREATE TABLE IF NOT EXISTS outgoing_shares ("
    "id TEXT PRIMARY KEY, device_id TEXT NOT NULL REFERENCES devices(id) ON DELETE CASCADE, "
    "kind TEXT NOT NULL, body TEXT NOT NULL, created_at TEXT NOT NULL)",

    "CREATE TABLE IF NOT EXISTS outgoing_files ("
    "id TEXT PRIMARY KEY, device_id TEXT NOT NULL REFERENCES devices(id) ON DELETE CASCADE, "
    "path TEXT NOT NULL, file_name TEXT NOT NULL, size INTEGER NOT NULL, "
    "sha256 TEXT NOT NULL, "
    "modified_ms INTEGER NOT NULL, created_at TEXT NOT NULL)",

    "CREATE TABLE IF NOT EXISTS phone_contacts ("
    "device_id TEXT NOT NULL REFERENCES devices(id) ON DELETE CASCADE, "
    "contact_id TEXT NOT NULL, name TEXT NOT NULL, numbers_json TEXT NOT NULL, "
    "sync_id TEXT NOT NULL, PRIMARY KEY(device_id, contact_id))",

    "CREATE INDEX IF NOT EXISTS phone_contacts_name_idx ON phone_contacts(name)",

    "CREATE TABLE IF NOT EXISTS recent_phone_calls ("
    "device_id TEXT NOT NULL REFERENCES devices(id) ON DELETE CASCADE, "
    "call_id TEXT NOT NULL, name TEXT NOT NULL, number TEXT NOT NULL, "
    "type TEXT NOT NULL, at_ms INTEGER NOT NULL, "
    "PRIMARY KEY(device_id, call_id))",

    "CREATE TABLE IF NOT EXISTS settings (key TEXT PRIMARY KEY, value TEXT NOT NULL)",
};

struct Column {
    const char *table;
    const char *name;
    const char *definition;
};

// Columns that earlier releases added to existing tables one by one.
const Column baselineColumns[] = {
    {"notifications", "actions_json", "TEXT NOT NULL DEFAULT '[]'"},
    // The listener uses this immutable app identifier; labels alone cannot
    // identify filter choices.
    {"notifications", "package_name", "TEXT NOT NULL DEFAULT ''"},
    {"notifications", "app_icon_png", "BLOB"},
    {"notifications", "dismissed_at", "TEXT"},
    {"selected_media", "sync_id", "TEXT NOT NULL DEFAULT ''"},
    {"phone_contacts", "photo_png", "BLOB"},
};

} // namespace

const DeviceSchema::Migration *DeviceSchema::migrations(int *count)
{
    // Append new steps with the next version number. Never edit or reorder a
    // released step: installed databases have already run it.
    static const Migration list[] = {
        {2, &DeviceSchema::createBaseline},
    };
    *count = int(sizeof(list) / sizeof(list[0]));
    return list;
}

int DeviceSchema::currentVersion()
{
    int count = 0;
    const Migration *list = migrations(&count);
    return list[count - 1].version;
}

DeviceSchema::DeviceSchema(const QSqlDatabase &database)
    : m_database(database)
{
}

QString DeviceSchema::error() const
{
    return m_error;
}

bool DeviceSchema::execute(const QString &sql)
{
    QSqlQuery query(m_database);
    if (query.exec(sql))
        return true;
    m_error = query.lastError().text();
    return false;
}

bool DeviceSchema::storedVersion(int *version)
{
    // Databases written before numbered migrations report version 1, or have
    // no version row at all. Both mean "shape unknown; run every step".
    if (!execute(QStringLiteral(
            "CREATE TABLE IF NOT EXISTS schema_version (version INTEGER NOT NULL)"))
        || !execute(QStringLiteral("INSERT INTO schema_version(version) "
            "SELECT 1 WHERE NOT EXISTS (SELECT 1 FROM schema_version)")))
        return false;
    QSqlQuery query(m_database);
    if (!query.exec(QStringLiteral("SELECT MAX(version) FROM schema_version"))
        || !query.next()) {
        m_error = query.lastError().text();
        return false;
    }
    *version = query.value(0).toInt();
    return true;
}

bool DeviceSchema::apply()
{
    // Foreign keys are per connection and cannot change inside a transaction.
    if (!execute(QStringLiteral("PRAGMA foreign_keys = ON")))
        return false;
    int version = 0;
    if (!storedVersion(&version))
        return false;
    if (version > currentVersion()) {
        m_error = QStringLiteral("The database was created by a newer LinkDeck release "
            "(schema %1; this release supports %2)").arg(version).arg(currentVersion());
        return false;
    }
    int count = 0;
    const Migration *list = migrations(&count);
    for (int index = 0; index < count; ++index) {
        if (list[index].version > version && !runMigration(list[index]))
            return false;
    }
    return true;
}

bool DeviceSchema::runMigration(const Migration &migration)
{
    if (!m_database.transaction()) {
        m_error = m_database.lastError().text();
        return false;
    }
    if ((this->*migration.step)()
        && execute(QStringLiteral("UPDATE schema_version SET version = %1")
            .arg(migration.version))
        && m_database.commit())
        return true;
    if (m_error.isEmpty())
        m_error = m_database.lastError().text();
    m_database.rollback();
    return false;
}

bool DeviceSchema::ensureColumn(const QString &table, const QString &column,
    const QString &definition)
{
    QSqlQuery columns(m_database);
    if (!columns.exec(QStringLiteral("PRAGMA table_info(%1)").arg(table))) {
        m_error = columns.lastError().text();
        return false;
    }
    while (columns.next()) {
        if (columns.value(1).toString() == column)
            return true;
    }
    columns.finish();
    return execute(QStringLiteral("ALTER TABLE %1 ADD COLUMN %2 %3")
        .arg(table, column, definition));
}

bool DeviceSchema::createBaseline()
{
    for (const char *statement : baselineTables) {
        if (!execute(QString::fromLatin1(statement)))
            return false;
    }
    for (const Column &column : baselineColumns) {
        if (!ensureColumn(QString::fromLatin1(column.table), QString::fromLatin1(column.name),
                QString::fromLatin1(column.definition)))
            return false;
    }
    return true;
}

} // namespace linkdeck
