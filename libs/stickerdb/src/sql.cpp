#include "sql.h"

#include "hwio/core/error.h"
#include "hwio/core/log.h"
#include "hwio/core/result.h"

#include <QLoggingCategory>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QString>
#include <QStringLiteral>
#include <QVariant>
#include <QtLogging>

#include <expected>
#include <format>
#include <initializer_list>
#include <string>
#include <string_view>

namespace hwio::stickerdb::sql {

namespace {

constexpr int sqliteBusy = 5;
constexpr int sqliteLocked = 6;

} // namespace

bool isBusy(const QSqlError& error) {
    bool ok = false;
    const int code = error.nativeErrorCode().toInt(&ok);
    if (!ok) {
        return false;
    }
    const int primary = code & 0xFF;
    return primary == sqliteBusy || primary == sqliteLocked;
}

Error toError(const QSqlError& error, std::string_view what) {
    const std::string detail = std::format("{}: {} (SQLite {})", what, error.text().toStdString(),
                                           error.nativeErrorCode().toStdString());
    return makeError(isBusy(error) ? ErrorCode::StickerDbBusy : ErrorCode::StickerDbUnavailable,
                     detail);
}

Result<QSqlQuery> run(const QSqlDatabase& db, const QString& statement,
                      std::initializer_list<QVariant> values) {
    QSqlQuery query(db);
    query.setForwardOnly(true);
    // The statement (values are bound, never part of it) names the failing step in `detail`.
    const std::string step = statement.left(48).toStdString();
    if (!query.prepare(statement)) {
        return std::unexpected(toError(query.lastError(), "prepare " + step));
    }
    for (const QVariant& value : values) {
        query.addBindValue(value);
    }
    if (!query.exec()) {
        return std::unexpected(toError(query.lastError(), step));
    }
    return query;
}

Result<Transaction> Transaction::begin(const QSqlDatabase& db) {
    QSqlQuery query(db);
    if (!query.exec(QStringLiteral("BEGIN IMMEDIATE"))) {
        return std::unexpected(toError(query.lastError(), "begin"));
    }
    return Transaction(db);
}

Transaction::Transaction(Transaction&& other) noexcept : m_db(other.m_db), m_open(other.m_open) {
    other.m_open = false;
}

Transaction::~Transaction() {
    if (!m_open) {
        return;
    }
    QSqlQuery query(m_db);
    if (!query.exec(QStringLiteral("ROLLBACK"))) {
        qCWarning(log::lcSticker).noquote()
            << "Saved STICKERs: rollback failed:" << query.lastError().text();
    }
}

Status Transaction::commit() {
    QSqlQuery query(m_db);
    if (!query.exec(QStringLiteral("COMMIT"))) {
        return std::unexpected(toError(query.lastError(), "commit"));
    }
    m_open = false;
    return {};
}

} // namespace hwio::stickerdb::sql
