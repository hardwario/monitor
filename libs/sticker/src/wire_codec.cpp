#include "hwio/sticker/wire_codec.h"

#include "hwio/core/error.h"
#include "hwio/core/result.h"
#include "hwio/crypto/aes_ccm.h"
#include "hwio/crypto/secret_key.h"
#include "hwio/sticker/proto/messages.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <format>
#include <optional>
#include <span>
#include <string_view>
#include <utility>
#include <vector>

namespace hwio::sticker {

namespace {

std::uint32_t readBe32(std::span<const std::byte> data) {
    std::uint32_t value = 0;
    for (std::size_t i = 0; i < 4; ++i) {
        value = (value << 8U) | std::to_integer<std::uint32_t>(data[i]);
    }
    return value;
}

} // namespace

std::string_view channelName(Channel channel) noexcept {
    switch (channel) {
    case Channel::Owner:
        return "owner";
    case Channel::Vendor:
        return "vendor";
    case Channel::Plain:
        return "plain";
    }
    return "unknown";
}

std::array<std::byte, envelopeHeaderSize> envelopeHeader(std::uint32_t serial,
                                                         std::uint32_t counter) noexcept {
    std::array<std::byte, envelopeHeaderSize> header{};
    for (std::size_t i = 0; i < 4; ++i) {
        header.at(i) = static_cast<std::byte>((serial >> (24U - (8U * i))) & 0xFFU);
        header.at(4 + i) = static_cast<std::byte>((counter >> (24U - (8U * i))) & 0xFFU);
    }
    return header;
}

std::array<std::byte, 9> envelopeNonce(std::uint32_t serial, std::uint32_t counter,
                                       std::uint8_t direction) noexcept {
    std::array<std::byte, 9> nonce{};
    const auto header = envelopeHeader(serial, counter);
    std::ranges::copy(header, nonce.begin());
    nonce[8] = std::byte{direction};
    return nonce;
}

std::vector<std::byte> encodePlainFrame(const proto::Command& command) {
    std::vector<std::byte> frame{static_cast<std::byte>(Channel::Plain)};
    const std::vector<std::byte> body = proto::encode(command);
    frame.insert(frame.end(), body.begin(), body.end());
    return frame;
}

std::optional<proto::Response> decodePlainFrame(std::span<const std::byte> reply,
                                                std::uint32_t seq) {
    if (reply.size() < 2 || reply[0] != static_cast<std::byte>(Channel::Plain) ||
        reply[1] != std::byte{protoVersion}) {
        return std::nullopt;
    }
    auto response = proto::decodeResponse(reply.subspan(2));
    if (!response || response->seq != seq) {
        return std::nullopt;
    }
    return std::move(*response);
}

WireCodec::WireCodec(std::uint32_t serial, const crypto::SecretKey& key, Channel channel)
    : m_serial(serial), m_key(key.clone()), m_channel(channel) {}

void WireCodec::resync(std::uint32_t deviceNonce) noexcept {
    if (deviceNonce != 0xFFFFFFFFU && deviceNonce + 1 > m_next) {
        m_next = deviceNonce + 1;
    }
}

void WireCodec::commit(std::uint32_t used) noexcept {
    if (used != 0xFFFFFFFFU && used + 1 > m_next) {
        m_next = used + 1;
    }
}

Result<EncodedFrame> WireCodec::encode(const proto::Command& command) const {
    const std::vector<std::byte> plaintext = proto::encode(command);
    if (plaintext.size() > maxRequestPlaintext) {
        return std::unexpected(
            makeError(ErrorCode::InternalUnexpected,
                      std::format("command plaintext of {} B", plaintext.size())));
    }
    const auto header = envelopeHeader(m_serial, m_next);
    const auto nonce = envelopeNonce(m_serial, m_next, 0);
    auto sealed = crypto::aesCcmSeal(m_key, nonce, header, plaintext);
    if (!sealed) {
        return std::unexpected(std::move(sealed).error());
    }
    EncodedFrame encoded;
    encoded.seq = command.seq;
    encoded.counter = m_next;
    encoded.frame.reserve(1 + header.size() + sealed->size());
    encoded.frame.push_back(static_cast<std::byte>(m_channel));
    encoded.frame.insert(encoded.frame.end(), header.begin(), header.end());
    encoded.frame.insert(encoded.frame.end(), sealed->begin(), sealed->end());
    return encoded;
}

std::optional<proto::Response> WireCodec::decode(std::span<const std::byte> reply,
                                                 const EncodedFrame& sent,
                                                 const proto::CommandBody& command) const {
    if (reply.size() < 1 + envelopeHeaderSize + envelopeTagSize + 1 ||
        reply[0] != static_cast<std::byte>(m_channel)) {
        return std::nullopt;
    }
    const std::span<const std::byte> payload = reply.subspan(1);
    if (readBe32(payload) != m_serial || readBe32(payload.subspan(4)) != sent.counter) {
        return std::nullopt;
    }
    const auto nonce = envelopeNonce(m_serial, sent.counter, 1);
    auto plaintext = crypto::aesCcmOpen(m_key, nonce, payload.first(envelopeHeaderSize),
                                        payload.subspan(envelopeHeaderSize));
    if (!plaintext || plaintext->empty() || plaintext->front() != std::byte{protoVersion}) {
        return std::nullopt;
    }
    auto response = proto::decodeResponse(std::span<const std::byte>(*plaintext).subspan(1));
    if (!response || response->seq != sent.seq ||
        !proto::responseAnswersCommand(response->body, command)) {
        return std::nullopt;
    }
    return std::move(*response);
}

} // namespace hwio::sticker
