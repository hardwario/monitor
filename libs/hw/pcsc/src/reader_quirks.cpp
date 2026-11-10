#include "hwio/hw/pcsc/reader_quirks.h"

#include "hwio/hw/pcsc/types.h"

#include <array>
#include <span>
#include <string_view>

namespace hwio::hw::pcsc {

namespace {

// Reviewed entries only (ADR-0341). The ACR1552 speaks the standard transparent exchange
// (plan 0041, feasibility record 2026-11-06); it is listed so `hwio nfc readers` shows that it
// was verified.
constexpr std::array table{
    ReaderQuirks{.namePrefix = "ACS ACR1552",
                 .id = QuirkId::Standard,
                 .note = "verified: PC/SC 2.02 Part 3 transparent ISO 15693 exchange"},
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
    return ReaderQuirks{.namePrefix = "", .id = QuirkId::Standard, .note = "untested reader"};
}

} // namespace hwio::hw::pcsc
