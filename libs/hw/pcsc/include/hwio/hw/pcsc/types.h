#pragma once

// Types of the PC/SC adapter (plan/features/0041-sticker-nfc-backend-cli.md, ADR-0341). The adapter
// knows readers, cards and raw ISO 15693 frames; it knows nothing about STICKER or its mailbox.

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace hwio::hw::pcsc {

// Bounds (plan 0041, "Frame limits"): an ISO 15693 request or response frame without CRC, and an
// APDU of the transparent exchange.
inline constexpr std::size_t maxFrameSize = 260;
inline constexpr std::size_t maxApduSize = 280;
inline constexpr std::size_t maxReaders = 32;         // readers listed / watched at most
inline constexpr std::size_t maxReaderNameSize = 256; // bytes of one reader name

// Variants of the transparent exchange, selected by reader name (ReaderQuirks, ADR-0341). Only the
// standard PC/SC 2.02 Part 3 path exists today; the ACR1552 needs no quirk (plan 0041,
// feasibility record).
enum class QuirkId : std::uint8_t {
    Standard,
};

// The stable id of a quirk profile ("standard"), shown by `hwio nfc readers`.
[[nodiscard]] std::string_view quirkIdText(QuirkId id) noexcept;

// How a reader gives the tag a field edge (ITagLink::cycleField; ADR-0412, plan 0041 addition
// 2026-11-24). RF off/on only on readers verified for it: on an ACR1581 the RF off/on data
// objects lose the tag until the reader is re-plugged.
enum class FieldRecovery : std::uint8_t {
    RfDataObjects, // PC/SC Part 3 RF off / RF on (fallback: disconnect with unpower + connect)
    AskUser,       // no automatic recovery: the user lifts the STICKER and places it back
};

// The stable id of a field-recovery method ("rf-off-on", "ask-user"), shown by `hwio nfc
// readers` and `hwio nfc console`.
[[nodiscard]] std::string_view fieldRecoveryText(FieldRecovery recovery) noexcept;

struct ReaderInfo {
    std::string name;
    bool tagPresent = false;
    bool exclusive = false;     // another application holds the card exclusively
    std::vector<std::byte> atr; // the ATR of the present card (empty without one)
    QuirkId quirks = QuirkId::Standard;

    friend bool operator==(const ReaderInfo&, const ReaderInfo&) = default;
};

// The ISO 15693 UID of a tag as the reader returns it (LSB first). Logged, never an identity
// (ADR-0345).
using TagId = std::vector<std::byte>;

// "E0 02 25 67 92 5F DE D5": the UID MSB first, as printed by NFC tools.
[[nodiscard]] std::string tagIdText(const TagId& id);

// SCardDisconnect dispositions (values of the PC/SC API on every OS).
enum class Disposition : std::uint8_t {
    Leave = 0,
    Reset = 1,
    Unpower = 2,
};

// SCARD_STATE_* bits (the same values in pcsc-lite, Windows and macOS). The upper 16 bits of
// ReaderState::eventState are the reader's event counter.
namespace state {
inline constexpr std::uint32_t unaware = 0x0000;
inline constexpr std::uint32_t ignore = 0x0001;
inline constexpr std::uint32_t changed = 0x0002;
inline constexpr std::uint32_t unknown = 0x0004;
inline constexpr std::uint32_t unavailable = 0x0008;
inline constexpr std::uint32_t empty = 0x0010;
inline constexpr std::uint32_t present = 0x0020;
inline constexpr std::uint32_t exclusive = 0x0080;
inline constexpr std::uint32_t inUse = 0x0100;
inline constexpr std::uint32_t mute = 0x0200;
} // namespace state

// The reader name that reports reader arrival / removal (PC/SC "plug and play" pseudo reader).
inline constexpr std::string_view pnpNotificationReader = "\\\\?PnP?\\Notification";

// One entry of SCardGetStatusChange: `currentState` in, `eventState` and `atr` out.
struct ReaderState {
    std::string reader;
    std::uint32_t currentState = state::unaware;
    std::uint32_t eventState = state::unaware;
    std::vector<std::byte> atr;
};

enum class StatusChange : std::uint8_t {
    Changed,
    Timeout,
};

} // namespace hwio::hw::pcsc
