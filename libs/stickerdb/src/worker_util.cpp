#include "worker_util.h"

#include "hwio/core/error.h"
#include "hwio/core/localized_text.h"
#include "hwio/core/result.h"
#include "sql.h"

#include <QByteArray>
#include <QLatin1String>
#include <QSqlDatabase>
#include <QString>
#include <QStringLiteral>
#include <QVariant>
#include <QtTypes>

#include <cstddef>
#include <cstdint>
#include <expected>
#include <initializer_list>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace hwio::stickerdb::util {

QString text(std::string_view value) {
    QString out = QString::fromUtf8(value.data(), static_cast<qsizetype>(value.size()));
    if (out.isNull()) {
        out = QLatin1String("");
    }
    return out;
}

QByteArray toBlob(const std::vector<std::byte>& bytes) {
    QByteArray out;
    out.reserve(static_cast<qsizetype>(bytes.size()));
    for (const std::byte b : bytes) {
        out.append(static_cast<char>(b));
    }
    return out;
}

std::optional<std::vector<std::byte>> fromBlob(const QVariant& value) {
    if (value.isNull()) {
        return std::nullopt;
    }
    const QByteArray raw = value.toByteArray();
    std::vector<std::byte> out;
    out.reserve(static_cast<std::size_t>(raw.size()));
    for (const char c : raw) {
        out.push_back(static_cast<std::byte>(c));
    }
    return out;
}

Error invalidArgument(const char* source, std::initializer_list<TextArg> args) {
    Error error = makeError(ErrorCode::UsageInvalidArgument);
    setText(error, ErrorText::Message, "hwio::stickerdb", source, args);
    return error;
}

void wipe(std::string& text) noexcept {
    // Volatile writes: not optimised away as a dead store.
    const std::span<volatile char> chars(text.data(), text.size());
    for (volatile char& c : chars) {
        c = '\0';
    }
    text.clear();
}

Result<KeyRow> readKeyRow(const QSqlDatabase& db, std::uint32_t serial) {
    auto query = sql::run(db,
                          QStringLiteral("SELECT name, secret_key, previous_secret_key, vendor_key "
                                         "FROM sticker WHERE serial = ?"),
                          {static_cast<qlonglong>(serial)});
    if (!query) {
        return std::unexpected(std::move(query).error());
    }
    KeyRow row;
    if (!query->next()) {
        return row;
    }
    row.exists = true;
    row.name = query->value(0).toString().toStdString();
    row.secretKey = fromBlob(query->value(1));
    row.previousSecretKey = fromBlob(query->value(2));
    row.vendorKey = fromBlob(query->value(3));
    return row;
}

} // namespace hwio::stickerdb::util
