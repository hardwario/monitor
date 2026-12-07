#include "fake/fake_keychain.h"

#include "hwio/crypto/aes256_key.h"
#include "hwio/stickerdb/keychain.h"

#include <cstddef>
#include <expected>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace hwio::stickerdb {

void FakeKeychainStore::setAvailable(bool available) {
    const std::scoped_lock lock(m_mutex);
    m_available = available;
}

void FakeKeychainStore::failReads(std::optional<KeychainFailure> failure) {
    const std::scoped_lock lock(m_mutex);
    m_readFailure = failure;
}

void FakeKeychainStore::failNextWrite(KeychainFailure failure) {
    const std::scoped_lock lock(m_mutex);
    m_nextWriteFailure = failure;
}

bool FakeKeychainStore::contains(std::string_view key) const {
    const std::scoped_lock lock(m_mutex);
    return m_entries.contains(key);
}

std::size_t FakeKeychainStore::size() const {
    const std::scoped_lock lock(m_mutex);
    return m_entries.size();
}

void FakeKeychainStore::erase(std::string_view key) {
    const std::scoped_lock lock(m_mutex);
    if (const auto it = m_entries.find(key); it != m_entries.end()) {
        m_entries.erase(it);
    }
}

void FakeKeychainStore::replaceWithRandom(std::string_view key) {
    const std::scoped_lock lock(m_mutex);
    m_entries.insert_or_assign(std::string(key), crypto::Aes256Key::random());
}

std::size_t FakeKeychainStore::reads() const {
    const std::scoped_lock lock(m_mutex);
    return m_reads;
}

std::size_t FakeKeychainStore::writes() const {
    const std::scoped_lock lock(m_mutex);
    return m_writes;
}

std::expected<crypto::Aes256Key, KeychainError> FakeKeychainStore::read(std::string_view key) {
    const std::scoped_lock lock(m_mutex);
    ++m_reads;
    if (!m_available) {
        return std::unexpected(
            KeychainError{.failure = KeychainFailure::NoBackend, .detail = "fake: unavailable"});
    }
    if (m_readFailure) {
        return std::unexpected(
            KeychainError{.failure = *m_readFailure, .detail = "fake: read failure"});
    }
    const auto it = m_entries.find(key);
    if (it == m_entries.end()) {
        return std::unexpected(
            KeychainError{.failure = KeychainFailure::NotFound, .detail = "fake: no entry"});
    }
    return it->second.clone();
}

std::expected<void, KeychainError> FakeKeychainStore::write(std::string_view key,
                                                            const crypto::Aes256Key& value) {
    const std::scoped_lock lock(m_mutex);
    ++m_writes;
    if (!m_available) {
        return std::unexpected(
            KeychainError{.failure = KeychainFailure::NoBackend, .detail = "fake: unavailable"});
    }
    if (m_nextWriteFailure) {
        const KeychainFailure failure = *m_nextWriteFailure;
        m_nextWriteFailure.reset();
        return std::unexpected(KeychainError{.failure = failure, .detail = "fake: write failure"});
    }
    m_entries.insert_or_assign(std::string(key), value.clone());
    return {};
}

std::expected<void, KeychainError> FakeKeychainStore::remove(std::string_view key) {
    const std::scoped_lock lock(m_mutex);
    if (!m_available) {
        return std::unexpected(
            KeychainError{.failure = KeychainFailure::NoBackend, .detail = "fake: unavailable"});
    }
    if (const auto it = m_entries.find(key); it != m_entries.end()) {
        m_entries.erase(it);
    }
    return {};
}

FakeKeychain::FakeKeychain(std::shared_ptr<FakeKeychainStore> store) : m_store(std::move(store)) {}

std::expected<crypto::Aes256Key, KeychainError> FakeKeychain::read(std::string_view key) {
    return m_store->read(key);
}

std::expected<void, KeychainError> FakeKeychain::write(std::string_view key,
                                                       const crypto::Aes256Key& value) {
    return m_store->write(key, value);
}

std::expected<void, KeychainError> FakeKeychain::remove(std::string_view key) {
    return m_store->remove(key);
}

} // namespace hwio::stickerdb
