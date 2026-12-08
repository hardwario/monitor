#include "format_util.h"

#include "hwio/core/error.h"
#include "hwio/core/result.h"
#include "hwio/sticker/proto/wire.h"

#include <QByteArray>
#include <QCoreApplication>
#include <QFile>
#include <QFileDevice>
#include <QFileInfo>
#include <QIODevice>
#include <QSaveFile>
#include <QString>
#include <QStringLiteral>
#include <QtTypes>

#include <cctype>
#include <cstddef>
#include <expected>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>

namespace hwio::sticker::formats::detail {

namespace {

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

std::string pathDetail(const std::filesystem::path& path, const QString& why) {
    return (toQString(path) + QStringLiteral(": ") + why).toStdString();
}

} // namespace

Error invalidArgument(const QString& message, std::string detail) {
    Error error = makeError(ErrorCode::UsageInvalidArgument, std::move(detail));
    error.message = message.toStdString();
    return error;
}

QString toQString(const std::filesystem::path& path) {
    return QString::fromStdU16String(path.u16string());
}

std::filesystem::path fromQString(const QString& path) { return {path.toStdU16String()}; }

Result<std::string> readBoundedFile(const std::filesystem::path& path, std::size_t maxBytes) {
    const QString name = toQString(path);
    const QFileInfo info(name);
    if (!info.exists()) {
        return std::unexpected(makeError(ErrorCode::IoFileNotFound, name.toStdString()));
    }
    if (std::cmp_greater(info.size(), maxBytes)) {
        return std::unexpected(invalidArgument(
            QCoreApplication::translate("hwio::sticker", "The file is larger than %1 KiB.")
                .arg(maxBytes / 1024),
            name.toStdString()));
    }
    QFile file(name);
    if (!file.open(QIODevice::ReadOnly)) {
        return std::unexpected(
            makeError(ErrorCode::IoReadFailed, pathDetail(path, file.errorString())));
    }
    // One byte more than allowed: a file that grew since the size check is still refused.
    const QByteArray data = file.read(static_cast<qint64>(maxBytes) + 1);
    if (file.error() != QFileDevice::NoError) {
        return std::unexpected(
            makeError(ErrorCode::IoReadFailed, pathDetail(path, file.errorString())));
    }
    if (std::cmp_greater(data.size(), maxBytes)) {
        return std::unexpected(invalidArgument(
            QCoreApplication::translate("hwio::sticker", "The file is larger than %1 KiB.")
                .arg(maxBytes / 1024),
            name.toStdString()));
    }
    return data.toStdString();
}

Status writeFileAtomically(const std::filesystem::path& path, std::string_view data) {
    QSaveFile file(toQString(path));
    file.setDirectWriteFallback(false);
    if (!file.open(QIODevice::WriteOnly)) {
        return std::unexpected(
            makeError(ErrorCode::IoWriteFailed, pathDetail(path, file.errorString())));
    }
    if (file.write(data.data(), static_cast<qint64>(data.size())) !=
            static_cast<qint64>(data.size()) ||
        !file.commit()) {
        const QString why = file.errorString();
        file.cancelWriting();
        return std::unexpected(makeError(ErrorCode::IoWriteFailed, pathDetail(path, why)));
    }
    return {};
}

std::string toHexUpper(std::span<const std::byte> bytes) {
    constexpr std::string_view digits = "0123456789ABCDEF";
    std::string text;
    text.reserve(bytes.size() * 2);
    for (const std::byte b : bytes) {
        const auto v = std::to_integer<unsigned>(b);
        text += digits[v >> 4U];
        text += digits[v & 0xFU];
    }
    return text;
}

std::optional<proto::Bytes> fromHex(std::string_view text) {
    proto::Bytes out;
    int high = -1;
    for (const char c : text) {
        if (c == ' ' || c == ':' || c == '-') {
            continue;
        }
        const int digit = hexValue(c);
        if (digit < 0) {
            return std::nullopt;
        }
        if (high < 0) {
            high = digit;
        } else {
            out.push_back(static_cast<std::byte>((high << 4) | digit));
            high = -1;
        }
    }
    if (high >= 0) {
        return std::nullopt;
    }
    return out;
}

std::string toBase64(std::span<const std::byte> bytes) {
    QByteArray raw;
    raw.reserve(static_cast<qsizetype>(bytes.size()));
    for (const std::byte b : bytes) {
        raw.append(static_cast<char>(b));
    }
    return raw.toBase64().toStdString();
}

std::optional<proto::Bytes> fromBase64(std::string_view text) {
    QByteArray input(text.data(), static_cast<qsizetype>(text.size()));
    input = input.trimmed();
    const bool urlSafe = input.contains('-') || input.contains('_');
    const auto decoded = QByteArray::fromBase64Encoding(
        input, (urlSafe ? QByteArray::Base64UrlEncoding : QByteArray::Base64Encoding) |
                   QByteArray::AbortOnBase64DecodingErrors);
    if (!decoded) {
        return std::nullopt;
    }
    proto::Bytes out;
    out.reserve(static_cast<std::size_t>(decoded.decoded.size()));
    for (const char c : decoded.decoded) {
        out.push_back(static_cast<std::byte>(c));
    }
    return out;
}

std::string jsonName(std::string_view protoName) {
    std::string out;
    bool upper = false;
    for (const char c : protoName) {
        if (c == '_') {
            upper = true;
            continue;
        }
        out += upper ? static_cast<char>(std::toupper(static_cast<unsigned char>(c))) : c;
        upper = false;
    }
    return out;
}

void wipe(std::string& text) noexcept {
    // Volatile writes: not optimised away as a dead store.
    for (char& c : text) {
        *static_cast<volatile char*>(&c) = '\0';
    }
    text.clear();
}

} // namespace hwio::sticker::formats::detail
