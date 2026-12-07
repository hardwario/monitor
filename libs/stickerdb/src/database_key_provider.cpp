#include "hwio/stickerdb/database_key_provider.h"

#include "hwio/core/error.h"
#include "hwio/core/result.h"
#include "hwio/crypto/secret_key.h"
#include "hwio/sticker/key_provider.h"
#include "hwio/stickerdb/sticker_database.h"
#include "hwio/stickerdb/sticker_database_host.h"

#include <cstdint>
#include <expected>
#include <future>
#include <optional>
#include <utility>

namespace hwio::stickerdb {

Result<std::optional<sticker::DeviceKeys>> DatabaseKeyProvider::lookup(std::uint32_t serial) {
    Result<std::optional<sticker::DeviceKeys>> found = takeResult(m_database->findKeys(serial));
    if (found) {
        m_lastError.reset();
    } else {
        m_lastError = found.error();
    }
    return found;
}

std::optional<sticker::DeviceKeys> DatabaseKeyProvider::find(std::uint32_t serial) {
    Result<std::optional<sticker::DeviceKeys>> found = lookup(serial);
    if (!found) {
        return std::nullopt;
    }
    return std::move(*found);
}

Status DatabaseKeyProvider::stageNewSecret(std::uint32_t serial, const crypto::SecretKey& next) {
    return takeResult(m_database->stageNewSecret(serial, next.clone()));
}

Status DatabaseKeyProvider::commitNewSecret(std::uint32_t serial) {
    return takeResult(m_database->commitNewSecret(serial));
}

Status DatabaseKeyProvider::rollbackNewSecret(std::uint32_t serial) {
    return takeResult(m_database->rollbackNewSecret(serial));
}

} // namespace hwio::stickerdb
