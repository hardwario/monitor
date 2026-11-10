#pragma once

// Reading the HARDWARIO Manager app's saved-STICKERs JSON export (sticker_batch_transfer.dart,
// parseSavedStickersJson; plan 0041 step 8, ADR-0350): [{"serial", "name"?, "secret_key"?,
// "vendor_key"?}] or {"stickers": [...]}; the QR field names "sn", "n", "sk", "vk" are accepted
// too. Read-only: Monitor writes keys only to the key CSV (ADR-0344), so there is no writer.
// A malformed key is dropped with a warning (the entry still counts), an all-zero secret key is
// dropped, an entry without a serial or with a duplicate serial is skipped with a warning.

#include "hwio/core/result.h"
#include "hwio/sticker/key_store.h"

#include <cstddef>
#include <string_view>
#include <vector>

namespace hwio::sticker::formats {

inline constexpr std::size_t maxSavedStickers = KeyStore::maxRows;

struct SavedStickers {
    std::vector<DeviceKeys> stickers;
    std::vector<KeyStoreWarning> warnings; // `line` is the 1-based entry number
};

// Errors: usage.invalid_argument (not JSON, not a list, more than maxSavedStickers entries).
[[nodiscard]] Result<SavedStickers> parseSavedStickersJson(std::string_view text);

} // namespace hwio::sticker::formats
