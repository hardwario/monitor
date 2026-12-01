#pragma once

// STICKER over J-Link (plan/features/0058-sticker-jlink-flashing.md, ADR-0409): the `app` target of
// the `sticker` profile (STM32WLE5CC) next to the NFC commands of `hwio sticker`:
//   hwio sticker app info
//   hwio sticker app flash [FILE] [--address ADDR] [--wait-for-wake SECONDS]
//                                        no FILE: the prepared STICKER 2.0.0 release
//   hwio sticker app reset [--halt]
//   hwio sticker app erase [--all] [--yes]  default: the firmware only (the identity is kept);
//                                        --all: factory-blank, always says what is lost and asks
//   hwio sticker app unlock [--yes]      RDP 1 -> 0, factory-blank; refused before Phase 0
//                                        (target.unlock_not_available, ADR-0454)
//   hwio sticker app console             the RTT console of debug / provisioning firmware
// Thin over the STM32 commands (stm32_commands.h) and the console of `hwio chester app`; no NFC
// reader is touched. English only (ADR-0027).

#include "cli_app.h"
#include "probe_options.h"

#include <CLI/App.hpp>

namespace hwio::cli {

// Adds `app` and its subcommands to the `hwio sticker` group.
void registerStickerAppCommands(CLI::App& sticker, CommandSlot& slot, const GlobalOptions& globals);

} // namespace hwio::cli
