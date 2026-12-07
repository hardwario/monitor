#pragma once

// IKeychain - access to the one OS keychain entry that holds the master key of a database of saved
// STICKERs (plan 0068, ADR-0464). Implementations: QtKeychainAdapter (system_keychain.h, the
// product; never constructed in tests) and FakeKeychain (fake_keychain.h, tests and test-override
// builds). Every call is synchronous for its caller; StickerDatabase calls it only on its own
// database thread.
//
// Entry: service "com.hardwario.monitor" (fixed in the adapter), key "sticker-db/<database id>".

#include "hwio/crypto/aes256_key.h"

#include <cstdint>
#include <expected>
#include <string>
#include <string_view>

namespace hwio::stickerdb {

inline constexpr std::string_view keychainService = "com.hardwario.monitor";

enum class KeychainFailure : std::uint8_t {
    NotFound,     // no such entry
    NoBackend,    // no keychain on this system or session (headless, SSH, no Secret Service)
    AccessDenied, // the user or the system refused
    Timeout,      // no answer within the adapter's timeout (a prompt may be showing)
    Other,        // anything else (detail says what)
};

struct KeychainError {
    KeychainFailure failure = KeychainFailure::Other;
    std::string detail; // technical, English, never containing key material
};

class IKeychain {
public:
    IKeychain() = default;
    virtual ~IKeychain() = default;
    IKeychain(const IKeychain&) = delete;
    IKeychain& operator=(const IKeychain&) = delete;
    IKeychain(IKeychain&&) = delete;
    IKeychain& operator=(IKeychain&&) = delete;

    // The 32-byte value of `key`. An entry of another size is Other.
    [[nodiscard]] virtual std::expected<crypto::Aes256Key, KeychainError>
    read(std::string_view key) = 0;
    // Creates or replaces the entry.
    [[nodiscard]] virtual std::expected<void, KeychainError>
    write(std::string_view key, const crypto::Aes256Key& value) = 0;
    // Removing a missing entry is success.
    [[nodiscard]] virtual std::expected<void, KeychainError> remove(std::string_view key) = 0;
};

[[nodiscard]] std::string_view keychainFailureName(KeychainFailure failure) noexcept;

} // namespace hwio::stickerdb
