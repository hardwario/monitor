#include "hwio/crypto/crypto_library.h"

#include "crypto_abi.h"
#include "hwio/core/error.h"
#include "hwio/core/log.h"
#include "hwio/core/result.h"

#include <QFunctionPointer>
#include <QLibrary>
#include <QLoggingCategory>
#include <QString>
#include <QtEnvironmentVariables>
#include <QtLogging>

#include <cstdint>
#include <expected>
#include <filesystem>
#include <format>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#if defined(_WIN32) || defined(__APPLE__)
#include <QCoreApplication>
#endif

namespace hwio::crypto {

namespace {

namespace fs = std::filesystem;

constexpr std::uint64_t minimumVersion = 0x30000000; // OpenSSL 3.0.0

template <class Fn>
void resolveInto(QLibrary& library, const char* name, Fn& target,
                 std::vector<std::string>& missing) {
    const QFunctionPointer symbol = library.resolve(name);
    if (symbol == nullptr) {
        missing.emplace_back(name);
        return;
    }
    // Vendor adapter (ADR-0342, ADR-0028): the symbol has the type declared in crypto_abi.h.
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast)
    target = reinterpret_cast<Fn>(symbol);
}

#if defined(_WIN32) || defined(__APPLE__)
// The bundled libcrypto is searched next to the executable (Linux uses the system one).
fs::path applicationDir() {
    if (QCoreApplication::instance() == nullptr) {
        return {};
    }
    return {QCoreApplication::applicationDirPath().toStdU16String()};
}
#endif

} // namespace

struct CryptoLibrary::Impl {
    fs::path path;
    QLibrary library;
    abi::Functions fn;
    std::uint64_t version = 0;
};

CryptoLibrary::CryptoLibrary(std::unique_ptr<Impl> impl) : m_impl(std::move(impl)) {}

// The QLibrary stays loaded until process exit.
CryptoLibrary::~CryptoLibrary() = default;

const fs::path& CryptoLibrary::path() const noexcept { return m_impl->path; }

std::uint64_t CryptoLibrary::versionNumber() const noexcept { return m_impl->version; }

std::string CryptoLibrary::versionText() const {
    // 0xMNN00PP0: major, minor, patch (OpenSSL 3 numbering).
    const std::uint64_t v = m_impl->version;
    return std::format("{}.{}.{}", (v >> 28U) & 0xFU, (v >> 20U) & 0xFFU, (v >> 4U) & 0xFFU);
}

const abi::Functions& CryptoLibrary::functions() const noexcept { return m_impl->fn; }

std::vector<fs::path> CryptoLibrary::candidatePaths() {
    std::vector<fs::path> paths;
#ifdef HWIO_TEST_OVERRIDES
    const QString overridePath = qEnvironmentVariable("HWIO_CRYPTO_LIBRARY");
    if (!overridePath.isEmpty()) {
        paths.emplace_back(overridePath.toStdU16String());
        return paths;
    }
#endif
#ifdef _WIN32
    const fs::path appDir = applicationDir();
    if (!appDir.empty()) {
        paths.push_back(appDir / "libcrypto-3-x64.dll");
    }
    paths.emplace_back("libcrypto-3-x64.dll");
#elifdef __APPLE__
    const fs::path appDir = applicationDir();
    if (!appDir.empty()) {
        paths.push_back(appDir / "../Frameworks/libcrypto.3.dylib");
        paths.push_back(appDir / "libcrypto.3.dylib");
    }
#else
    paths.emplace_back("libcrypto.so.3");
#endif
    return paths;
}

Result<std::unique_ptr<CryptoLibrary>> CryptoLibrary::load(const fs::path& path) {
    auto impl = std::make_unique<Impl>();
    impl->path = path;
    impl->library.setFileName(QString::fromStdU16String(path.u16string()));
    if (!impl->library.load()) {
        return std::unexpected(makeError(ErrorCode::DependencyCryptoNotFound,
                                         std::format("cannot load {}: {}", path.string(),
                                                     impl->library.errorString().toStdString())));
    }
    std::vector<std::string> missing;
    abi::Functions& fn = impl->fn;
    resolveInto(impl->library, "OpenSSL_version_num", fn.versionNum, missing);
    resolveInto(impl->library, "EVP_CIPHER_CTX_new", fn.ctxNew, missing);
    resolveInto(impl->library, "EVP_CIPHER_CTX_free", fn.ctxFree, missing);
    resolveInto(impl->library, "EVP_aes_128_ccm", fn.aes128Ccm, missing);
    resolveInto(impl->library, "EVP_EncryptInit_ex", fn.encryptInitEx, missing);
    resolveInto(impl->library, "EVP_DecryptInit_ex", fn.decryptInitEx, missing);
    resolveInto(impl->library, "EVP_CIPHER_CTX_ctrl", fn.ctxCtrl, missing);
    resolveInto(impl->library, "EVP_EncryptUpdate", fn.encryptUpdate, missing);
    resolveInto(impl->library, "EVP_DecryptUpdate", fn.decryptUpdate, missing);
    resolveInto(impl->library, "EVP_EncryptFinal_ex", fn.encryptFinalEx, missing);
    resolveInto(impl->library, "EVP_aes_256_gcm", fn.aes256Gcm, missing);
    resolveInto(impl->library, "EVP_DecryptFinal_ex", fn.decryptFinalEx, missing);
    if (!missing.empty()) {
        std::string names;
        for (const std::string& name : missing) {
            names += names.empty() ? name : ", " + name;
        }
        return std::unexpected(makeError(ErrorCode::DependencyCryptoNotFound,
                                         std::format("{} lacks {}", path.string(), names)));
    }
    impl->version = static_cast<std::uint64_t>(fn.versionNum());
    if (impl->version < minimumVersion) {
        return std::unexpected(
            makeError(ErrorCode::DependencyCryptoNotFound,
                      std::format("{} is OpenSSL 0x{:08X}; 3.0 or newer is needed", path.string(),
                                  impl->version)));
    }
    return std::make_unique<CryptoLibrary>(std::move(impl));
}

Result<const CryptoLibrary*> CryptoLibrary::instance() {
    // Loaded once (thread-safe static initialisation); the result of the first attempt is kept.
    static const Result<std::unique_ptr<CryptoLibrary>> loaded =
        []() -> Result<std::unique_ptr<CryptoLibrary>> {
        std::string tried;
        for (const fs::path& path : candidatePaths()) {
            auto library = load(path);
            if (library) {
                qCDebug(log::lcSticker).noquote()
                    << "libcrypto" << QString::fromStdString((*library)->versionText())
                    << "loaded from" << QString::fromStdU16String(path.u16string());
                return library;
            }
            tried += (tried.empty() ? "" : "; ") + library.error().detail;
        }
        return std::unexpected(makeError(ErrorCode::DependencyCryptoNotFound, tried));
    }();
    if (!loaded) {
        Error error = makeError(ErrorCode::DependencyCryptoNotFound, loaded.error().detail);
        return std::unexpected(std::move(error));
    }
    return loaded->get();
}

} // namespace hwio::crypto
