#pragma once

#include <QSqlDatabase>
#include <QString>

namespace linkdeck {

// Creates and upgrades the device database.
//
// The stored schema_version selects which migrations still have to run. Each
// migration and its version bump commit together, so an interrupted upgrade
// resumes from the last completed step.
class DeviceSchema final {
public:
    // Version written by the newest migration.
    static int currentVersion();

    explicit DeviceSchema(const QSqlDatabase &database);

    // Brings the database to currentVersion(). Returns false and sets error()
    // when a step fails or the database was written by a newer release.
    bool apply();
    QString error() const;

private:
    using Step = bool (DeviceSchema::*)();
    struct Migration {
        int version;
        Step step;
    };
    static const Migration *migrations(int *count);

    bool execute(const QString &sql);
    bool storedVersion(int *version);
    bool runMigration(const Migration &migration);
    bool ensureColumn(const QString &table, const QString &column, const QString &definition);

    // Version 2: every table and column that releases before numbered
    // migrations created on demand.
    bool createBaseline();

    QSqlDatabase m_database;
    QString m_error;
};

} // namespace linkdeck
