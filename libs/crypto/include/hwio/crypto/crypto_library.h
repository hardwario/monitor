#pragma once

// CryptoLibrary - the only code that calls OpenSSL (ADR-0342): libcrypto 3 loaded once per process
// at runtime with our own declarations of the EVP functions used (src/crypto_abi.h). Lookup:
// Linux libcrypto.so.3 (system), Windows libcrypto-3-x64.dll and macOS libcrypto.3.dylib next to
// the executable (shipped, ../Frameworks on macOS), then the system search path. In builds with
// HWIO_TEST_OVERRIDES $HWIO_CRYPTO_LIBRARY replaces the lookup. Minimum version 3.0
// (OpenSSL_version_num).
//
// Thread safety: instance() is thread-safe (function-local static); the EVP functions used are
// thread-safe in OpenSSL 3 for separate EVP_CIPHER_CTX objects.

#include "hwio/core/result.h"

#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace hwio::crypto {

namespace abi {
struct Functions;
} // namespace abi

class CryptoLibrary {
public:
    // The process-wide library. Errors: dependency.crypto_not_found (the tried paths and the
    // reason in `detail`); the result of the first call is kept.
    [[nodiscard]] static Result<const CryptoLibrary*> instance();

    // Candidate paths for this OS, in order (exposed for the doctor and tests).
    [[nodiscard]] static std::vector<std::filesystem::path> candidatePaths();

    // Loads a library from `path` (tests). Errors as instance().
    [[nodiscard]] static Result<std::unique_ptr<CryptoLibrary>>
    load(const std::filesystem::path& path);

    ~CryptoLibrary();
    CryptoLibrary(const CryptoLibrary&) = delete;
    CryptoLibrary& operator=(const CryptoLibrary&) = delete;
    CryptoLibrary(CryptoLibrary&&) = delete;
    CryptoLibrary& operator=(CryptoLibrary&&) = delete;

    [[nodiscard]] const std::filesystem::path& path() const noexcept;
    // OpenSSL_version_num(), e.g. 0x30000020.
    [[nodiscard]] std::uint64_t versionNumber() const noexcept;
    // "3.0.13".
    [[nodiscard]] std::string versionText() const;
    [[nodiscard]] const abi::Functions& functions() const noexcept;

    struct Impl;
    explicit CryptoLibrary(std::unique_ptr<Impl> impl);

private:
    std::unique_ptr<Impl> m_impl;
};

} // namespace hwio::crypto
