#pragma once

// Qt SQL helpers of libs/stickerdb (database thread only): error mapping, statements with bound
// values, and the BEGIN IMMEDIATE transaction (plan 0068, ADR-0463).

#include "hwio/core/error.h"
#include "hwio/core/result.h"

#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QString>
#include <QVariant>

#include <initializer_list>
#include <string_view>
#include <utility>

namespace hwio::stickerdb::sql {

// SQLITE_BUSY / SQLITE_LOCKED (also as extended result codes) → stickerdb.busy, anything else
// → stickerdb.unavailable; `what` and the driver's text go to `detail`.
[[nodiscard]] Error toError(const QSqlError& error, std::string_view what);
[[nodiscard]] bool isBusy(const QSqlError& error);

// Prepares and executes `statement` with positional values. The query stays positioned for
// next() / value().
[[nodiscard]] Result<QSqlQuery> run(const QSqlDatabase& db, const QString& statement,
                                    std::initializer_list<QVariant> values = {});

// One write transaction: BEGIN IMMEDIATE (waits up to busy_timeout for the write lock), COMMIT in
// commit(); the destructor rolls back when commit() was not reached.
class Transaction {
public:
    [[nodiscard]] static Result<Transaction> begin(const QSqlDatabase& db);
    ~Transaction();
    Transaction(Transaction&& other) noexcept;
    Transaction& operator=(Transaction&&) = delete;
    Transaction(const Transaction&) = delete;
    Transaction& operator=(const Transaction&) = delete;

    [[nodiscard]] Status commit();

private:
    explicit Transaction(QSqlDatabase db) : m_db(std::move(db)) {}
    QSqlDatabase m_db;
    bool m_open = true;
};

} // namespace hwio::stickerdb::sql
