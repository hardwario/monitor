#pragma once

// FakePcscApi - a simulated PC/SC service for tests and the scenario-driven fake backend
// (ADR-0341, ADR-0087/0127). Compiled only into hwio_hw_pcsc_fake (tests, HWIO_TEST_OVERRIDES
// builds); never part of a shipped binary.
//
// It implements the PC/SC 2.02 Part 3 transparent exchange exactly as the ACR1552 answers it
// (plan 0041 feasibility record) and hands the raw ISO 15693 frames to an IFakeTag (the simulated
// ST25DV + STICKER firmware lives in libs/sticker). Readers, tags and service failures are set by
// the test or scenario. Thread-safe (one mutex); waitStatusChange() blocks on a condition
// variable and is woken by cancel() and by every change.

#include "hwio/core/error.h"
#include "hwio/core/result.h"
#include "hwio/hw/pcsc/pcsc_api.h"
#include "hwio/hw/pcsc/types.h"

#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace hwio::hw::pcsc {

// A simulated ISO 15693 tag. Called with the fake's mutex released, from the thread that owns
// the card (one at a time).
class IFakeTag {
public:
    IFakeTag() = default;
    virtual ~IFakeTag() = default;
    IFakeTag(const IFakeTag&) = delete;
    IFakeTag& operator=(const IFakeTag&) = delete;
    IFakeTag(IFakeTag&&) = delete;
    IFakeTag& operator=(IFakeTag&&) = delete;

    // A request frame without CRC -> the response frame, or nullopt when the tag does not answer.
    [[nodiscard]] virtual std::optional<std::vector<std::byte>>
    transceive(std::span<const std::byte> frame) = 0;
    // The reader switched the RF field on or off.
    virtual void field(bool on) = 0;
    [[nodiscard]] virtual TagId uid() const = 0;
};

class FakePcscApi final : public IPcscApi {
public:
    FakePcscApi();
    ~FakePcscApi() override;
    FakePcscApi(const FakePcscApi&) = delete;
    FakePcscApi& operator=(const FakePcscApi&) = delete;
    FakePcscApi(FakePcscApi&&) = delete;
    FakePcscApi& operator=(FakePcscApi&&) = delete;

    // ---- control (tests / scenario) -------------------------------------------------------
    // establish() fails with this error (e.g. dependency.pcsc_not_found); nullopt = works.
    void setServiceError(std::optional<ErrorCode> code);
    void addReader(std::string name);
    void removeReader(std::string_view name);
    // Places `tag` on the reader (nullptr removes it).
    void setTag(std::string_view reader, std::shared_ptr<IFakeTag> tag);
    // The reader refuses the transparent session (an unsupported reader).
    void setTransparentSupported(std::string_view reader, bool supported);
    // After `count` more transceive APDUs the tag counts as removed (nfc.tag_lost) and returns
    // after `absentFor` (0 = never).
    void loseTagAfter(std::string_view reader, int count, std::chrono::milliseconds absentFor);
    // Another process holds the reader exclusively.
    void setInUse(std::string_view reader, bool inUse);
    // The reader behaves like the ACR1581 of 2026-11-23 (plan 0041 addition): an RF off/on data
    // object removes the card, and the tag is never detected again until replug(). Printed to
    // stderr
    // ("fake: RF off/on sent to ...") so that end-to-end tests can see it.
    void setRfKillsReader(std::string_view reader, bool kills);
    // The reader's USB cable was re-plugged: a reader killed by RF off/on detects tags again.
    void replug(std::string_view reader);
    // A simulated user who lifts the STICKER whenever the card is released with
    // Disposition::Leave while the tag is present, and places it back after `absentFor` (0 = off).
    // The tag sees the field edge (off, on) at the lift.
    void setUserReplaces(std::string_view reader, std::chrono::milliseconds absentFor);

    // Counters for tests.
    [[nodiscard]] int transceiveCount() const;
    [[nodiscard]] int fieldCycles() const;
    // RF off and RF on data objects received (on every reader).
    [[nodiscard]] int rfObjectCount() const;
    // Simulated lifts of setUserReplaces().
    [[nodiscard]] int userLifts() const;
    [[nodiscard]] int openContexts() const;
    [[nodiscard]] int openCards() const;

    // ---- IPcscApi ---------------------------------------------------------------------------
    [[nodiscard]] Result<Context> establish() override;
    [[nodiscard]] Result<std::vector<std::string>> listReaders(Context& context) override;
    [[nodiscard]] Result<StatusChange> waitStatusChange(Context& context,
                                                        std::span<ReaderState> states,
                                                        std::chrono::milliseconds timeout) override;
    [[nodiscard]] Result<Card> connect(Context& context, std::string_view reader) override;
    [[nodiscard]] Result<std::size_t> transmit(Card& card, std::span<const std::byte> apdu,
                                               std::span<std::byte> out) override;
    [[nodiscard]] Result<std::size_t> control(Card& card, std::uint32_t code,
                                              std::span<const std::byte> in,
                                              std::span<std::byte> out) override;
    void disconnect(Card& card, Disposition disposition) noexcept override;
    void releaseContext(RawHandle context) noexcept override;
    void cancel(RawHandle context) noexcept override;

private:
    struct Reader {
        std::shared_ptr<IFakeTag> tag;
        bool transparentSupported = true;
        bool inUse = false;
        bool connected = false;
        bool session = false;
        int loseAfter = -1;
        std::chrono::milliseconds absentFor{0};
        std::optional<std::chrono::steady_clock::time_point> returnsAt;
        std::uint32_t events = 0;                // event counter (upper 16 bits of the state)
        bool rfKills = false;                    // RF off/on kills the reader (setRfKillsReader)
        bool dead = false;                       // killed: no tag is detected until replug()
        std::chrono::milliseconds userAbsent{0}; // setUserReplaces()
    };
    struct CardState {
        std::string reader;
    };

    using CardMap = std::map<RawHandle, CardState>;

    [[nodiscard]] static bool tagPresentLocked(Reader& reader);
    [[nodiscard]] static std::uint32_t stateLocked(Reader& reader);
    void changedLocked();
    // waitStatusChange(): the current state of one entry (wakeAt = the earliest tag return).
    [[nodiscard]] Result<std::uint32_t>
    entryStateLocked(ReaderState& entry,
                     std::optional<std::chrono::steady_clock::time_point>& wakeAt);
    // waitStatusChange(): updates every entry's eventState; true = any of them changed.
    [[nodiscard]] Result<bool>
    pollStatesLocked(std::span<ReaderState> states,
                     std::optional<std::chrono::steady_clock::time_point>& wakeAt);
    // transmit(): a transparent-session APDU with its data objects. nullopt = `frame` is to be
    // transceived by the tag outside the lock; otherwise the finished result.
    [[nodiscard]] std::optional<Result<std::size_t>>
    transparentLocked(Card& card, CardMap::iterator cardIt, Reader& reader,
                      std::span<const std::byte> data, std::span<std::byte> out,
                      std::vector<std::byte>& frame);
    // transparentLocked(): the 95 (transceive) data object.
    [[nodiscard]] std::optional<Result<std::size_t>>
    transceiveLocked(Card& card, CardMap::iterator cardIt, Reader& reader,
                     std::span<const std::byte> data, std::span<std::byte> out,
                     std::vector<std::byte>& frame);

    mutable std::mutex m_mutex;
    std::condition_variable m_changed;
    std::optional<ErrorCode> m_serviceError;              // guarded by m_mutex
    std::map<std::string, Reader, std::less<>> m_readers; // guarded by m_mutex
    CardMap m_cards;                                      // guarded by m_mutex
    std::set<RawHandle> m_contexts;                       // guarded by m_mutex
    std::set<RawHandle> m_cancelled;                      // guarded by m_mutex
    RawHandle m_nextHandle = 1;                           // guarded by m_mutex
    std::uint64_t m_generation = 0;                       // guarded by m_mutex
    int m_transceives = 0;                                // guarded by m_mutex
    int m_fieldCycles = 0;                                // guarded by m_mutex
    int m_rfObjects = 0;                                  // guarded by m_mutex
    int m_userLifts = 0;                                  // guarded by m_mutex
};

} // namespace hwio::hw::pcsc
