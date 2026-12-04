#pragma once

// IKeyProvider - where the STICKER keys come from (plan 0068 step A1; ADR-0463 keeps ADR-0344's
// ordering rule). Implemented by the key CSV (KeyStore, the GUI's StickerKeyFile) and, from phase
// B of plan 0068 on, by the database of saved STICKERs.
//
// Threading: implementations are not thread-safe. Calls are never concurrent: they happen on the
// thread that owns the provider (the GUI thread, the MCP tool's thread), or on a reader worker
// while that owner thread blocks waiting for it (the CLI's key change). A worker otherwise gets
// cloned DeviceKeys, never the provider.
//
// Key changes (set_secret_key, vendor_reset): stageNewSecret() makes the new secret durable, with
// the old one kept as the previous key, *before* the command is sent; commitNewSecret() once the
// device answers with the new key; rollbackNewSecret() when the device still answers with the
// previous one (the command was not carried out). A crash between stage and commit leaves both
// keys, so access is never lost.

#include "hwio/core/result.h"
#include "hwio/crypto/secret_key.h"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace hwio::sticker {

struct DeviceKeys {
    std::uint32_t serial = 0;
    std::string name; // empty when the cell is blank
    std::optional<crypto::SecretKey> secretKey;
    std::optional<crypto::SecretKey> vendorKey;
    // Set while a key change is staged and not yet confirmed by the device (ADR-0344).
    std::optional<crypto::SecretKey> previousSecretKey;
    // Normalised as the Manager does: ';' and control characters removed, trimmed, at most 32
    // characters, de-duplicated case-insensitively (first spelling wins), sorted
    // case-insensitively.
    std::vector<std::string> tags;
};

class IKeyProvider {
public:
    virtual ~IKeyProvider() = default;

    // The keys of `serial` (clones), nullopt when the provider has none for it. Not const: a
    // provider may load its source again first (the GUI's key file when it changed on disk).
    [[nodiscard]] virtual std::optional<DeviceKeys> find(std::uint32_t serial) = 0;
    // Before a set_secret_key / vendor_reset command: the current secret key of `serial` becomes
    // the previous key and `next` the secret key, durably. Errors: sticker.unknown_device (no
    // entry for `serial`), usage.invalid_argument (a key change of this device is already staged),
    // sticker.keys_write_failed (nothing was changed), and the provider's read errors.
    [[nodiscard]] virtual Status stageNewSecret(std::uint32_t serial,
                                                const crypto::SecretKey& next) = 0;
    // The device answered with the new key: the previous key is forgotten. Nothing happens when
    // no change is staged. Errors as stageNewSecret.
    [[nodiscard]] virtual Status commitNewSecret(std::uint32_t serial) = 0;
    // The device still answers with the previous key: it becomes the secret key again. Nothing
    // happens when no change is staged. Errors as stageNewSecret.
    [[nodiscard]] virtual Status rollbackNewSecret(std::uint32_t serial) = 0;

protected:
    // Implementations may be movable (KeyStore); the interface is never copied or moved itself.
    IKeyProvider() = default;
    IKeyProvider(const IKeyProvider&) = default;
    IKeyProvider& operator=(const IKeyProvider&) = default;
    IKeyProvider(IKeyProvider&&) = default;
    IKeyProvider& operator=(IKeyProvider&&) = default;
};

} // namespace hwio::sticker
