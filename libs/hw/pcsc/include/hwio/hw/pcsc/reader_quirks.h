#pragma once

// ReaderQuirks - per-reader variants of the transparent exchange, keyed by reader-name prefix
// (ADR-0341). The extension point for readers that need their own pseudo-APDU or an escape
// (SCardControl) path. Unknown readers use the standard PC/SC 2.02 Part 3 path and fail with
// nfc.reader_unsupported when it is not supported.

#include "hwio/hw/pcsc/types.h"

#include <span>
#include <string_view>

namespace hwio::hw::pcsc {

struct ReaderQuirks {
    std::string_view namePrefix; // matched against the start of the PC/SC reader name
    QuirkId id = QuirkId::Standard;
    std::string_view note; // why the entry exists (shown with --json)
};

// The table (reviewed entries only).
[[nodiscard]] std::span<const ReaderQuirks> knownReaderQuirks() noexcept;

// The quirks of `readerName`: the longest matching prefix of the table, else the standard path.
[[nodiscard]] ReaderQuirks quirksFor(std::string_view readerName) noexcept;

} // namespace hwio::hw::pcsc
