#include "inventory_backup.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSqlError>
#include <QSqlQuery>
#include <QUuid>

namespace {
void setError(QString *error, const QString &message)
{
    if (error) *error = message;
}

QString quoteSqlString(QString value)
{
    value.replace(QLatin1Char('\''), QStringLiteral("''"));
    return QStringLiteral("'") + value + QStringLiteral("'");
}

bool runQuickCheck(QSqlDatabase &database, QString *error)
{
    QSqlQuery query(database);
    if (!query.exec(QStringLiteral("PRAGMA quick_check")) || !query.next()) {
        setError(error, query.lastError().text().isEmpty()
            ? QStringLiteral("SQLite integrity check did not return a result.")
            : query.lastError().text());
        return false;
    }
    if (query.value(0).toString().compare(QStringLiteral("ok"), Qt::CaseInsensitive) != 0) {
        setError(error, QStringLiteral("SQLite integrity check failed: %1").arg(query.value(0).toString()));
        return false;
    }
    return true;
}
}

bool InventoryBackup::validate(const QString &databasePath, QString *error)
{
    const QFileInfo info(databasePath);
    if (!info.exists() || !info.isFile() || info.size() <= 0) {
        setError(error, QStringLiteral("The selected backup does not exist or is empty."));
        return false;
    }

    const QString connectionName = QStringLiteral("inventory_backup_check_%1")
        .arg(QUuid::createUuid().toString(QUuid::WithoutBraces));
    bool valid = false;
    {
        QSqlDatabase check = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), connectionName);
        check.setDatabaseName(info.absoluteFilePath());
        check.setConnectOptions(QStringLiteral("QSQLITE_OPEN_READONLY"));
        if (!check.open()) {
            setError(error, QStringLiteral("Could not open the backup read-only: %1").arg(check.lastError().text()));
        } else {
            valid = runQuickCheck(check, error);
            if (valid) {
                QSqlQuery version(check);
                if (!version.exec(QStringLiteral("PRAGMA user_version")) || !version.next()) {
                    setError(error, QStringLiteral("Backup schema version could not be read."));
                    valid = false;
                } else if (version.value(0).toInt() < 0 || version.value(0).toInt() > 2) {
                    setError(error, QStringLiteral("Backup schema version is not supported by this application."));
                    valid = false;
                }
            }
            if (valid) {
                const QList<QPair<QString, QStringList>> requiredTables = {
                    {QStringLiteral("devices"), {
                        QStringLiteral("device_key"), QStringLiteral("ip"), QStringLiteral("mac"),
                        QStringLiteral("manufacturer"), QStringLiteral("model"), QStringLiteral("firmware"),
                        QStringLiteral("serial"), QStringLiteral("hardware"), QStringLiteral("activation"),
                        QStringLiteral("source"), QStringLiteral("is_candidate"), QStringLiteral("last_seen"),
                        QStringLiteral("created_at"), QStringLiteral("user_label"),
                        QStringLiteral("reachability_status"), QStringLiteral("reachability_checked_at"),
                        QStringLiteral("last_successful_response_at"), QStringLiteral("interface_name"),
                        QStringLiteral("onvif_endpoint"), QStringLiteral("device_service_url"),
                        QStringLiteral("network_summary"), QStringLiteral("capabilities"),
                        QStringLiteral("open_ports"), QStringLiteral("network_interface_token"),
                        QStringLiteral("ipv4_address"), QStringLiteral("ipv4_subnet_mask"),
                        QStringLiteral("ipv4_gateway"), QStringLiteral("ipv4_dns_server"),
                        QStringLiteral("ipv4_dhcp_enabled"), QStringLiteral("ipv4_config_known")
                    }},
                    {QStringLiteral("operation_history"), {
                        QStringLiteral("id"), QStringLiteral("occurred_at"),
                        QStringLiteral("operation"), QStringLiteral("target"),
                        QStringLiteral("outcome"), QStringLiteral("details")
                    }}
                };
                for (const auto &table : requiredTables) {
                    QSqlQuery columns(check);
                    if (!columns.exec(QStringLiteral("PRAGMA table_info(%1)").arg(table.first))) {
                        setError(error, QStringLiteral("Could not inspect backup table %1: %2")
                            .arg(table.first, columns.lastError().text()));
                        valid = false;
                        break;
                    }
                    QStringList actual;
                    while (columns.next()) actual << columns.value(1).toString();
                    for (const QString &required : table.second) {
                        if (!actual.contains(required)) {
                            setError(error, QStringLiteral("Backup table %1 is missing required column %2.")
                                .arg(table.first, required));
                            valid = false;
                            break;
                        }
                    }
                    if (!valid) break;
                }
            }
            check.close();
        }
    }
    QSqlDatabase::removeDatabase(connectionName);
    return valid;
}

bool InventoryBackup::create(const QSqlDatabase &database, const QString &destinationPath,
                             QString *error)
{
    if (!database.isValid() || !database.isOpen()) {
        setError(error, QStringLiteral("The inventory database is not open."));
        return false;
    }
    const QFileInfo destination(destinationPath);
    if (destinationPath.trimmed().isEmpty() || destination.absoluteFilePath() ==
        QFileInfo(database.databaseName()).absoluteFilePath()) {
        setError(error, QStringLiteral("Choose a separate backup file path."));
        return false;
    }
    if (!QDir().mkpath(destination.absolutePath())) {
        setError(error, QStringLiteral("Could not create the backup directory."));
        return false;
    }
    if (QFileInfo::exists(destination.absoluteFilePath())) {
        setError(error, QStringLiteral("The backup destination already exists; choose a new filename."));
        return false;
    }

    QSqlQuery query(database);
    const QString sql = QStringLiteral("VACUUM INTO %1").arg(quoteSqlString(destination.absoluteFilePath()));
    if (!query.exec(sql)) {
        setError(error, QStringLiteral("SQLite backup failed: %1").arg(query.lastError().text()));
        return false;
    }
    if (!validate(destination.absoluteFilePath(), error)) {
        QFile::remove(destination.absoluteFilePath());
        return false;
    }
    return true;
}

bool InventoryBackup::restore(QSqlDatabase &database, const QString &backupPath, QString *error)
{
    if (!database.isValid() || !database.isOpen()) {
        setError(error, QStringLiteral("The inventory database is not open."));
        return false;
    }
    const QString targetPath = QFileInfo(database.databaseName()).absoluteFilePath();
    const QString sourcePath = QFileInfo(backupPath).absoluteFilePath();
    if (targetPath == sourcePath) {
        setError(error, QStringLiteral("The backup cannot be the active inventory database."));
        return false;
    }
    if (!validate(sourcePath, error)) return false;

    const QString timestamp = QDateTime::currentDateTimeUtc().toString(QStringLiteral("yyyyMMdd-HHmmsszzz"));
    const QString safetyPath = targetPath + QStringLiteral(".pre-restore-") + timestamp + QStringLiteral(".sqlite");
    if (!create(database, safetyPath, error)) return false;

    const QString stagedPath = targetPath + QStringLiteral(".restore-tmp");
    const QString replacedPath = targetPath + QStringLiteral(".replaced-tmp");
    QFile::remove(stagedPath);
    QFile::remove(replacedPath);
    if (!QFile::copy(sourcePath, stagedPath)) {
        setError(error, QStringLiteral("Could not stage the selected backup beside the inventory database."));
        return false;
    }

    // Do not replace the database unless SQLite has successfully checkpointed
    // every WAL page and switched out of WAL mode. Removing sidecars before this
    // point can discard committed data.
    QSqlQuery checkpoint(database);
    if (!checkpoint.exec(QStringLiteral("PRAGMA wal_checkpoint(FULL)")) ||
        !checkpoint.next()) {
        QFile::remove(stagedPath);
        setError(error, QStringLiteral("Could not checkpoint the active inventory before restore: %1")
            .arg(checkpoint.lastError().text()));
        return false;
    }
    const int busy = checkpoint.value(0).toInt();
    const int logFrames = checkpoint.value(1).toInt();
    const int checkpointedFrames = checkpoint.value(2).toInt();
    if (busy != 0 || (logFrames >= 0 && checkpointedFrames < logFrames)) {
        QFile::remove(stagedPath);
        setError(error, QStringLiteral("SQLite could not checkpoint the complete inventory WAL; restore was cancelled."));
        return false;
    }

    QSqlQuery journal(database);
    if (!journal.exec(QStringLiteral("PRAGMA journal_mode=DELETE")) || !journal.next() ||
        journal.value(0).toString().compare(QStringLiteral("delete"), Qt::CaseInsensitive) != 0) {
        QFile::remove(stagedPath);
        setError(error, QStringLiteral("SQLite could not leave WAL mode; restore was cancelled."));
        return false;
    }
    database.close();
    if (!QFile::rename(targetPath, replacedPath)) {
        QFile::remove(stagedPath);
        database.open();
        setError(error, QStringLiteral("Could not move the current inventory aside before restore."));
        return false;
    }
    if (!QFile::rename(stagedPath, targetPath)) {
        QFile::rename(replacedPath, targetPath);
        database.open();
        setError(error, QStringLiteral("Could not install the validated backup; the previous inventory was restored."));
        return false;
    }

    if (database.open() && runQuickCheck(database, error)) {
        QFile::remove(replacedPath);
        return true;
    }

    database.close();
    QFile::remove(targetPath);
    QFile::rename(replacedPath, targetPath);
    const bool reopened = database.open();
    if (error && error->isEmpty())
        *error = QStringLiteral("Restored database failed validation; the previous inventory was reinstated%1.")
            .arg(reopened ? QString() : QStringLiteral(" but could not be reopened"));
    return false;
}
