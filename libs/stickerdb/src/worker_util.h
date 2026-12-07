#pragma once

// Small helpers shared by the Worker sources (database thread only).

#include "hwio/core/error.h"
#include "hwio/core/localized_text.h"
#include "hwio/core/result.h"
#include "hwio/stickerdb/types.h"

#include <QByteArray>
#include <QSqlDatabase>
#include <QString>
#include <QVariant>
#include <QtTypes>

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace hwio::stickerdb::util {

[[nodiscard]] inline qlonglong toMs(TimePoint at) {
    return std::chrono::duration_cast<std::chrono::milliseconds>(at.time_since_epoch()).count();
}

[[nodiscard]] inline TimePoint fromMs(qlonglong ms) {
    return TimePoint(std::chrono::duration_cast<Clock::duration>(std::chrono::milliseconds(ms)));
}

// A non-null QString (a null QString binds as SQL NULL, which the TEXT NOT NULL columns refuse).
[[nodiscard]] QString text(std::string_view value);

[[nodiscard]] QByteArray toBlob(const std::vector<std::byte>& bytes);
// nullopt for NULL.
[[nodiscard]] std::optional<std::vector<std::byte>> fromBlob(const QVariant& value);

// usage.invalid_argument with a translated message (context "hwio::stickerdb").
[[nodiscard]] Error invalidArgument(const char* source, std::initializer_list<TextArg> args);

// Overwrites the characters (best effort for text that held key material).
void wipe(std::string& text) noexcept;

struct KeyRow {
    bool exists = false;
    std::string name;
    std::optional<std::vector<std::byte>> secretKey;
    std::optional<std::vector<std::byte>> previousSecretKey;
    std::optional<std::vector<std::byte>> vendorKey;
};
[[nodiscard]] Result<KeyRow> readKeyRow(const QSqlDatabase& db, std::uint32_t serial);

} // namespace hwio::stickerdb::util
