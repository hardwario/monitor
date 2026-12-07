#pragma once

// DatabaseKeyProvider - the database of saved STICKERs as a sticker::IKeyProvider (plan 0068 step
// B4; ADR-0463 keeps ADR-0344's ordering rule): find() → StickerDatabase::findKeys,
// stageNewSecret() / commitNewSecret() / rollbackNewSecret() → the database's functions of the
// same name, which commit durably before they return (synchronous=FULL), so a set_secret_key /
// vendor_reset is sent only after the new key is saved.
//
// Every call blocks until the database thread answered: use it only where the caller may block
// (the CLI's main thread, a reader worker while its owner waits, the database host's thread).
// The GUI thread never uses it (it goes through StickerDatabaseHost's futures).
//
// IKeyProvider::find() has no error channel. A lookup that failed (stickerdb.key_unavailable,
// stickerdb.busy, stickerdb.unavailable, crypto.auth_failed, ...) returns nullopt there and is
// kept in lastError() until the next lookup; callers that need to tell "not saved" from "the
// database failed" use lookup() instead, which returns the error.
//
// Threading: as IKeyProvider (not thread-safe; calls are never concurrent). The database must
// outlive the provider.

#include "hwio/core/error.h"
#include "hwio/core/result.h"
#include "hwio/crypto/secret_key.h"
#include "hwio/sticker/key_provider.h"

#include <cstdint>
#include <optional>

namespace hwio::stickerdb {

class StickerDatabase;

class DatabaseKeyProvider final : public sticker::IKeyProvider {
public:
    explicit DatabaseKeyProvider(StickerDatabase& database) : m_database(&database) {}

    // The keys of `serial` (nullopt: not saved). Errors: those of StickerDatabase::findKeys.
    [[nodiscard]] Result<std::optional<sticker::DeviceKeys>> lookup(std::uint32_t serial);
    // The error of the last find() / lookup(), nullopt when it succeeded.
    [[nodiscard]] const std::optional<Error>& lastError() const noexcept { return m_lastError; }

    [[nodiscard]] std::optional<sticker::DeviceKeys> find(std::uint32_t serial) override;
    [[nodiscard]] Status stageNewSecret(std::uint32_t serial,
                                        const crypto::SecretKey& next) override;
    [[nodiscard]] Status commitNewSecret(std::uint32_t serial) override;
    [[nodiscard]] Status rollbackNewSecret(std::uint32_t serial) override;

private:
    StickerDatabase* m_database; // not owned; outlives the provider
    std::optional<Error> m_lastError;
};

} // namespace hwio::stickerdb
