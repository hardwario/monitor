#pragma once

// ChannelFrame and WireCodec - mailbox message framing and the AES-CCM envelope with counter
// bookkeeping (plan 0041 "Framing, envelope and counters"; Manager sticker_cipher.dart, docs
// mailbox.md §4-§5).
//
//   message   = [channel][payload]; 0x01 owner (secret key), 0x02 vendor (vendor token), 0x03 plain
//   plain     : request = Command; reply = 0x03 0x01 Response
//   encrypted : payload = serial BE32 ‖ counter BE32 ‖ CCM(plaintext) ‖ tag16
//               nonce = serial ‖ counter ‖ dir (0 request, 1 reply; not transmitted), AAD = header
//               request plaintext = Command; reply plaintext = 0x01 ‖ Response; the reply reuses
//               the request counter.
//
// Counters move forward only: resync(nonce) sets next = max(next, nonce + 1); commit(used) sets
// next = used + 1 after an accepted reply or a proven execution. Not thread-safe.

#include "hwio/core/result.h"
#include "hwio/crypto/secret_key.h"
#include "hwio/sticker/proto/messages.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

namespace hwio::sticker {

enum class Channel : std::uint8_t {
    Owner = 0x01,
    Vendor = 0x02,
    Plain = 0x03,
};

[[nodiscard]] std::string_view channelName(Channel channel) noexcept; // "owner", "vendor", "plain"

inline constexpr std::uint8_t protoVersion = 0x01;   // APP_PROTO_VERSION
inline constexpr std::size_t envelopeHeaderSize = 8; // serial ‖ counter
inline constexpr std::size_t envelopeTagSize = 16;
// Largest Command plaintext in one mailbox message: 256 - channel - header - tag (plan 0041).
inline constexpr std::size_t maxRequestPlaintext = 231;

// The plain-channel message of `command` (seq must be set).
[[nodiscard]] std::vector<std::byte> encodePlainFrame(const proto::Command& command);
// The Response of a plain-channel reply: channel 0x03, version 0x01, seq `seq`; nullopt otherwise.
[[nodiscard]] std::optional<proto::Response> decodePlainFrame(std::span<const std::byte> reply,
                                                              std::uint32_t seq);

struct EncodedFrame {
    std::uint32_t seq = 0;
    std::uint32_t counter = 0;
    std::vector<std::byte> frame; // with the channel byte
};

class WireCodec {
public:
    // `key` is cloned; `channel` is Owner or Vendor.
    WireCodec(std::uint32_t serial, const crypto::SecretKey& key, Channel channel);

    [[nodiscard]] Channel channel() const noexcept { return m_channel; }
    [[nodiscard]] std::uint32_t serial() const noexcept { return m_serial; }
    [[nodiscard]] std::uint32_t nextCounter() const noexcept { return m_next; }
    [[nodiscard]] bool keyEquals(const crypto::SecretKey& key) const noexcept {
        return m_key.equals(key);
    }

    // next = max(next, deviceNonce + 1).
    void resync(std::uint32_t deviceNonce) noexcept;
    // next = max(next, used + 1).
    void commit(std::uint32_t used) noexcept;

    // Encrypts `command` with the next counter (not consumed until commit). Error: errors of
    // aesCcmSeal, internal.unexpected (plaintext over maxRequestPlaintext).
    [[nodiscard]] Result<EncodedFrame> encode(const proto::Command& command) const;
    // The Response of a reply to `sent`: channel and header (serial, counter) match, CCM opens with
    // dir 1, version byte 1, seq matches and the body answers `command`; nullopt otherwise.
    [[nodiscard]] std::optional<proto::Response> decode(std::span<const std::byte> reply,
                                                        const EncodedFrame& sent,
                                                        const proto::CommandBody& command) const;

private:
    std::uint32_t m_serial;
    crypto::SecretKey m_key;
    Channel m_channel;
    std::uint32_t m_next = 1;
};

// The 9-byte nonce serial ‖ counter ‖ dir.
[[nodiscard]] std::array<std::byte, 9> envelopeNonce(std::uint32_t serial, std::uint32_t counter,
                                                     std::uint8_t direction) noexcept;
// The 8-byte header serial ‖ counter (big endian).
[[nodiscard]] std::array<std::byte, envelopeHeaderSize>
envelopeHeader(std::uint32_t serial, std::uint32_t counter) noexcept;

} // namespace hwio::sticker
