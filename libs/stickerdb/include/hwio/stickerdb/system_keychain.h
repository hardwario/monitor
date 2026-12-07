#pragma once

// The OS keychain for the master key of the database of saved STICKERs (plan 0068, ADR-0464):
// QtKeychain 0.18.0 (Windows Credential Manager, macOS Keychain, Linux Secret Service / KWallet).
// Target hwio_stickerdb_keychain; only the apps link it, and of the tests only
// hwio_stickerdb_app_tests, which checks that it refuses (D18).
//
// Each call runs one QtKeychain job on the calling thread (the database thread) with a local
// QEventLoop (as the BLE thread, ADR-0141) and a keychainTimeout (a system prompt may be
// showing). QtKeychain queues its jobs through one process-wide object that belongs to the thread
// of the first job (keychain.cpp, JobExecutor), so the adapter serves one thread per process:
// calls from any other thread fail (KeychainFailure::Other) instead of waiting for ever.

#include "hwio/core/result.h"
#include "hwio/stickerdb/keychain.h"

#include <chrono>
#include <memory>

namespace hwio::stickerdb {

inline constexpr std::chrono::seconds keychainTimeout{30};

// The adapter. Error: internal.unexpected when QStandardPaths' test mode is on (every test main
// of this project sets it): tests never reach the OS keychain.
[[nodiscard]] Result<std::unique_ptr<IKeychain>> createSystemKeychain();

} // namespace hwio::stickerdb
