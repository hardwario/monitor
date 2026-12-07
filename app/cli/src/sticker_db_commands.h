#pragma once

// `hwio sticker db …` (plan 0068, ADR-0467, ADR-0468): the database of saved STICKERs. English
// only (ADR-0027). The commands call StickerDatabase through the process's StickerDatabaseHost
// (sticker_store.h); they hold no logic of their own beyond arguments, confirmation and output.
//
//   hwio sticker db list [--tag T]
//   hwio sticker db show SERIAL [--log]
//   hwio sticker db add SERIAL [--name N] [--tag T]... [--secret-key-file F] [--vendor-key-file F]
//                       [--yes]
//   hwio sticker db rename SERIAL NAME
//   hwio sticker db tag SERIAL [+T|-T]...
//   hwio sticker db delete SERIAL... [--yes]
//   hwio sticker db import FILE [--keys file|keep] [--yes]
//   hwio sticker db export FILE [--with-keys] [--vendor-keys] [--no-tags] [--tag T] [--force]
//
// Keys (ADR-0468, D24): no command prints a key, and --json never contains one; `list` and `show`
// give only the key state ("saved", "none", "change_not_finished"). A key is read only from a file
// or stdin (`--secret-key-file F|-`: 32 hexadecimal digits, white space around them ignored, at
// most maxKeyFileSize bytes; the content is never quoted in an error) - there is no option that
// takes a key as an argument. `export --with-keys` is the only way keys leave the database: the
// file has them in plain text (the Manager's format) and a warning on stderr says so.
//
// `add` of a STICKER already saved (e.g. one read without a key, D23) fills in what is given:
// the name, more tags, the keys. Replacing a saved key asks first (--yes); a STICKER with an
// unfinished key change gets no new secret key.
//
// `tag`: `+T` adds T, `-T` removes it (case-insensitive), in the order given. CLI11 would take
// `-T` for an option, so `tag` takes every change as an extra argument; it has no help flag of
// its own (`-home` is a change) - `-h` / `--help` alone print its help - and global options
// (--json) go before `sticker`.
//
// `delete` asks with a confirmation that names the loss (D16) unless --yes; a run without a
// terminal and without --yes is refused (usage.confirmation_required). `export` never replaces an
// existing file unless --force (as `uicr read`), and never writes through a symbolic link.
//
// `import`: prints the review (new, updated, unchanged, skipped rows; the lines that were not
// used; the saved STICKERs whose key in the file differs). When keys differ, --keys says for the
// whole import whether the file's keys replace the saved ones (the replaced key is kept as the
// previous key) or the saved keys stay (D13); without --keys such an import is refused. Asks
// before importing unless --yes.

#include "cli_app.h"

#include <CLI/App.hpp>

#include <cstddef>

namespace hwio::cli {

// Largest key file read by --secret-key-file / --vendor-key-file (a key is 32 hex digits).
inline constexpr std::size_t maxKeyFileSize = 256;

void registerStickerDbCommands(CLI::App& sticker, CommandSlot& slot);

} // namespace hwio::cli
