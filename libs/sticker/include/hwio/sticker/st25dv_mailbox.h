#pragma once

// St25dvMailbox - the ST25DV Fast Transfer Mode mailbox driven with the ST custom ISO 15693
// commands over an ITagLink (plan 0041; port of the Manager's st25dv_mailbox.dart, protocol in
// docs/mailbox.md §2-§3). It knows the chip, not what goes into a message.
//
// Frames are non-addressed, high data rate: [0x02, cmd, 0x02 (IC mfg code), params...]; a response
// that is empty or has bit 0 of the flags byte set is a tag error (code in the second byte). Every
// RF command is tried up to rfAttempts times rfRetryGap apart (dual-port arbitration makes about
// one error per exchange normal). Not thread-safe: the reader's worker thread only.

#include "hwio/core/result.h"
#include "hwio/hw/pcsc/tag_link.h"
#include "hwio/sticker/clock.h"

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <functional>
#include <optional>
#include <span>
#include <vector>

namespace hwio::sticker {

namespace st25dv {
// Custom command codes (IC manufacturer code 0x02).
inline constexpr std::uint8_t readConfig = 0xA0;
inline constexpr std::uint8_t writeMessage = 0xAA;
inline constexpr std::uint8_t readMessageLength = 0xAB;
inline constexpr std::uint8_t readMessage = 0xAC;
inline constexpr std::uint8_t readDynConfig = 0xAD;
inline constexpr std::uint8_t writeDynConfig = 0xAE;
// Registers and bits.
inline constexpr std::uint8_t gpo = 0x00; // GPO (static; Read Configuration pointer)
inline constexpr std::uint8_t ehCtrlDyn = 0x02;
inline constexpr std::uint8_t mbCtrlDyn = 0x0D; // MB_CTRL_Dyn (dynamic) / MB_MODE (static)
inline constexpr std::uint8_t mbMode = 0x0D;    // MB_MODE (static; bit 0 = FTM allowed)
inline constexpr std::uint8_t fieldOn = 0x04;
inline constexpr std::uint8_t vccOn = 0x08;
inline constexpr std::uint8_t mbEn = 0x01;
inline constexpr std::uint8_t hostPutMsg = 0x02;
inline constexpr std::uint8_t rfPutMsg = 0x04;
inline constexpr std::uint8_t hostMissMsg = 0x10;
inline constexpr std::uint8_t rfMissMsg = 0x20;
// GPO bits: only STICKER firmware 2.0 sets RF_PUT_MSG_EN (GPO 0xD8; 1.4.0 writes 0xC8; ADR-0413).
inline constexpr std::uint8_t gpoRfPutMsgEn = 0x10;
} // namespace st25dv

struct MailboxStats {
    int rfRetries = 0;
    int exchanges = 0;
    int reEnables = 0;
    int staleRepliesDropped = 0;
};

enum class ExchangeFailure : std::uint8_t {
    NoReply,            // no HOST_PUT within the timeout, or the firmware closed the session
    MailboxUnavailable, // MB_EN would not stick
    Link,               // the RF link failed (tag error after the retries, tag lost, reader)
};

struct ExchangeError {
    ExchangeFailure kind = ExchangeFailure::Link;
    Error error;
};

class St25dvMailbox {
public:
    static constexpr int rfAttempts = 6;
    static constexpr std::chrono::milliseconds rfRetryGap{4};
    static constexpr std::chrono::milliseconds powerWindow{1500};
    static constexpr std::chrono::milliseconds enableWindow{1500};
    static constexpr std::chrono::milliseconds powerPoll{50};
    static constexpr std::chrono::milliseconds replyPoll{10};
    static constexpr std::chrono::milliseconds rfPutWait{1000};
    static constexpr std::chrono::milliseconds frameTimeout{200}; // one RF frame on the reader
    // Message sizes: 1..256 B; Read Message chunks of at most 200 B (docs/mailbox.md §2.4).
    static constexpr std::size_t maxMessageLength = 256;
    static constexpr std::size_t maxReadChunk = 200;

    St25dvMailbox(hw::pcsc::ITagLink& link, Clock& clock) noexcept
        : m_link(&link), m_clock(&clock) {}

    // Switches to another link (after the reader re-acquired the tag).
    void setLink(hw::pcsc::ITagLink& link) noexcept { m_link = &link; }
    [[nodiscard]] const MailboxStats& stats() const noexcept { return m_stats; }

    // One ST custom command with the retry; returns the response data after the flags byte.
    [[nodiscard]] Result<std::vector<std::byte>> command(std::uint8_t code,
                                                         std::span<const std::byte> params);
    [[nodiscard]] Result<std::uint8_t> readDyn(std::uint8_t pointer);
    [[nodiscard]] Status writeDyn(std::uint8_t pointer, std::uint8_t value);
    [[nodiscard]] Result<std::uint8_t> readStatic(std::uint8_t pointer);
    [[nodiscard]] Result<std::uint8_t> readCtrl() { return readDyn(st25dv::mbCtrlDyn); }

    // Polls EH_CTRL_Dyn.VCC_ON for up to `window` (read errors ignored).
    [[nodiscard]] bool waitPower(std::chrono::milliseconds window = powerWindow);
    // Sets MB_EN and reads it back for up to `window`.
    [[nodiscard]] bool enable(std::chrono::milliseconds window = enableWindow);
    // Clears MB_EN: ends the firmware session at once.
    [[nodiscard]] Status disable();

    [[nodiscard]] Status writeMessage(std::span<const std::byte> data);
    [[nodiscard]] Result<std::size_t> readMessageLength();
    [[nodiscard]] Result<std::vector<std::byte>> readMessage(std::size_t length);

    // One exchange (docs/mailbox.md §3.1): make the mailbox free and enabled (a stale reply is read
    // and dropped, counted), write `frame`, poll HOST_PUT every replyPoll for up to `timeout`, read
    // the reply. MB_EN = 0 and RF_PUT = 0 while waiting: the firmware closed the session (NoReply).
    // `onSent` is called right after the write.
    [[nodiscard]] std::expected<std::vector<std::byte>, ExchangeError>
    exchange(std::span<const std::byte> frame, std::chrono::milliseconds timeout,
             const std::function<void()>& onSent = {});

private:
    // exchange(): reads the waiting reply (length, then the message).
    [[nodiscard]] Result<std::vector<std::byte>> readReply();
    // exchange(): makes the mailbox enabled and free (stale reply dropped, RF_PUT cleared).
    [[nodiscard]] std::expected<void, ExchangeError> prepareExchange();
    // prepareExchange(): waits up to rfPutWait for a previous RF message to be taken.
    [[nodiscard]] std::expected<void, ExchangeError> waitRfPutCleared(std::uint8_t ctrl);
    // exchange(): polls HOST_PUT every replyPoll for up to `timeout` and reads the reply.
    [[nodiscard]] std::expected<std::vector<std::byte>, ExchangeError>
    awaitReply(std::chrono::milliseconds timeout);

    hw::pcsc::ITagLink* m_link; // non-owning; the reader's current link
    Clock* m_clock;             // non-owning; outlives the mailbox (the session's clock)
    MailboxStats m_stats;
};

} // namespace hwio::sticker
