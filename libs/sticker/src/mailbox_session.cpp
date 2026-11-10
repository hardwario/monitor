#include "hwio/sticker/mailbox_session.h"

#include "hwio/core/error.h"
#include "hwio/core/log.h"
#include "hwio/core/result.h"
#include "hwio/crypto/secret_key.h"
#include "hwio/hw/pcsc/tag_link.h"
#include "hwio/hw/pcsc/types.h"
#include "hwio/sticker/clock.h"
#include "hwio/sticker/proto/messages.h"
#include "hwio/sticker/st25dv_mailbox.h"
#include "hwio/sticker/wire_codec.h"

#include <QCoreApplication>
#include <QLoggingCategory>
#include <QString>
#include <QtLogging>

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <expected>
#include <format>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <variant>

namespace hwio::sticker {

namespace {

using namespace std::chrono_literals;

template <class... Ts> struct Overloaded : Ts... {
    using Ts::operator()...;
};

QString q(const std::string& text) { return QString::fromStdString(text); }

std::unexpected<Error> rejected(const std::string& detail) {
    return std::unexpected(makeError(ErrorCode::StickerRejected, detail));
}

} // namespace

bool commandRestartsDevice(const proto::CommandBody& body) {
    return std::visit(Overloaded{[](const proto::SettingsSave&) { return true; },
                                 [](const proto::Reboot&) { return true; },
                                 [](const proto::DeviceReset&) { return true; },
                                 [](const proto::FactoryReset&) { return true; },
                                 [](const proto::LrwReset&) { return true; },
                                 [](const proto::EnterCalibration&) { return true; },
                                 [](const proto::SetSecretKey&) { return true; },
                                 [](const proto::ClaimActive&) { return true; },
                                 [](const proto::VendorReset&) { return true; },
                                 [](const proto::SetParam& p) { return p.save.value_or(false); },
                                 [](const auto&) { return false; }},
                      body);
}

bool commandIsReadOnly(const proto::CommandBody& body) {
    return std::visit(Overloaded{[](const proto::GetInfo&) { return true; },
                                 [](const proto::GetConfig&) { return true; },
                                 [](const proto::GetParam&) { return true; },
                                 [](const proto::GetSettings&) { return true; },
                                 [](const proto::GetRadioState&) { return true; },
                                 [](const proto::ReqHistoryPage&) { return true; },
                                 [](const proto::W1ScanCommand&) { return true; },
                                 [](const auto&) { return false; }},
                      body);
}

bool responseIsStreamBusy(const proto::Response& response) noexcept {
    const auto* error = std::get_if<proto::DeviceError>(&response.body);
    return error != nullptr && error->code == proto::DeviceErrorCode::NotReady &&
           error->detail.empty();
}

MailboxSession::MailboxSession(hw::pcsc::ITagLinkProvider& links, Clock& clock,
                               SessionTimings timings)
    : m_links(links), m_clock(clock), m_timings(std::move(timings)) {}

MailboxSession::~MailboxSession() { finish(); }

void MailboxSession::setState(SessionState state) {
    if (m_state == state) {
        return;
    }
    m_state = state;
    if (m_onStateChanged) {
        m_onStateChanged(state);
    }
}

void MailboxSession::setStateChangedHandler(std::function<void(SessionState)> handler) {
    m_onStateChanged = std::move(handler);
}

std::optional<MailboxStats> MailboxSession::stats() const {
    if (!m_mailbox) {
        return std::nullopt;
    }
    return m_mailbox->stats();
}

std::uint32_t MailboxSession::nextSeq() noexcept {
    m_seq = (m_seq + 1) & 0xFFFFU;
    if (m_seq == 0) {
        m_seq = 1;
    }
    return m_seq;
}

std::uint32_t MailboxSession::nextPlainSeq() noexcept {
    m_plainSeq = (m_plainSeq + 1) & 0xFFFFU;
    if (m_plainSeq == 0) {
        m_plainSeq = 1;
    }
    return m_plainSeq;
}

void MailboxSession::noteHighWater(std::uint32_t nonce) noexcept {
    m_highWater = std::max(m_highWater, nonce);
}

std::chrono::milliseconds MailboxSession::timeoutFor(const proto::CommandBody& body) const {
    if (std::holds_alternative<proto::Sample>(body) ||
        std::holds_alternative<proto::W1ScanCommand>(body)) {
        return m_timings.sampleTimeout;
    }
    if (std::holds_alternative<proto::ReqHistoryPage>(body)) {
        return m_timings.historyTimeout;
    }
    return m_timings.replyTimeout;
}

Result<proto::BasicInfo> MailboxSession::open(std::chrono::milliseconds tagWait) {
    if (m_state == SessionState::Ended) {
        m_state = SessionState::Idle;
    }
    auto link = m_links.acquire(tagWait);
    if (!link) {
        return std::unexpected(std::move(link).error());
    }
    m_link = *link;
    m_mailbox = std::make_unique<St25dvMailbox>(*m_link, m_clock);
    auto basic = bootstrap(St25dvMailbox::powerWindow);
    if (!basic) {
        m_mailbox.reset();
        m_link = nullptr;
        m_links.release(hw::pcsc::Disposition::Leave);
        setState(SessionState::Idle);
    }
    return basic;
}

Result<std::optional<proto::BasicInfo>> MailboxSession::refreshBasicInfo() {
    for (int attempt = 0; attempt < plainAttempts; ++attempt) {
        const proto::Command command{.seq = nextPlainSeq(), .body = proto::GetBasicInfo{}};
        auto reply = m_mailbox->exchange(encodePlainFrame(command), m_timings.replyTimeout);
        if (!reply) {
            if (reply.error().kind == ExchangeFailure::NoReply) {
                continue;
            }
            return std::unexpected(std::move(reply).error().error);
        }
        const std::optional<proto::Response> response = decodePlainFrame(*reply, command.seq);
        if (!response) {
            continue;
        }
        if (const auto* basic = std::get_if<proto::BasicInfo>(&response->body)) {
            m_basic = *basic;
            noteHighWater(basic->nonceCounter);
            return std::optional<proto::BasicInfo>(*basic);
        }
        return std::optional<proto::BasicInfo>{};
    }
    return std::optional<proto::BasicInfo>{};
}

Result<proto::BasicInfo> MailboxSession::bootstrap(std::chrono::milliseconds powerWindow) {
    setState(SessionState::Bootstrapping);
    const auto started = m_clock.now();
    if (!m_mailbox->waitPower(powerWindow)) {
        if (m_clock.stopRequested()) {
            return std::unexpected(makeError(ErrorCode::Cancelled, "stopped"));
        }
        return std::unexpected(makeError(ErrorCode::StickerNoPower, "VCC_ON stayed 0"));
    }
    if (!m_mailbox->enable()) {
        std::string detail = "MB_EN did not stick";
        if (auto mode = m_mailbox->readStatic(st25dv::mbCtrlDyn)) {
            detail += std::format(" (MB_MODE 0x{:02X})", *mode);
        }
        return std::unexpected(makeError(ErrorCode::StickerLegacyFirmware, detail));
    }
    auto basic = refreshBasicInfo();
    if (!basic) {
        return std::unexpected(std::move(basic).error());
    }
    if (!*basic) {
        return std::unexpected(
            makeError(ErrorCode::StickerLegacyFirmware, "no get_basic_info reply"));
    }
    const proto::BasicInfo& info = **basic;
    if (std::ranges::find(m_timings.configVersions, info.configVersion) ==
        m_timings.configVersions.end()) {
        Error error = makeError(
            ErrorCode::StickerUnsupportedConfigVersion,
            std::format("configuration version {}; supported {}", info.configVersion,
                        m_timings.configVersions.empty() ? 0U : m_timings.configVersions.front()));
        error.cause =
            QCoreApplication::translate(
                "hwio::sticker",
                "The STICKER uses configuration version %1; HARDWARIO Monitor supports %2.")
                .arg(info.configVersion)
                .arg(m_timings.configVersions.empty() ? 0U : m_timings.configVersions.front())
                .toStdString();
        return std::unexpected(std::move(error));
    }
    if (m_serial && *m_serial != info.serialNumber) {
        return std::unexpected(makeError(
            ErrorCode::NfcTagLost,
            std::format("another STICKER ({}) was placed on the reader", info.serialNumber)));
    }
    m_serial = info.serialNumber;
    m_lastServed = m_clock.now();
    qCDebug(log::lcSticker).noquote()
        << "bootstrap" << info.serialNumber << "nonce" << info.nonceCounter << "config"
        << info.configVersion
        << q(std::format("fw {}.{}.{}", info.fwMajor, info.fwMinor, info.fwPatch)) << "in"
        << std::chrono::duration_cast<std::chrono::milliseconds>(m_clock.now() - started).count()
        << "ms";
    setState(SessionState::Ready);
    return info;
}

Status MailboxSession::reacquire() {
    m_mailbox.reset();
    m_link = nullptr;
    m_links.release(hw::pcsc::Disposition::Leave);
    auto link = m_links.acquire(m_timings.tagRedetect);
    if (!link) {
        if (link.error().code == ErrorCode::NfcNoTag) {
            return std::unexpected(makeError(ErrorCode::NfcTagLost, link.error().detail));
        }
        return std::unexpected(std::move(link).error());
    }
    m_link = *link;
    m_mailbox = std::make_unique<St25dvMailbox>(*m_link, m_clock);
    auto basic = bootstrap(St25dvMailbox::powerWindow);
    if (!basic) {
        return std::unexpected(std::move(basic).error());
    }
    return {};
}

Status MailboxSession::cycleFieldAndBootstrap() {
    if (m_link != nullptr) {
        if (auto cycled = m_link->cycleField(m_timings.fieldCycleOff); cycled) {
            auto basic = bootstrap(St25dvMailbox::powerWindow);
            if (basic) {
                return {};
            }
            if (basic.error().code != ErrorCode::NfcTagLost &&
                basic.error().code != ErrorCode::NfcReaderFailed) {
                return std::unexpected(std::move(basic).error());
            }
        }
    }
    return reacquire();
}

Status MailboxSession::ensureReady() {
    if (m_restartPending) {
        if (auto back = awaitRestart(); !back) {
            return std::unexpected(std::move(back).error());
        }
    }
    if (!m_mailbox) {
        return std::unexpected(makeError(ErrorCode::NfcTagLost, "the session is not open"));
    }
    if (m_clock.now() - m_lastServed > m_timings.proactiveCycleAfter) {
        qCDebug(log::lcSticker) << "proactive field cycle (no served reply for"
                                << m_timings.proactiveCycleAfter.count() << "ms)";
        if (auto cycled = cycleFieldAndBootstrap(); !cycled) {
            return cycled;
        }
    }
    return {};
}

Result<proto::Response> MailboxSession::plain(const proto::CommandBody& body) {
    if (auto ready = ensureReady(); !ready) {
        return std::unexpected(std::move(ready).error());
    }
    setState(SessionState::Exchanging);
    for (int attempt = 0; attempt < plainAttempts; ++attempt) {
        const proto::Command command{.seq = nextPlainSeq(), .body = body};
        auto reply = m_mailbox->exchange(encodePlainFrame(command), timeoutFor(body));
        if (!reply) {
            if (reply.error().kind == ExchangeFailure::NoReply) {
                continue;
            }
            setState(SessionState::Ready);
            return std::unexpected(std::move(reply).error().error);
        }
        if (std::optional<proto::Response> response = decodePlainFrame(*reply, command.seq)) {
            if (const auto* basic = std::get_if<proto::BasicInfo>(&response->body)) {
                m_basic = *basic;
                noteHighWater(basic->nonceCounter);
            }
            setState(SessionState::Ready);
            return std::move(*response);
        }
    }
    setState(SessionState::Ready);
    return std::unexpected(makeError(ErrorCode::StickerNoReply, "plain channel"));
}

WireCodec& MailboxSession::codecFor(Channel channel, const crypto::SecretKey& key) {
    auto& codec = m_codecs[channel];
    // A codec per channel; a new key (key change, previous-key fallback) starts a new codec. The
    // counter is the device's, shared by both channels (resync from the session high-water).
    if (!codec || codec->serial() != m_serial.value_or(0) || !codec->keyEquals(key)) {
        codec = std::make_unique<WireCodec>(m_serial.value_or(0), key, channel);
    }
    codec->resync(m_highWater);
    return *codec;
}

void MailboxSession::restartOutcomeUnknown(const proto::CommandBody& body, Attempt& attempt) {
    m_restartPending = true;
    attempt.verdict = Verdict::Unknown;
    attempt.error = makeError(ErrorCode::StickerOutcomeUnknown,
                              std::format("no Ack to {}", proto::commandName(body)));
}

void MailboxSession::acceptResponse(WireCodec& codec, std::uint32_t counter, bool restarts,
                                    proto::Response response, Attempt& attempt) {
    codec.commit(counter);
    noteHighWater(counter);
    m_lastServed = m_clock.now();
    if (restarts && !std::holds_alternative<proto::DeviceError>(response.body)) {
        m_restartPending = true;
        // The LED result shows at once.
        if (auto disabled = m_mailbox->disable(); !disabled) {
            qCDebug(log::lcSticker) << "MB_EN clear failed (tag gone?)";
        }
        setState(SessionState::RebootWait);
    }
    attempt.response = std::move(response);
}

MailboxSession::AfterFailure MailboxSession::exchangeFailed(ExchangeError failure, bool restarts,
                                                            bool allowRecovery,
                                                            std::uint32_t counter,
                                                            const proto::CommandBody& body,
                                                            Attempt& attempt) {
    switch (failure.kind) {
    case ExchangeFailure::NoReply:
        if (restarts) {
            // The command may have run and restarted the device before we read the Ack.
            restartOutcomeUnknown(body, attempt);
            return AfterFailure::Final;
        }
        return AfterFailure::SendAgain;
    case ExchangeFailure::MailboxUnavailable:
        // The frame was not written: recover (field cycle, re-bootstrap) and encode again.
        if (!allowRecovery) {
            attempt.error = std::move(failure.error);
        } else if (auto recovered = cycleFieldAndBootstrap(); !recovered) {
            attempt.error = std::move(recovered).error();
        } else {
            attempt.retryFresh = true;
        }
        return AfterFailure::Final;
    case ExchangeFailure::Link:
        if (failure.error.code == ErrorCode::Cancelled || !allowRecovery) {
            attempt.error = std::move(failure.error);
            return AfterFailure::Final;
        }
        // One re-acquire; whether the frame arrived is decided by the device nonce.
        if (auto reacquired = reacquire(); !reacquired) {
            attempt.error = std::move(reacquired).error();
            return AfterFailure::Final;
        }
        if (m_basic && m_basic->nonceCounter < counter) {
            attempt.retryFresh = true; // never consumed: safe to send again
            return AfterFailure::Final;
        }
        return AfterFailure::Verdict;
    }
    return AfterFailure::SendAgain;
}

void MailboxSession::settleVerdict(WireCodec& codec, std::uint32_t counter, Attempt& attempt) {
    // docs/mailbox.md §7: ask the device how far its nonce got.
    auto basic = refreshBasicInfo();
    if (!basic || !*basic) {
        attempt.verdict = Verdict::Unknown;
    } else if ((*basic)->nonceCounter >= counter) {
        attempt.verdict = Verdict::Executed;
        codec.commit(counter); // consumed on the device even without a reply
    } else {
        attempt.verdict = Verdict::Rejected;
    }
}

MailboxSession::Attempt MailboxSession::encryptedOnce(Channel channel, const crypto::SecretKey& key,
                                                      const proto::CommandBody& body,
                                                      bool allowRecovery) {
    Attempt attempt;
    WireCodec& codec = codecFor(channel, key);
    const proto::Command command{.seq = nextSeq(), .body = body};
    auto encoded = codec.encode(command);
    if (!encoded) {
        attempt.error = std::move(encoded).error();
        return attempt;
    }
    attempt.counter = encoded->counter;
    const bool restarts = commandRestartsDevice(body);
    const int sends = channel == Channel::Owner ? 2 : 1;
    for (int send = 0; send < sends; ++send) {
        auto reply = m_mailbox->exchange(encoded->frame, timeoutFor(body));
        if (reply) {
            if (std::optional<proto::Response> response = codec.decode(*reply, *encoded, body)) {
                acceptResponse(codec, encoded->counter, restarts, std::move(*response), attempt);
                return attempt;
            }
            continue; // an undecodable reply counts as no reply
        }
        const AfterFailure next = exchangeFailed(std::move(reply).error(), restarts, allowRecovery,
                                                 encoded->counter, body, attempt);
        if (next == AfterFailure::Final) {
            return attempt;
        }
        if (next == AfterFailure::Verdict) {
            break;
        }
    }
    if (restarts) {
        restartOutcomeUnknown(body, attempt);
        return attempt;
    }
    settleVerdict(codec, encoded->counter, attempt);
    qCDebug(log::lcSticker).noquote()
        << "no reply" << q(std::string(channelName(channel))) << "seq" << command.seq << "counter"
        << encoded->counter << "verdict" << static_cast<int>(attempt.verdict);
    return attempt;
}

Result<proto::Response> MailboxSession::unanswered(Channel channel, const proto::CommandBody& body,
                                                   const Attempt& attempt) const {
    switch (attempt.verdict) {
    case Verdict::Rejected:
        return rejected(std::format("{} channel, counter {}, device nonce {}", channelName(channel),
                                    attempt.counter, m_basic ? m_basic->nonceCounter : 0U));
    case Verdict::Executed:
        return std::unexpected(
            makeError(ErrorCode::StickerOutcomeUnknown,
                      std::format("{} ran (device nonce moved) but the reply was lost",
                                  proto::commandName(body))));
    case Verdict::Unknown:
        return std::unexpected(
            makeError(ErrorCode::StickerNoReply, std::string(proto::commandName(body))));
    case Verdict::None:
        break;
    }
    return std::unexpected(makeError(ErrorCode::StickerNoReply, "no reply"));
}

Result<proto::Response> MailboxSession::encrypted(Channel channel, const crypto::SecretKey& key,
                                                  const proto::CommandBody& body) {
    if (auto ready = ensureReady(); !ready) {
        return std::unexpected(std::move(ready).error());
    }
    setState(SessionState::Exchanging);
    const bool readOnly = channel == Channel::Owner && commandIsReadOnly(body);
    int lost = 0;
    int busy = 0;
    bool recovered = false;
    const auto done = [this](Result<proto::Response> result) {
        if (m_state == SessionState::Exchanging) {
            setState(SessionState::Ready);
        }
        return result;
    };
    while (true) {
        Attempt attempt = encryptedOnce(channel, key, body, !recovered);
        if (attempt.retryFresh) {
            recovered = true;
            continue;
        }
        if (attempt.response) {
            if (readOnly && responseIsStreamBusy(*attempt.response) && busy < busyRetries) {
                ++busy;
                qCDebug(log::lcSticker) << "device busy with a paged answer; asking again";
                if (!m_clock.sleepFor(busyBackoff)) {
                    return done(std::unexpected(makeError(ErrorCode::Cancelled, "stopped")));
                }
                continue;
            }
            return done(std::move(*attempt.response));
        }
        if (attempt.error) { // an error, or a restarting command without an Ack
            return done(std::unexpected(std::move(*attempt.error)));
        }
        const bool replyLost =
            attempt.verdict == Verdict::Executed || attempt.verdict == Verdict::Unknown;
        if (replyLost && readOnly && lost < lostReplyRetries) {
            ++lost;
            qCDebug(log::lcSticker) << "lost reply to a read; asking again";
            continue;
        }
        return done(unanswered(channel, body, attempt));
    }
}

void MailboxSession::reconnectAfterRestart(Error& last) {
    if (m_link != nullptr) {
        if (auto cycled = m_link->cycleField(m_timings.fieldCycleOff); !cycled) {
            last = std::move(cycled).error();
            m_mailbox.reset();
            m_link = nullptr;
        }
    }
    if (m_link == nullptr) {
        m_links.release(hw::pcsc::Disposition::Leave);
        if (auto link = m_links.acquire(std::chrono::milliseconds(1000)); link) {
            m_link = *link;
            m_mailbox = std::make_unique<St25dvMailbox>(*m_link, m_clock);
        } else {
            last = std::move(link).error();
        }
    }
}

Result<proto::BasicInfo> MailboxSession::awaitRestart() {
    setState(SessionState::RebootWait);
    const auto deadline = m_clock.now() + m_timings.rebootWait;
    Error last = makeError(ErrorCode::StickerNoPower, "the device did not come back");
    while (true) {
        reconnectAfterRestart(last);
        if (m_mailbox) {
            auto basic = bootstrap(St25dvMailbox::powerWindow);
            if (basic) {
                m_restartPending = false;
                return basic;
            }
            last = std::move(basic).error();
            if (last.code == ErrorCode::StickerUnsupportedConfigVersion ||
                last.code == ErrorCode::Cancelled ||
                (last.code == ErrorCode::NfcTagLost && last.detail.starts_with("another"))) {
                setState(SessionState::Ready);
                return std::unexpected(std::move(last));
            }
        }
        if (m_clock.now() >= deadline || !m_clock.sleepFor(m_timings.rebootAttemptGap)) {
            break;
        }
    }
    m_restartPending = false;
    setState(m_mailbox ? SessionState::Ready : SessionState::Ended);
    Error error = makeError(ErrorCode::StickerNoPower,
                            std::format("not back within {} s after the restart ({})",
                                        m_timings.rebootWait.count() / 1000, last.detail));
    return std::unexpected(std::move(error));
}

void MailboxSession::finish() noexcept {
    if (m_mailbox) {
        if (auto disabled = m_mailbox->disable(); !disabled) {
            qCDebug(log::lcSticker) << "MB_EN clear failed (tag gone?)";
        }
        m_mailbox.reset();
        m_link = nullptr;
        m_links.release(hw::pcsc::Disposition::Leave);
    }
    if (m_state != SessionState::Ended) {
        m_state = SessionState::Ended;
        if (m_onStateChanged) {
            try {
                m_onStateChanged(SessionState::Ended);
            } catch (...) { // NOLINT(bugprone-empty-catch): finish() must not throw (destructor)
            }
        }
    }
}

} // namespace hwio::sticker
