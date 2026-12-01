#pragma once

// ReaderQuirks - per-reader variants of the transparent exchange and of the field recovery, keyed
// by reader-name prefix (ADR-0341, ADR-0412). The extension point for readers that need their own
// pseudo-APDU or an escape (SCardControl) path. Unknown readers use the standard PC/SC 2.02 Part 3
// path (nfc.reader_unsupported when it is not supported) and ask the user to lift and place back
// the STICKER instead of switching the RF field (ADR-0412, decision N-2).

#include "hwio/hw/pcsc/types.h"

#include <span>
#include <string_view>

namespace hwio::hw::pcsc {

struct ReaderQuirks {
    std::string_view namePrefix; // matched against the start of the PC/SC reader name
    QuirkId id = QuirkId::Standard;
    FieldRecovery fieldRecovery = FieldRecovery::AskUser;
    bool verified = false; // a HIL run passed on this reader ("tested" in `hwio nfc readers`)
    std::string_view note; // why the entry exists (shown with --json)
};

// The table (reviewed entries only).
[[nodiscard]] std::span<const ReaderQuirks> knownReaderQuirks() noexcept;

// The quirks of `readerName`: the longest matching prefix of the table, else the standard path
// with FieldRecovery::AskUser (an untested reader).
[[nodiscard]] ReaderQuirks quirksFor(std::string_view readerName) noexcept;

} // namespace hwio::hw::pcsc
