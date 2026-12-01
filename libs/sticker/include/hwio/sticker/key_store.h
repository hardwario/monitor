#pragma once

// KeyStore - the STICKER key CSV (plan 0041 "Key CSV", ADR-0344).
//
// Format = the HARDWARIO Manager app's saved-STICKERs CSV (sticker_inventory_csv.dart): comma
// separated, RFC 4180 quoting, LF or CRLF, a case-insensitive header in any column order.
// `serial` (decimal uint32 > 0) is required; `name`, `secret_key`, `vendor_key`, `tags`
// (';'-separated) and Monitor's `previous_secret_key` are optional; any other column is kept as it
// is. Key cells hold 32 hex digits ("0x", spaces, ':' and '-' tolerated). A row with a bad or
// duplicate serial is skipped with a warning (the first row of a serial wins); a malformed key is
// dropped with a warning (the row still counts); an all-zero secret key is dropped with a warning
// (it is the firmware's unset default), an all-zero vendor key is kept. Bounded: at most
// maxFileSize bytes and maxRows data rows.
//
// Keys live only in SecretKey objects; the only place they become text again is the writer of
// this file. Warnings and errors never contain key text.
//
// Writing (stageNewSecret / commitNewSecret / rollbackNewSecret): the file is read again (so edits
// made since load() are kept), the one row is changed, FILE.bak is written as a copy of the
// current file, then the new content goes to a temporary file next to FILE that is flushed,
// fsynced and renamed over FILE atomically (QSaveFile without direct-write fallback). Row order,
// unknown columns, blank lines, the header spelling, a UTF-8 BOM and the line ending (LF or
// CRLF, from the first line break of the file) are kept; a cell is quoted only when it must be
// (as the Manager writes); valid key cells are written as 32 lowercase hex digits. When the file
// has no `previous_secret_key` (or `secret_key`) column, it is appended to the header.

#include "hwio/core/result.h"
#include "hwio/crypto/secret_key.h"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <span>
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

enum class KeyStoreWarningKind : std::uint8_t {
    InvalidSerial,
    DuplicateSerial,
    SecretKeyAllZero,
    SecretKeyMalformed,
    VendorKeyMalformed,
    PreviousSecretKeyMalformed,
};

struct KeyStoreWarning {
    std::size_t line = 0; // 1-based line of the file
    std::string reason;   // translated text, never containing key material
    KeyStoreWarningKind kind = KeyStoreWarningKind::InvalidSerial;
};

class KeyStore {
public:
    static constexpr std::size_t maxFileSize = std::size_t{16} * 1024 * 1024;
    static constexpr std::size_t maxRows = 100'000;

    KeyStore(KeyStore&&) noexcept;
    KeyStore& operator=(KeyStore&&) noexcept;
    KeyStore(const KeyStore&) = delete;
    KeyStore& operator=(const KeyStore&) = delete;
    ~KeyStore();

    // Errors: io.file_not_found, io.read_failed, sticker.keys_file_invalid (larger than
    // maxFileSize, more than maxRows rows, no `serial` column, an empty file, an unclosed quote;
    // the line and reason in the cause).
    [[nodiscard]] static Result<KeyStore> load(const std::filesystem::path& path);
    // Parses CSV text as load() does (path() is empty; the write methods fail).
    [[nodiscard]] static Result<KeyStore> parse(std::string_view text);

    // The keys of `serial` (clones), nullopt when the file has no valid row for it.
    [[nodiscard]] std::optional<DeviceKeys> find(std::uint32_t serial) const;
    [[nodiscard]] std::span<const KeyStoreWarning> warnings() const;
    // Number of valid device rows.
    [[nodiscard]] std::size_t size() const;
    [[nodiscard]] const std::filesystem::path& path() const;

    // Before a set_secret_key / vendor_reset command: the current secret key of `serial` moves to
    // previous_secret_key and `next` becomes secret_key, written to the file as described above.
    // Errors: sticker.unknown_device (no row for `serial`), usage.invalid_argument (a key change
    // of this device is already staged: commit or roll it back first), sticker.keys_write_failed
    // (the file or FILE.bak could not be written; the file is unchanged), and the errors of
    // load() when the file can no longer be read.
    [[nodiscard]] Status stageNewSecret(std::uint32_t serial, const crypto::SecretKey& next);
    // The device answered with the new key: clears previous_secret_key of that row (the column
    // stays). Nothing is written when no change is staged. Errors as stageNewSecret.
    [[nodiscard]] Status commitNewSecret(std::uint32_t serial);
    // The device still answers with the previous key (the command was not carried out):
    // previous_secret_key goes back to secret_key and is cleared. Nothing is written when no
    // change is staged. Errors as stageNewSecret.
    [[nodiscard]] Status rollbackNewSecret(std::uint32_t serial);

private:
    struct Data;
    explicit KeyStore(std::unique_ptr<Data> data);

    enum class Change : std::uint8_t { Stage, Commit, Rollback };
    [[nodiscard]] Status rewrite(std::uint32_t serial, Change change,
                                 const crypto::SecretKey* next);

    std::unique_ptr<Data> m_data;
};

} // namespace hwio::sticker
