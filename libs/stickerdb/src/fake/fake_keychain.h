#pragma once

// FakeKeychain - an in-memory IKeychain for tests and builds with HWIO_TEST_OVERRIDES (plan 0068
// D18, ADR-0468): never touches the OS keychain. Several FakeKeychain objects can share one
// FakeKeychainStore, which plays the role of the user's keychain for several databases or
// "processes". Thread-safe: the database threads call it while a test inspects it.

#include "hwio/crypto/aes256_key.h"
#include "hwio/stickerdb/keychain.h"

#include <cstddef>
#include <expected>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>

namespace hwio::stickerdb {

class FakeKeychainStore {
public:
    // false: every call fails with KeychainFailure::NoBackend (no keychain on this system).
    void setAvailable(bool available);
    // Every read fails with `failure` (nullopt: reads work again).
    void failReads(std::optional<KeychainFailure> failure);
    // The next write fails with `failure`.
    void failNextWrite(KeychainFailure failure);

    [[nodiscard]] bool contains(std::string_view key) const;
    [[nodiscard]] std::size_t size() const;
    void erase(std::string_view key);
    // Replaces the value of `key` with another random key (a wrong entry).
    void replaceWithRandom(std::string_view key);
    [[nodiscard]] std::size_t reads() const;
    [[nodiscard]] std::size_t writes() const;

    [[nodiscard]] std::expected<crypto::Aes256Key, KeychainError> read(std::string_view key);
    [[nodiscard]] std::expected<void, KeychainError> write(std::string_view key,
                                                           const crypto::Aes256Key& value);
    [[nodiscard]] std::expected<void, KeychainError> remove(std::string_view key);

private:
    mutable std::mutex m_mutex;
    std::map<std::string, crypto::Aes256Key, std::less<>> m_entries; // guarded by m_mutex
    bool m_available = true;                                         // guarded by m_mutex
    std::optional<KeychainFailure> m_readFailure;                    // guarded by m_mutex
    std::optional<KeychainFailure> m_nextWriteFailure;               // guarded by m_mutex
    std::size_t m_reads = 0;                                         // guarded by m_mutex
    std::size_t m_writes = 0;                                        // guarded by m_mutex
};

class FakeKeychain final : public IKeychain {
public:
    explicit FakeKeychain(std::shared_ptr<FakeKeychainStore> store);

    [[nodiscard]] std::expected<crypto::Aes256Key, KeychainError>
    read(std::string_view key) override;
    [[nodiscard]] std::expected<void, KeychainError> write(std::string_view key,
                                                           const crypto::Aes256Key& value) override;
    [[nodiscard]] std::expected<void, KeychainError> remove(std::string_view key) override;

private:
    std::shared_ptr<FakeKeychainStore> m_store;
};

} // namespace hwio::stickerdb
