#include "key_vault.h"

#include "hwio/core/error.h"
#include "hwio/core/owner_only.h"
#include "hwio/core/result.h"
#include "hwio/crypto/aes256_key.h"
#include "hwio/crypto/aes_gcm.h"
#include "hwio/crypto/secret_key.h"

#include <QByteArray>
#include <QFile>
#include <QIODevice>
#include <QSaveFile>
#include <QString>
#include <QtTypes>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <format>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace hwio::stickerdb {

namespace {

constexpr std::string_view checkBlock = "hwio-stickerdb-1"; // 16 bytes
constexpr std::string_view checkColumn = "key_check";
constexpr std::string_view keyFileHeader = "hwio-sticker-master-key 1\n";
constexpr std::size_t storedSize =
    crypto::gcmNonceSize + crypto::SecretKey::size + crypto::gcmTagSize;

void appendU16(std::vector<std::byte>& out, std::size_t value) {
    out.push_back(static_cast<std::byte>((value >> 8U) & 0xFFU));
    out.push_back(static_cast<std::byte>(value & 0xFFU));
}

void appendText(std::vector<std::byte>& out, std::string_view text) {
    appendU16(out, text.size());
    for (const char c : text) {
        out.push_back(static_cast<std::byte>(c));
    }
}

int hexValue(char c) {
    if (c >= '0' && c <= '9') {
        return c - '0';
    }
    if (c >= 'a' && c <= 'f') {
        return c - 'a' + 10;
    }
    if (c >= 'A' && c <= 'F') {
        return c - 'A' + 10;
    }
    return -1;
}

std::span<const std::byte> asBytes(std::string_view text) { return std::as_bytes(std::span(text)); }

} // namespace

std::vector<std::byte> keyAad(std::string_view databaseId, std::uint32_t serial,
                              std::string_view column) {
    std::vector<std::byte> out{std::byte{'H'}, std::byte{'W'}, std::byte{'S'}, std::byte{'K'},
                               std::byte{1}};
    appendText(out, databaseId);
    for (const unsigned shift : {24U, 16U, 8U, 0U}) {
        out.push_back(static_cast<std::byte>((serial >> shift) & 0xFFU));
    }
    appendText(out, column);
    return out;
}

Result<std::vector<std::byte>> sealKey(const crypto::Aes256Key& master, std::string_view databaseId,
                                       std::uint32_t serial, std::string_view column,
                                       const crypto::SecretKey& key) {
    const crypto::GcmNonce nonce = crypto::gcmRandomNonce();
    auto sealed =
        crypto::aesGcmSeal(master, nonce, keyAad(databaseId, serial, column), key.bytes());
    if (!sealed) {
        return std::unexpected(std::move(sealed).error());
    }
    std::vector<std::byte> stored(nonce.begin(), nonce.end());
    stored.insert(stored.end(), sealed->begin(), sealed->end());
    return stored;
}

Result<crypto::SecretKey> openKey(const crypto::Aes256Key& master, std::string_view databaseId,
                                  std::uint32_t serial, std::string_view column,
                                  const std::vector<std::byte>& stored) {
    if (stored.size() != storedSize) {
        return std::unexpected(
            makeError(ErrorCode::CryptoAuthFailed,
                      std::format("stored {} of {} has {} B", column, serial, stored.size())));
    }
    const std::span<const std::byte> all(stored);
    const auto nonce = all.first<crypto::gcmNonceSize>();
    auto opened = crypto::aesGcmOpen(master, nonce, keyAad(databaseId, serial, column),
                                     all.subspan(crypto::gcmNonceSize));
    if (!opened) {
        Error error = std::move(opened).error();
        error.detail = std::format("stored {} of {}: {}", column, serial, error.detail);
        return std::unexpected(std::move(error));
    }
    if (opened->size() != crypto::SecretKey::size) {
        std::ranges::fill(*opened, std::byte{0});
        return std::unexpected(makeError(ErrorCode::CryptoAuthFailed, "stored key size"));
    }
    crypto::SecretKey key =
        crypto::SecretKey::fromBytes(std::span<const std::byte, crypto::SecretKey::size>(*opened));
    std::ranges::fill(*opened, std::byte{0});
    return key;
}

Result<std::string> makeCheckValue(const crypto::Aes256Key& master, std::string_view databaseId) {
    const crypto::GcmNonce nonce = crypto::gcmRandomNonce();
    auto sealed =
        crypto::aesGcmSeal(master, nonce, keyAad(databaseId, 0, checkColumn), asBytes(checkBlock));
    if (!sealed) {
        return std::unexpected(std::move(sealed).error());
    }
    QByteArray raw;
    for (const std::byte b : nonce) {
        raw.append(static_cast<char>(b));
    }
    for (const std::byte b : *sealed) {
        raw.append(static_cast<char>(b));
    }
    return raw.toBase64().toStdString();
}

bool verifyCheckValue(const crypto::Aes256Key& master, std::string_view databaseId,
                      std::string_view checkValue) {
    const auto decoded = QByteArray::fromBase64Encoding(
        QByteArray(checkValue.data(), static_cast<qsizetype>(checkValue.size())),
        QByteArray::AbortOnBase64DecodingErrors);
    if (!decoded) {
        return false;
    }
    const QByteArray& raw = *decoded;
    if (static_cast<std::size_t>(raw.size()) !=
        crypto::gcmNonceSize + checkBlock.size() + crypto::gcmTagSize) {
        return false;
    }
    std::vector<std::byte> bytes;
    bytes.reserve(static_cast<std::size_t>(raw.size()));
    for (const char c : raw) {
        bytes.push_back(static_cast<std::byte>(c));
    }
    const std::span<const std::byte> all(bytes);
    auto opened =
        crypto::aesGcmOpen(master, all.first<crypto::gcmNonceSize>(),
                           keyAad(databaseId, 0, checkColumn), all.subspan(crypto::gcmNonceSize));
    return opened && std::ranges::equal(*opened, asBytes(checkBlock));
}

Result<crypto::Aes256Key> readKeyFile(const std::string& path) {
    QFile file(QString::fromStdString(path));
    if (!file.exists()) {
        return std::unexpected(makeError(ErrorCode::IoFileNotFound, "master.key"));
    }
    if (!file.open(QIODevice::ReadOnly)) {
        return std::unexpected(
            makeError(ErrorCode::IoReadFailed, "master.key: " + file.errorString().toStdString()));
    }
    // Bounded: the header, 64 digits and a line break.
    QByteArray text = file.read(static_cast<qsizetype>(keyFileHeader.size()) + 66);
    const auto invalid = [&text]() {
        text.fill('\0');
        return std::unexpected(makeError(ErrorCode::IoReadFailed, "master.key: not a key file"));
    };
    if (!text.startsWith(
            QByteArray(keyFileHeader.data(), static_cast<qsizetype>(keyFileHeader.size())))) {
        return invalid();
    }
    const QByteArray digits = text.mid(static_cast<qsizetype>(keyFileHeader.size())).trimmed();
    if (static_cast<std::size_t>(digits.size()) != 2 * crypto::Aes256Key::size) {
        return invalid();
    }
    std::array<std::byte, crypto::Aes256Key::size> bytes{};
    for (std::size_t i = 0; i < bytes.size(); ++i) {
        const qsizetype at = static_cast<qsizetype>(i) * 2;
        const int high = hexValue(digits.at(at));
        const int low = hexValue(digits.at(at + 1));
        if (high < 0 || low < 0) {
            std::ranges::fill(bytes, std::byte{0});
            return invalid();
        }
        bytes.at(i) = static_cast<std::byte>((high << 4) | low);
    }
    crypto::Aes256Key key = crypto::Aes256Key::fromBytes(bytes);
    std::ranges::fill(bytes, std::byte{0});
    text.fill('\0');
    if (key.isZero()) {
        return invalid();
    }
    return key;
}

Status writeKeyFile(const std::string& path, const crypto::Aes256Key& key) {
    const QString name = QString::fromStdString(path);
    if (QFile::exists(name)) {
        return std::unexpected(makeError(ErrorCode::IoFileExists, "master.key"));
    }
    QSaveFile file(name);
    file.setDirectWriteFallback(false);
    if (!file.open(QIODevice::WriteOnly)) {
        return std::unexpected(
            makeError(ErrorCode::IoWriteFailed, "master.key: " + file.errorString().toStdString()));
    }
    restrictToOwner(file);
    constexpr std::string_view digits = "0123456789abcdef";
    QByteArray text(keyFileHeader.data(), static_cast<qsizetype>(keyFileHeader.size()));
    for (const std::byte b : key.bytes()) {
        const auto v = std::to_integer<unsigned>(b);
        text.append(digits[v >> 4U]);
        text.append(digits[v & 0xFU]);
    }
    text.append('\n');
    const bool written = file.write(text) == text.size();
    text.fill('\0');
    if (!written || !file.commit()) {
        return std::unexpected(
            makeError(ErrorCode::IoWriteFailed, "master.key: " + file.errorString().toStdString()));
    }
    return {};
}

} // namespace hwio::stickerdb
