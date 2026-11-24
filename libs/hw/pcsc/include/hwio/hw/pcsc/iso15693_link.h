#pragma once

// Iso15693Link - raw ISO 15693 frames through a PC/SC reader with the PC/SC 2.02 Part 3
// transparent exchange (ADR-0341; byte record in plan 0041, Design -> PC/SC adapter):
//
//   start session         FF C2 00 00 02 81 00
//   switch to ISO 15693   FF C2 00 02 04 8F 02 02 00   (layer 2 / high data rate)
//   transceive            FF C2 00 01 Lc 95 len <frame without CRC>
//                         -> C0 03 <status 3 B> [92 ..] [96 ..] 97 len <response without CRC> 90 00
//   RF off / RF on        FF C2 00 00 02 83 00 / 84 00
//   end session           FF C2 00 00 02 82 00
//   UID                   FF CA 00 00 00
//
// The response is parsed as BER-TLV data objects, never by fixed offsets. A field cycle follows the
// reader's FieldRecovery (ReaderQuirks, ADR-0412): RfDataObjects uses the RF off/on objects and,
// when they fail, disconnects with "unpower" and connects again (fallback; ACR1552 only); AskUser
// never switches the field, it releases the card and waits for the tag to be lifted and placed
// back. The link owns its Card; open() connects (exclusive) and starts the session, close() ends
// it. Not thread-safe: the reader's worker thread only.

#include "hwio/core/result.h"
#include "hwio/hw/pcsc/pcsc_api.h"
#include "hwio/hw/pcsc/reader_quirks.h"
#include "hwio/hw/pcsc/tag_link.h"
#include "hwio/hw/pcsc/types.h"

#include <chrono>
#include <cstddef>
#include <functional>
#include <span>
#include <stop_token>
#include <string>
#include <vector>

namespace hwio::hw::pcsc {

class Iso15693Link final : public ITagLink {
public:
    // Sleeps for the given time (tests replace it); default std::this_thread::sleep_for.
    using Sleeper = std::function<void(std::chrono::milliseconds)>;

    // Wait granularity of the AskUser field recovery (stop is checked in between).
    static constexpr std::chrono::milliseconds statusPoll{250};

    // `api` and `context` must outlive the link; `context` belongs to the calling thread. `stop`
    // ends the AskUser wait (the owner also cancels `context`).
    Iso15693Link(IPcscApi& api, Context& context, std::string reader, Sleeper sleeper = {},
                 std::stop_token stop = {});
    ~Iso15693Link() override;
    Iso15693Link(const Iso15693Link&) = delete;
    Iso15693Link& operator=(const Iso15693Link&) = delete;
    Iso15693Link(Iso15693Link&&) = delete;
    Iso15693Link& operator=(Iso15693Link&&) = delete;

    // Connects to the card and starts the transparent ISO 15693 session. Errors: those of
    // IPcscApi::connect, nfc.reader_unsupported (the session or the protocol switch is refused).
    [[nodiscard]] Status open();
    // Ends the session (best effort) and disconnects with `disposition`.
    void close(Disposition disposition = Disposition::Leave) noexcept;
    [[nodiscard]] bool isOpen() const noexcept { return m_card.valid(); }
    [[nodiscard]] const std::string& reader() const noexcept { return m_reader; }
    [[nodiscard]] const ReaderQuirks& quirks() const noexcept { return m_quirks; }

    // ITagLink
    [[nodiscard]] Result<std::vector<std::byte>>
    transceive(std::span<const std::byte> frame, std::chrono::milliseconds timeout) override;
    [[nodiscard]] FieldRecovery fieldRecovery() const noexcept override {
        return m_quirks.fieldRecovery;
    }
    [[nodiscard]] Status cycleField(std::chrono::milliseconds off,
                                    std::chrono::milliseconds userWait) override;
    [[nodiscard]] Result<TagId> tagId() override;

private:
    // cycleField(): RF off / RF on, fallback unpower + connect (FieldRecovery::RfDataObjects).
    [[nodiscard]] Status cycleRf(std::chrono::milliseconds off);
    // cycleField(): releases the card, waits until the tag was gone and is back, connects again
    // (FieldRecovery::AskUser). Errors: timeout (never lifted), nfc.tag_lost (lifted, not back),
    // cancelled.
    [[nodiscard]] Status awaitReplaced(std::chrono::milliseconds userWait);
    // Sends one "manage session" (P2 00) / "switch protocol" (P2 02) / "transparent exchange"
    // (P2 01) APDU with the given data objects and returns the response data objects (status
    // object checked, the trailing 90 00 removed).
    [[nodiscard]] Result<std::vector<std::byte>> transparent(std::byte p2,
                                                             std::span<const std::byte> objects);
    [[nodiscard]] Result<std::vector<std::byte>> transmitApdu(std::span<const std::byte> apdu);
    [[nodiscard]] Status startSession();

    IPcscApi& m_api;
    Context& m_context;
    std::string m_reader;
    ReaderQuirks m_quirks;
    Sleeper m_sleep;
    std::stop_token m_stop;
    Card m_card;
    bool m_sessionStarted = false;
};

// BER-TLV helpers of the transparent exchange (exposed for tests).
struct DataObject {
    std::byte tag{};
    std::span<const std::byte> value;
};
// Parses `data` into data objects (1-byte tags; lengths 1 byte, or 0x81 xx / 0x82 xx xx).
// Error: nfc.reader_failed for a malformed sequence.
[[nodiscard]] Result<std::vector<DataObject>> parseDataObjects(std::span<const std::byte> data);

} // namespace hwio::hw::pcsc
