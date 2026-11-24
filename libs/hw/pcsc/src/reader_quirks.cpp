#include "hwio/hw/pcsc/reader_quirks.h"

#include "hwio/hw/pcsc/types.h"

#include <array>
#include <span>
#include <string_view>

namespace hwio::hw::pcsc {

namespace {

// Reviewed entries only (ADR-0341, ADR-0412). The ACR1552 speaks the standard transparent exchange
// including RF off/on (plan 0041, feasibility record 2026-11-06); it is listed so `hwio nfc
// readers` shows that it was verified. The ACR1581 runs the exchange, but the RF off/on data
// objects lose the tag until its USB cable is re-plugged (plan 0041 addition 2026-11-24): it asks
// the user until a bench check verifies another recovery (decision N-1), and is not listed as
// tested before the HIL run (decision N-5).
constexpr std::array table{
    ReaderQuirks{.namePrefix = "ACS ACR1552",
                 .id = QuirkId::Standard,
                 .fieldRecovery = FieldRecovery::RfDataObjects,
                 .verified = true,
                 .note = "verified: PC/SC 2.02 Part 3 transparent ISO 15693 exchange, RF off/on"},
    ReaderQuirks{.namePrefix = "ACS ACR1581",
                 .id = QuirkId::Standard,
                 .fieldRecovery = FieldRecovery::AskUser,
                 .verified = false,
                 .note = "untested: RF off/on loses the tag until the reader is re-plugged"},
};

} // namespace

std::span<const ReaderQuirks> knownReaderQuirks() noexcept { return table; }

ReaderQuirks quirksFor(std::string_view readerName) noexcept {
    const ReaderQuirks* best = nullptr;
    for (const ReaderQuirks& entry : table) {
        if (readerName.starts_with(entry.namePrefix) &&
            (best == nullptr || entry.namePrefix.size() > best->namePrefix.size())) {
            best = &entry;
        }
    }
    if (best != nullptr) {
        return *best;
    }
    return ReaderQuirks{.namePrefix = "",
                        .id = QuirkId::Standard,
                        .fieldRecovery = FieldRecovery::AskUser,
                        .verified = false,
                        .note = "untested reader"};
}

} // namespace hwio::hw::pcsc
