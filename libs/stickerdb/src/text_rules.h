#pragma once

// Text rules of libs/stickerdb: tags normalised as the Manager does (and as sticker::KeyStore
// reads them: ';' and control characters removed, trimmed, at most maxTagLength characters,
// de-duplicated case-insensitively with the first spelling kept, sorted case-insensitively),
// names, result ids, and the union of two tag lists.

#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace hwio::stickerdb::text {

[[nodiscard]] std::vector<std::string> normalizeTags(std::span<const std::string> tags);
// Normalised union of `saved` and `added` (the saved spelling wins).
[[nodiscard]] std::vector<std::string> uniteTags(std::span<const std::string> saved,
                                                 std::span<const std::string> added);
// The tag list joined with ';' (the CSV cell).
[[nodiscard]] std::string joinTags(std::span<const std::string> tags);

// Trimmed name; nullopt when it is longer than maxNameLength bytes or holds a control character.
[[nodiscard]] std::optional<std::string> normalizeName(std::string_view name);

// [a-z0-9._-]{1,maxResultIdLength}.
[[nodiscard]] bool isValidResultId(std::string_view id) noexcept;

} // namespace hwio::stickerdb::text
