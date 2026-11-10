#pragma once

// Internal helpers of KeyStore and formats/ (plan 0041 steps 7-8): error construction, bounded
// file reads, atomic writes, hex / base64 and proto3 JSON names. Not a public header.

#include "hwio/core/error.h"
#include "hwio/core/result.h"
#include "hwio/sticker/proto/wire.h"

#include <QString>

#include <cstddef>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace hwio::sticker::formats::detail {

// usage.invalid_argument with `message` (already translated) as the message.
[[nodiscard]] Error invalidArgument(const QString& message, std::string detail = {});

// The whole file as bytes, refusing more than `maxBytes`. Errors: io.file_not_found,
// io.read_failed, usage.invalid_argument (too large; the limit in the message).
[[nodiscard]] Result<std::string> readBoundedFile(const std::filesystem::path& path,
                                                  std::size_t maxBytes);

// Writes `data` through QSaveFile: a temporary file next to `path`, flushed and fsynced, then
// renamed over `path` atomically (no direct-write fallback). Error: io.write_failed.
[[nodiscard]] Status writeFileAtomically(const std::filesystem::path& path, std::string_view data);

[[nodiscard]] QString toQString(const std::filesystem::path& path);
[[nodiscard]] std::filesystem::path fromQString(const QString& path);

// "0080E115" (upper case, no separators: the Manager's hexEncode(upper: true)).
[[nodiscard]] std::string toHexUpper(std::span<const std::byte> bytes);
// Hex digits with optional spaces, ':' and '-' between them; nullopt for anything else or an odd
// count of digits.
[[nodiscard]] std::optional<proto::Bytes> fromHex(std::string_view text);

// Standard base64 with padding (proto3 JSON bytes, Manager base64Encode).
[[nodiscard]] std::string toBase64(std::span<const std::byte> bytes);
// Standard or URL-safe base64, padding optional (proto3 JSON accepts both). nullopt when invalid.
[[nodiscard]] std::optional<proto::Bytes> fromBase64(std::string_view text);

// The proto3 JSON (lowerCamelCase) name of a proto field: "sub_band" -> "subBand",
// "alarm_0" -> "alarm0", "sensor1_rom" -> "sensor1Rom" (protoc ToJsonName).
[[nodiscard]] std::string jsonName(std::string_view protoName);

// Overwrites the characters (best effort for text that held key material).
void wipe(std::string& text) noexcept;

} // namespace hwio::sticker::formats::detail
