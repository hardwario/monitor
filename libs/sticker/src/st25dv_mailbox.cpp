#include "hwio/sticker/st25dv_mailbox.h"

#include "hwio/core/error.h"
#include "hwio/core/result.h"
#include "hwio/hw/pcsc/tag_link.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <format>
#include <functional>
#include <span>
#include <utility>
#include <vector>

namespace hwio::sticker {

namespace {

constexpr std::byte requestFlags{0x02}; // high data rate, non-addressed
constexpr std::byte icMfgCode{0x02};    // STMicroelectronics

std::unexpected<ExchangeError> exchangeError(ExchangeFailure kind, Error error) {
    return std::unexpected(ExchangeError{.kind = kind, .error = std::move(error)});
}

} // namespace

Result<std::vector<std::byte>> St25dvMailbox::command(std::uint8_t code,
                                                      std::span<const std::byte> params) {
    std::vector<std::byte> frame{requestFlags, std::byte{code}, icMfgCode};
    frame.insert(frame.end(), params.begin(), params.end());
    Error last = makeError(ErrorCode::NfcTagLost, "no attempt");
    for (int attempt = 0; attempt < rfAttempts; ++attempt) {
        auto response = m_link->transceive(frame, frameTimeout);
        if (response) {
            if (!response->empty() && (std::to_integer<unsigned>((*response)[0]) & 1U) == 0) {
                return std::vector<std::byte>(response->begin() + 1, response->end());
            }
            const unsigned tagCode =
                response->size() > 1 ? std::to_integer<unsigned>((*response)[1]) : 0U;
            last = makeError(ErrorCode::NfcTagLost,
                             std::format("tag error 0x{:02X} on command 0x{:02X}", tagCode, code));
        } else {
            last = std::move(response).error();
            if (last.code != ErrorCode::NfcTagLost && last.code != ErrorCode::NfcReaderFailed) {
                return std::unexpected(std::move(last)); // cancelled, reader gone, ...
            }
        }
        ++m_stats.rfRetries;
        if (!m_clock->sleepFor(rfRetryGap)) {
            return std::unexpected(makeError(ErrorCode::Cancelled, "stopped"));
        }
    }
    return std::unexpected(std::move(last));
}

Result<std::uint8_t> St25dvMailbox::readDyn(std::uint8_t pointer) {
    const std::array params{std::byte{pointer}};
    auto data = command(st25dv::readDynConfig, params);
    if (!data) {
        return std::unexpected(std::move(data).error());
    }
    if (data->empty()) {
        return std::unexpected(makeError(ErrorCode::NfcTagLost, "empty register read"));
    }
    return std::to_integer<std::uint8_t>(data->front());
}

Status St25dvMailbox::writeDyn(std::uint8_t pointer, std::uint8_t value) {
    const std::array params{std::byte{pointer}, std::byte{value}};
    auto data = command(st25dv::writeDynConfig, params);
    if (!data) {
        return std::unexpected(std::move(data).error());
    }
    return {};
}

Result<std::uint8_t> St25dvMailbox::readStatic(std::uint8_t pointer) {
    const std::array params{std::byte{pointer}};
    auto data = command(st25dv::readConfig, params);
    if (!data) {
        return std::unexpected(std::move(data).error());
    }
    if (data->empty()) {
        return std::unexpected(makeError(ErrorCode::NfcTagLost, "empty register read"));
    }
    return std::to_integer<std::uint8_t>(data->front());
}

bool St25dvMailbox::waitPower(std::chrono::milliseconds window) {
    const auto end = m_clock->now() + window;
    while (true) {
        if (auto eh = readDyn(st25dv::ehCtrlDyn); eh && (*eh & st25dv::vccOn) != 0) {
            return true;
        }
        if (m_clock->now() >= end || !m_clock->sleepFor(powerPoll)) {
            return false;
        }
    }
}

bool St25dvMailbox::enable(std::chrono::milliseconds window) {
    const auto end = m_clock->now() + window;
    while (true) {
        if (writeDyn(st25dv::mbCtrlDyn, st25dv::mbEn)) {
            if (auto ctrl = readCtrl(); ctrl && (*ctrl & st25dv::mbEn) != 0) {
                return true;
            }
        }
        if (m_clock->now() >= end || !m_clock->sleepFor(powerPoll)) {
            return false;
        }
    }
}

Status St25dvMailbox::disable() { return writeDyn(st25dv::mbCtrlDyn, 0x00); }

Status St25dvMailbox::writeMessage(std::span<const std::byte> data) {
    if (data.empty() || data.size() > maxMessageLength) {
        return std::unexpected(makeError(ErrorCode::InternalUnexpected,
                                         std::format("mailbox message of {} B", data.size())));
    }
    std::vector<std::byte> params{static_cast<std::byte>(data.size() - 1)};
    params.insert(params.end(), data.begin(), data.end());
    auto written = command(st25dv::writeMessage, params);
    if (!written) {
        return std::unexpected(std::move(written).error());
    }
    return {};
}

Result<std::size_t> St25dvMailbox::readMessageLength() {
    auto data = command(st25dv::readMessageLength, {});
    if (!data) {
        return std::unexpected(std::move(data).error());
    }
    if (data->empty()) {
        return std::unexpected(makeError(ErrorCode::NfcTagLost, "empty message length"));
    }
    return std::to_integer<std::size_t>(data->front()) + 1;
}

Result<std::vector<std::byte>> St25dvMailbox::readMessage(std::size_t length) {
    std::vector<std::byte> out;
    out.reserve(length);
    std::size_t offset = 0;
    while (offset < length) {
        const std::size_t n = std::min(length - offset, maxReadChunk);
        const std::array params{static_cast<std::byte>(offset), static_cast<std::byte>(n - 1)};
        auto chunk = command(st25dv::readMessage, params);
        if (!chunk) {
            return std::unexpected(std::move(chunk).error());
        }
        if (chunk->size() < n) {
            return std::unexpected(
                makeError(ErrorCode::NfcTagLost,
                          std::format("short mailbox read ({} of {} B)", chunk->size(), n)));
        }
        out.insert(out.end(), chunk->begin(), chunk->begin() + static_cast<std::ptrdiff_t>(n));
        offset += n;
    }
    return out;
}

Result<std::vector<std::byte>> St25dvMailbox::readReply() {
    auto length = readMessageLength();
    if (!length) {
        return std::unexpected(std::move(length).error());
    }
    return readMessage(*length);
}

std::expected<void, ExchangeError> St25dvMailbox::waitRfPutCleared(std::uint8_t ctrl) {
    if ((ctrl & st25dv::rfPutMsg) == 0) {
        return {};
    }
    const auto end = m_clock->now() + rfPutWait;
    while ((ctrl & st25dv::rfPutMsg) != 0 && m_clock->now() < end) {
        if (!m_clock->sleepFor(replyPoll)) {
            return exchangeError(ExchangeFailure::Link, makeError(ErrorCode::Cancelled, "stopped"));
        }
        auto next = readCtrl();
        if (!next) {
            return exchangeError(ExchangeFailure::Link, std::move(next).error());
        }
        ctrl = *next;
    }
    return {};
}

std::expected<void, ExchangeError> St25dvMailbox::prepareExchange() {
    auto ctrl = readCtrl();
    if (!ctrl) {
        return exchangeError(ExchangeFailure::Link, std::move(ctrl).error());
    }
    if ((*ctrl & st25dv::mbEn) == 0) {
        ++m_stats.reEnables;
        if (!enable()) {
            return exchangeError(
                ExchangeFailure::MailboxUnavailable,
                makeError(ErrorCode::StickerLegacyFirmware, "MB_EN did not stick"));
        }
        ctrl = readCtrl();
        if (!ctrl) {
            return exchangeError(ExchangeFailure::Link, std::move(ctrl).error());
        }
    }
    if ((*ctrl & st25dv::hostPutMsg) != 0) {
        ++m_stats.staleRepliesDropped;
        if (auto stale = readReply(); !stale) {
            return exchangeError(ExchangeFailure::Link, std::move(stale).error());
        }
        ctrl = readCtrl();
        if (!ctrl) {
            return exchangeError(ExchangeFailure::Link, std::move(ctrl).error());
        }
    }
    return waitRfPutCleared(*ctrl);
}

std::expected<std::vector<std::byte>, ExchangeError>
St25dvMailbox::awaitReply(std::chrono::milliseconds timeout) {
    const auto end = m_clock->now() + timeout;
    while (true) {
        if (!m_clock->sleepFor(replyPoll)) {
            return exchangeError(ExchangeFailure::Link, makeError(ErrorCode::Cancelled, "stopped"));
        }
        auto c = readCtrl();
        if (!c) {
            if (m_clock->now() >= end) {
                return exchangeError(ExchangeFailure::Link, std::move(c).error());
            }
            continue;
        }
        if ((*c & st25dv::hostPutMsg) != 0) {
            auto reply = readReply();
            if (!reply) {
                return exchangeError(ExchangeFailure::Link, std::move(reply).error());
            }
            return std::move(*reply);
        }
        if ((*c & st25dv::mbEn) == 0 && (*c & st25dv::rfPutMsg) == 0) {
            // The firmware closed the session without replying (deferred action, or a frame it
            // could not authenticate).
            return exchangeError(
                ExchangeFailure::NoReply,
                makeError(ErrorCode::StickerNoReply, "session closed by the device"));
        }
        if (m_clock->now() >= end) {
            return exchangeError(ExchangeFailure::NoReply,
                                 makeError(ErrorCode::StickerNoReply,
                                           std::format("no reply within {} ms", timeout.count())));
        }
    }
}

std::expected<std::vector<std::byte>, ExchangeError>
St25dvMailbox::exchange(std::span<const std::byte> frame, std::chrono::milliseconds timeout,
                        const std::function<void()>& onSent) {
    if (auto prepared = prepareExchange(); !prepared) {
        return std::unexpected(std::move(prepared).error());
    }
    ++m_stats.exchanges;
    if (auto written = writeMessage(frame); !written) {
        return exchangeError(ExchangeFailure::Link, std::move(written).error());
    }
    if (onSent) {
        onSent();
    }
    return awaitReply(timeout);
}

} // namespace hwio::sticker
