#pragma once

// MailboxSession - one STICKER on one reader: the mailbox protocol state machine (plan 0041
// "Mailbox session"; Manager sticker_mailbox_session.dart, docs/mailbox.md §3-§10).
//
//   Idle -> Bootstrapping -> Ready <-> Exchanging -> (RebootWait) -> Ready | Ended
//
// - Bootstrap: waitPower (sticker.no_power), enable MB_EN (sticker.legacy_firmware), plain
//   get_basic_info, at most plainAttempts (no reply: sticker.firmware_not_answering when the static
//   GPO / MB_MODE show firmware 2.0, else sticker.legacy_firmware; ADR-0413 - never from the NDEF
//   record), config_version accepted (sticker.unsupported_config_version). The register values
//   (EH_CTRL_Dyn, MB_CTRL_Dyn, GPO, MB_MODE) go into the detail. A failed open clears MB_EN.
// - Encrypted exchanges: counters resync from basic_info (forward only); the owner channel resends
//   the byte-identical frame once (firmware one-entry cache), the vendor channel never; without a
//   reply get_basic_info decides: nonce >= counter -> executed, else rejected (sticker.rejected).
//   Read-only owner commands are asked again fresh after a lost reply (lostReplyRetries) and while
//   the device answers "stream busy" (NOT_READY without detail; busyRetries, busyBackoff apart).
//   A side-effecting command whose reply was lost after it ran is sticker.outcome_unknown.
// - Restarting commands (settings_save, reboot, device_reset, factory_reset, lrw_reset,
//   enter_calibration, set_secret_key, claim_active, vendor_reset, set_param with save): after the
//   Ack MB_EN is cleared and the session is in RebootWait; awaitRestart() cycles the field and
//   bootstraps again every attempt until the device is back (≤ rebootWait). Without an Ack:
//   sticker.outcome_unknown.
// - The firmware ends a session after 3 s without a frame: the next exchange re-enables MB_EN.
// After
//   proactiveCycleAfter of field-on without a served encrypted reply the field is cycled (the
//   firmware releases the tag at 120 s). MailboxUnavailable mid-session: field cycle and one
//   re-bootstrap; another link error: one re-acquire of the tag (≤ tagRedetect).
// - Field cycles use the reader's method (ITagLink::fieldRecovery, ADR-0412). AskUser: the session
//   is AwaitingReplace while the user lifts the STICKER and places it back (MB_EN cleared first
//   mid-session; in RebootWait only once the device is powered again); one prompt per attempt.
// - A recovery after which the reader reports no card (nfc.tag_lost / nfc.no_tag past tagRedetect)
//   suggests re-plugging the reader if the STICKER is still on it (ADR-0412).
//
// Runs on the reader's worker thread; not thread-safe.

#include "hwio/core/result.h"
#include "hwio/crypto/secret_key.h"
#include "hwio/hw/pcsc/tag_link.h"
#include "hwio/sticker/clock.h"
#include "hwio/sticker/proto/messages.h"
#include "hwio/sticker/st25dv_mailbox.h"
#include "hwio/sticker/wire_codec.h"

#include <chrono>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <vector>

namespace hwio::sticker {

// Timing and limits of a STICKER session (from the device profile's NfcProfile).
struct SessionTimings {
    std::chrono::milliseconds replyTimeout{2000};
    std::chrono::milliseconds sampleTimeout{3000};  // sample, w1_scan
    std::chrono::milliseconds historyTimeout{4000}; // req_history_page
    std::chrono::milliseconds proactiveCycleAfter{110000};
    std::chrono::milliseconds rebootWait{130000};
    std::chrono::milliseconds rebootAttemptGap{300};
    std::chrono::milliseconds fieldCycleOff{300};
    std::chrono::milliseconds tagRedetect{3000};
    std::vector<std::uint32_t> configVersions{4};
};

enum class SessionState : std::uint8_t {
    Idle,
    Bootstrapping,
    Ready,
    Exchanging,
    RebootWait,
    Ended,
    // The reader does not switch the field (FieldRecovery::AskUser): the user is asked to lift the
    // STICKER and place it back ("Lift the STICKER and place it back."; ADR-0412).
    AwaitingReplace,
};

[[nodiscard]] bool commandRestartsDevice(const proto::CommandBody& body);
[[nodiscard]] bool commandIsReadOnly(const proto::CommandBody& body);
// NOT_READY without detail: "ask again once the paged answer is out" (FW v2.0.0 §46).
[[nodiscard]] bool responseIsStreamBusy(const proto::Response& response) noexcept;

class MailboxSession {
public:
    static constexpr int plainAttempts = 2;
    static constexpr int lostReplyRetries = 2;
    static constexpr int busyRetries = 4;
    static constexpr std::chrono::milliseconds busyBackoff{1500};

    MailboxSession(hw::pcsc::ITagLinkProvider& links, Clock& clock, SessionTimings timings = {});
    ~MailboxSession();
    MailboxSession(const MailboxSession&) = delete;
    MailboxSession& operator=(const MailboxSession&) = delete;
    MailboxSession(MailboxSession&&) = delete;
    MailboxSession& operator=(MailboxSession&&) = delete;

    // Acquires the tag (waits up to `tagWait`) and bootstraps. Errors: nfc.*, sticker.no_power,
    // sticker.legacy_firmware, sticker.firmware_not_answering,
    // sticker.unsupported_config_version. On failure MB_EN is cleared (best effort) and the tag
    // released.
    [[nodiscard]] Result<proto::BasicInfo> open(std::chrono::milliseconds tagWait);

    [[nodiscard]] SessionState state() const noexcept { return m_state; }
    [[nodiscard]] const std::optional<proto::BasicInfo>& basicInfo() const noexcept {
        return m_basic;
    }
    [[nodiscard]] std::optional<MailboxStats> stats() const;
    [[nodiscard]] const SessionTimings& timings() const noexcept { return m_timings; }

    // Plain channel 0x03 (no side effects; a lost frame is asked again, plainAttempts in all).
    // Errors: sticker.no_reply, link errors.
    [[nodiscard]] Result<proto::Response> plain(const proto::CommandBody& body);
    // Encrypted channel 0x01 / 0x02 with `key`. A device error is returned as the Response.
    // Errors: sticker.rejected, sticker.no_reply, sticker.outcome_unknown, link errors.
    [[nodiscard]] Result<proto::Response> encrypted(Channel channel, const crypto::SecretKey& key,
                                                    const proto::CommandBody& body);

    // True after a restarting command was accepted (or its outcome is unknown).
    [[nodiscard]] bool restartPending() const noexcept { return m_restartPending; }
    // Waits for the device to come back after a restarting command (RebootWait) and bootstraps.
    // Error: sticker.no_power (not back within rebootWait), link errors.
    [[nodiscard]] Result<proto::BasicInfo> awaitRestart();

    // Clears MB_EN (the device shows its LED result at once) and releases the tag. Idempotent.
    void finish() noexcept;

    // `handler` is called on every state change (on the session's thread); empty = none.
    void setStateChangedHandler(std::function<void(SessionState)> handler);

private:
    enum class Verdict : std::uint8_t { None, Executed, Rejected, Unknown };
    struct Attempt {
        std::optional<proto::Response> response;
        Verdict verdict = Verdict::None;
        bool retryFresh = false; // the frame was not written; encode again (after a recovery)
        std::optional<Error> error;
        std::uint32_t counter = 0;
    };

    void setState(SessionState state);
    [[nodiscard]] Status ensureReady();
    [[nodiscard]] Result<proto::BasicInfo> bootstrap(std::chrono::milliseconds powerWindow);
    [[nodiscard]] Result<std::optional<proto::BasicInfo>> refreshBasicInfo();
    [[nodiscard]] Status reacquire();
    [[nodiscard]] Status cycleFieldAndBootstrap();
    // Gives the tag a field edge with the reader's method (ADR-0412). AskUser: MB_EN cleared first
    // when `clearFirst`, state AwaitingReplace, waits up to `userWait`; errors get user texts.
    [[nodiscard]] Status fieldEdge(std::chrono::milliseconds userWait, bool clearFirst);
    // Clears MB_EN, best effort (logged when it fails).
    void clearMailbox() noexcept;
    // bootstrap(): MB_EN sticks but no get_basic_info reply (or MB_EN refused when `refused`):
    // sticker.firmware_not_answering or sticker.legacy_firmware from the registers (ADR-0413).
    [[nodiscard]] Error classifyBootstrapFailure(bool refused);
    [[nodiscard]] Attempt encryptedOnce(Channel channel, const crypto::SecretKey& key,
                                        const proto::CommandBody& body, bool allowRecovery);
    // encryptedOnce(): what to do after an exchange failed.
    enum class AfterFailure : std::uint8_t {
        SendAgain, // send the same frame again (if sends are left)
        Final,     // `attempt` is the result
        Verdict,   // stop sending; decide from the device nonce
    };
    [[nodiscard]] AfterFailure exchangeFailed(ExchangeError failure, bool restarts,
                                              bool allowRecovery, std::uint32_t counter,
                                              const proto::CommandBody& body, Attempt& attempt);
    // encryptedOnce(): a decoded reply to the frame with `counter`.
    void acceptResponse(WireCodec& codec, std::uint32_t counter, bool restarts,
                        proto::Response response, Attempt& attempt);
    // A restarting command without an Ack: it may have run (sticker.outcome_unknown).
    void restartOutcomeUnknown(const proto::CommandBody& body, Attempt& attempt);
    // encryptedOnce(): no reply after every send; asks the device how far its nonce got.
    void settleVerdict(WireCodec& codec, std::uint32_t counter, Attempt& attempt);
    // encrypted(): the error for an attempt that ended without a reply.
    [[nodiscard]] Result<proto::Response>
    unanswered(Channel channel, const proto::CommandBody& body, const Attempt& attempt) const;
    // awaitRestart(): cycles the field, or acquires the tag again; failures go to `last`.
    void reconnectAfterRestart(Error& last, std::chrono::steady_clock::time_point deadline);
    [[nodiscard]] WireCodec& codecFor(Channel channel, const crypto::SecretKey& key);
    [[nodiscard]] std::chrono::milliseconds timeoutFor(const proto::CommandBody& body) const;
    [[nodiscard]] std::uint32_t nextSeq() noexcept;
    [[nodiscard]] std::uint32_t nextPlainSeq() noexcept;
    void noteHighWater(std::uint32_t nonce) noexcept;

    hw::pcsc::ITagLinkProvider& m_links;
    Clock& m_clock;
    SessionTimings m_timings;
    std::unique_ptr<St25dvMailbox> m_mailbox; // while a link is held
    hw::pcsc::ITagLink* m_link = nullptr;     // non-owning; valid while held
    SessionState m_state = SessionState::Idle;
    std::optional<proto::BasicInfo> m_basic;
    std::optional<std::uint32_t> m_serial; // the device of this session (first bootstrap)
    std::uint32_t m_highWater = 0;
    std::map<Channel, std::unique_ptr<WireCodec>> m_codecs;
    std::uint32_t m_seq = 0;
    std::uint32_t m_plainSeq = 0;
    bool m_restartPending = false;
    bool m_notReplaced = false; // the last AskUser field edge timed out without a lift
    std::chrono::steady_clock::time_point m_lastServed;
    std::function<void(SessionState)> m_onStateChanged;
};

} // namespace hwio::sticker
