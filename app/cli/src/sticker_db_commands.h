#pragma once

// `hwio sticker db …` (plan 0068, ADR-0468): the database of saved STICKERs. Phase C has only
// `import` - the way keys get into a release build, which has no key-file option; list, show,
// add, rename, tag, delete and export follow in phase E. English only (ADR-0027).
//
//   hwio sticker db import FILE [--keys file|keep] [--yes]
//
// Prints the review (new, updated, unchanged, skipped rows; the lines that were not used; the
// saved STICKERs whose key in the file differs). When keys differ, --keys says for the whole
// import whether the file's keys replace the saved ones (the replaced key is kept as the previous
// key) or the saved keys stay (D13); without --keys such an import is refused. Asks before
// importing unless --yes. Never prints a key; --json carries counts, lines and serials only.

#include "cli_app.h"

#include <CLI/App.hpp>

namespace hwio::cli {

void registerStickerDbCommands(CLI::App& sticker, CommandSlot& slot);

} // namespace hwio::cli
