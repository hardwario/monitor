#pragma once

// `hwio nfc readers|console` (plan 0041, ADR-0346, ADR-0351). English only (ADR-0027).

#include "cli_app.h"

#include <CLI/App.hpp>

#include <cstdint>
#include <optional>
#include <span>
#include <string_view>

namespace hwio::cli {

void registerNfcCommands(CLI::App& app, CommandSlot& slot, const GlobalOptions& globals);

// ADR-0351 (Manager iso15693_hazards.dart): the permanent ISO 15693 lock commands Lock Block 0x22,
// Lock AFI 0x28 and Lock DSFID 0x2A (with any flags) are refused by the raw console. Returns the
// refused command code.
[[nodiscard]] std::optional<std::uint8_t> refusedConsoleCommand(std::span<const std::byte> frame);

} // namespace hwio::cli
