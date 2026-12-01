#pragma once

// `hwio sticker …` (plan 0041, ADR-0346): STICKER over NFC, every operation of libs/sticker.
// English only (ADR-0027). Destructive commands need --yes or an interactive confirmation
// (ADR-0038/0153); exit codes from the error category (ADR-0024).

#include "cli_app.h"

#include <CLI/App.hpp>

namespace hwio::cli {

void registerStickerCommands(CLI::App& app, CommandSlot& slot, const GlobalOptions& globals);

} // namespace hwio::cli
