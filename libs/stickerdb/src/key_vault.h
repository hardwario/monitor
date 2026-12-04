#pragma once

// KeyVault - the master key of one database and the encryption of the stored keys (plan 0068,
// ADR-0464). Database thread only.
//
// A stored key is nonce(12) ‖ AES-256-GCM(key bytes) ‖ tag(16). The associated data binds it to
// its place (D21): "HWSK" ‖ version 1 ‖ u16 length ‖ database id (UTF-8) ‖ u32 serial ‖ u16 length
// ‖ column name, integers big-endian, so a value moved to another row, column or database does not
// open. The check value in meta.key_check is the same encryption of the fixed block
// "hwio-stickerdb-1" at serial 0, column "key_check".

#include "hwio/core/result.h"
#include "hwio/crypto/aes256_key.h"
#include "hwio/crypto/secret_key.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace hwio::stickerdb {

[[nodiscard]] std::vector<std::byte> keyAad(std::string_view databaseId, std::uint32_t serial,
                                            std::string_view column);

// Encrypts / decrypts with an explicit master key (re-encryption, check values).
[[nodiscard]] Result<std::vector<std::byte>> sealKey(const crypto::Aes256Key& master,
                                                     std::string_view databaseId,
                                                     std::uint32_t serial, std::string_view column,
                                                     const crypto::SecretKey& key);
// Errors: crypto.auth_failed (wrong master key, wrong place, damaged), internal.unexpected.
[[nodiscard]] Result<crypto::SecretKey> openKey(const crypto::Aes256Key& master,
                                                std::string_view databaseId, std::uint32_t serial,
                                                std::string_view column,
                                                const std::vector<std::byte>& stored);

[[nodiscard]] Result<std::string> makeCheckValue(const crypto::Aes256Key& master,
                                                 std::string_view databaseId);
[[nodiscard]] bool verifyCheckValue(const crypto::Aes256Key& master, std::string_view databaseId,
                                    std::string_view checkValue);

// The master key file `<directory>/master.key`: "hwio-sticker-master-key 1\n" and 64 hex digits.
// Errors of read: io.file_not_found, io.read_failed (not this format). write never replaces an
// existing file (io.file_exists) and makes it owner-only (hwio::restrictToOwner).
[[nodiscard]] Result<crypto::Aes256Key> readKeyFile(const std::string& path);
[[nodiscard]] Status writeKeyFile(const std::string& path, const crypto::Aes256Key& key);

} // namespace hwio::stickerdb
