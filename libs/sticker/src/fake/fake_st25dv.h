#pragma once

// FakeSt25dv - a simulated ST25DV with its FTM mailbox and enough STICKER v2.0.0 firmware behind it
// for the mailbox protocol (plan 0041 step 5; port of the Manager's `_FakeSticker` in
// test/features/sticker/data/nfc/sticker_mailbox_test.dart, extended with config staging, paging,
// history, 1-Wire, restarts and key changes). Test-only (hwio_sticker_fake: tests and builds with
// HWIO_TEST_OVERRIDES).
//
// It answers raw ISO 15693 frames ([flags, cmd, mfg, params]) as hw::pcsc::IFakeTag, so it plugs
// into FakePcscApi (scenario backend, CLI end-to-end tests) or, through FakeTagLink, directly into
// a MailboxSession on virtual time (unit tests). Thread-safe (one mutex): the reader thread
// transceives while the test thread reads the counters.

#include "hwio/core/result.h"
#include "hwio/crypto/secret_key.h"
#include "hwio/hw/pcsc/fake_pcsc_api.h"
#include "hwio/hw/pcsc/tag_link.h"
#include "hwio/hw/pcsc/types.h"
#include "hwio/sticker/clock.h"
#include "hwio/sticker/proto/messages.h"

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace hwio::sticker::fake {

struct FakeStickerOptions {
    std::uint32_t serial = 2162190413;
    std::uint32_t nonce = 41;
    std::uint32_t configVersion = 4;
    std::uint32_t fwMajor = 2;
    std::uint32_t fwMinor = 0;
    std::uint32_t fwPatch = 0;
    std::string secretKeyHex = "000102030405060708090a0b0c0d0e0f";
    std::string vendorKeyHex = "101112131415161718191a1b1c1d1e1f";
    proto::Bytes claimToken;   // default a1b2c3d4e5f60718293a4b5c6d7e8f90
    proto::Bytes uid;          // default E0 02 25 67 92 5F DE D5 (LSB first)
    int vccAfterReads = 0;     // EH_CTRL reads with VCC_ON = 0 first (chip powering up)
    bool mbEnSticks = true;    // false: legacy firmware (MB_MODE 0)
    bool speaksMailbox = true; // false: MB_EN sticks but nothing answers
    // false: a hung firmware 2.0 (plan 0041 addition 2026-11-24): the request is never read;
    // RF_PUT stays set for hungWatchdogPolls MB_CTRL reads, then the mailbox watchdog clears it
    // and sets HOST_MISS_MSG (MB_CTRL_Dyn 0x85 -> 0x91 on the real unit).
    bool readsRequests = true;
    std::optional<std::uint8_t> gpo; // static GPO; default 0xD8 (FW 2.0), 0xC8 when legacy (1.4)
    proto::Bytes ndef;  // user memory from block 0 (e.g. a stale hio.stck:inf record), 4 B blocks
    int errorEvery = 0; // every n-th RF command answers tag error 0x0F
    int consumeAfterPolls = 2;   // MB_CTRL polls until the firmware takes a request
    bool retransmitCache = true; // owner channel one-entry cache
    bool claimActive = true;
    bool vendorResetAllowed = true;
    int rebootReads = 60; // EH_CTRL reads with VCC_ON = 0 after a restart (~3 s at 50 ms)
    std::uint32_t configPageFields = 12; // fields per get_config page (paging)
    std::uint32_t historyRecords = 3;    // history pages (one record each)
    std::vector<proto::Bytes> w1Roms;    // devices on the 1-Wire bus
    // Plan 0043 (test seam, not verified on hardware): set_param refuses an alarm rule that targets
    // a 1-Wire slot without a sensor type with OUT_OF_RANGE and the rule's field.
    bool rejectUntypedW1Targets = false;
};

class FakeSt25dv final : public hw::pcsc::IFakeTag {
public:
    explicit FakeSt25dv(FakeStickerOptions options = {});
    ~FakeSt25dv() override;
    FakeSt25dv(const FakeSt25dv&) = delete;
    FakeSt25dv& operator=(const FakeSt25dv&) = delete;
    FakeSt25dv(FakeSt25dv&&) = delete;
    FakeSt25dv& operator=(FakeSt25dv&&) = delete;

    // IFakeTag
    [[nodiscard]] std::optional<std::vector<std::byte>>
    transceive(std::span<const std::byte> frame) override;
    void field(bool on) override;
    [[nodiscard]] hw::pcsc::TagId uid() const override;

    // ---- test controls -----------------------------------------------------------------------
    void dropReplies(int count); // execute, but write no reply
    // Plan 0068: execute, but write no reply to the next `count` encrypted `command`s
    // ("set_param"), whatever came before them.
    void dropRepliesOf(const std::string& command, int count);
    void busyReplies(int count); // answer NOT_READY without detail ("stream busy")
    void setMbEn(bool enabled);  // e.g. the firmware closed the session
    void setRetransmitCache(bool on);
    void setErrorEvery(int n);
    void setConfigValue(proto::ConfigGroup group, std::uint32_t field, proto::FieldValue value);

    // ---- observations ------------------------------------------------------------------------
    [[nodiscard]] std::uint32_t nonce() const;
    [[nodiscard]] bool mbEn() const;
    [[nodiscard]] std::vector<std::string> executed() const; // command names, in order
    [[nodiscard]] int rejectedFrames() const;
    [[nodiscard]] int restarts() const;
    [[nodiscard]] std::size_t maxChunkSeen() const;
    [[nodiscard]] proto::ConfigValues persistedConfig() const;
    [[nodiscard]] proto::ConfigValues stagedConfig() const;
    [[nodiscard]] std::string secretKeyHex() const;
    [[nodiscard]] bool claimActive() const;
    // ISO 15693 Read Single / Multiple Block requests (the NDEF area; ADR-0413: never read).
    [[nodiscard]] int userMemoryReads() const;

    // Mutex-free helpers used by the implementation.
    struct State;

private:
    std::unique_ptr<State> m_state; // guarded by m_mutex
    mutable std::mutex m_mutex;
};

// An ITagLink + ITagLinkProvider straight onto a FakeSt25dv (no PC/SC), for MailboxSession unit
// tests on virtual time. Field cycles sleep on `clock`.
class FakeTagLink final : public hw::pcsc::ITagLink, public hw::pcsc::ITagLinkProvider {
public:
    FakeTagLink(FakeSt25dv& tag, Clock& clock) noexcept : m_tag(tag), m_clock(clock) {}

    [[nodiscard]] Result<std::vector<std::byte>>
    transceive(std::span<const std::byte> frame, std::chrono::milliseconds timeout) override;
    [[nodiscard]] hw::pcsc::FieldRecovery fieldRecovery() const noexcept override {
        return m_recovery;
    }
    // RfDataObjects: field off/on on `clock`. AskUser: the simulated user lifts and places back
    // the tag (field off/on) unless setUserReplaces(false): then `userWait` passes and the error
    // is timeout, as from Iso15693Link.
    [[nodiscard]] Status cycleField(std::chrono::milliseconds off,
                                    std::chrono::milliseconds userWait) override;
    [[nodiscard]] Result<hw::pcsc::TagId> tagId() override;
    [[nodiscard]] Result<hw::pcsc::ITagLink*> acquire(std::chrono::milliseconds wait) override;
    void release(hw::pcsc::Disposition disposition) noexcept override;

    // The next `count` transceive calls fail with nfc.tag_lost; acquire() fails while `absent`.
    void loseFrames(int count) noexcept { m_lostFrames = count; }
    void setAbsent(bool absent) noexcept { m_absent = absent; }
    void setFieldRecovery(hw::pcsc::FieldRecovery recovery) noexcept { m_recovery = recovery; }
    void setUserReplaces(bool replaces) noexcept { m_userReplaces = replaces; }
    // RF off/on cycles (RfDataObjects); user lifts (AskUser) are counted apart.
    [[nodiscard]] int fieldCycles() const noexcept { return m_fieldCycles; }
    [[nodiscard]] int userLifts() const noexcept { return m_userLifts; }
    [[nodiscard]] int acquisitions() const noexcept { return m_acquisitions; }

private:
    FakeSt25dv& m_tag;
    Clock& m_clock;
    int m_lostFrames = 0;
    bool m_absent = false;
    hw::pcsc::FieldRecovery m_recovery = hw::pcsc::FieldRecovery::RfDataObjects;
    bool m_userReplaces = true;
    int m_fieldCycles = 0;
    int m_userLifts = 0;
    int m_acquisitions = 0;
};

// The scenario backend (plan 0041 step 10, ADR-0087/0127): a FakePcscApi with readers and tags as
// described by the JSON file (tests/nfc_scenarios/*.json). Error: usage.invalid_argument.
[[nodiscard]] Result<std::shared_ptr<hw::pcsc::FakePcscApi>>
loadFakeNfcScenario(const std::filesystem::path& path);

} // namespace hwio::sticker::fake
