#include "hwio/hw/pcsc/iso15693_link.h"

#include "hwio/core/error.h"
#include "hwio/core/log.h"
#include "hwio/core/result.h"
#include "hwio/hw/pcsc/pcsc_api.h"
#include "hwio/hw/pcsc/reader_quirks.h"
#include "hwio/hw/pcsc/types.h"
#include "stop_wait.h"

#include <QLoggingCategory>
#include <QString>
#include <QtLogging>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <format>
#include <optional>
#include <span>
#include <stop_token>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace hwio::hw::pcsc {

namespace {

// PC/SC 2.02 Part 3 transparent exchange: INS C2, P2 = function.
constexpr std::byte p2ManageSession{0x00};
constexpr std::byte p2TransparentExchange{0x01};
constexpr std::byte p2SwitchProtocol{0x02};

// Data objects (tags).
constexpr std::byte tagStatus{0xC0};
constexpr std::byte tagStartSession{0x81};
constexpr std::byte tagEndSession{0x82};
constexpr std::byte tagRfOff{0x83};
constexpr std::byte tagRfOn{0x84};
constexpr std::byte tagSwitchProtocol{0x8F};
constexpr std::byte tagTransceive{0x95};
constexpr std::byte tagResponse{0x97};

std::string hex(std::span<const std::byte> bytes) {
    std::string text;
    for (const std::byte b : bytes) {
        text += std::format("{:02X}", std::to_integer<unsigned>(b));
    }
    return text;
}

void appendLength(std::vector<std::byte>& out, std::size_t length) {
    if (length < 0x80) {
        out.push_back(static_cast<std::byte>(length));
    } else if (length <= 0xFF) {
        out.push_back(std::byte{0x81});
        out.push_back(static_cast<std::byte>(length));
    } else {
        out.push_back(std::byte{0x82});
        out.push_back(static_cast<std::byte>(length >> 8U));
        out.push_back(static_cast<std::byte>(length & 0xFFU));
    }
}

void appendObject(std::vector<std::byte>& out, std::byte tag, std::span<const std::byte> value) {
    out.push_back(tag);
    appendLength(out, value.size());
    out.insert(out.end(), value.begin(), value.end());
}

// CLA FF INS C2 P1 00 P2; Lc short (≤ 255 B data) or extended (00 HH LL, with Le 00 00).
std::vector<std::byte> buildApdu(std::byte p2, std::span<const std::byte> data) {
    std::vector<std::byte> apdu{std::byte{0xFF}, std::byte{0xC2}, std::byte{0x00}, p2};
    if (data.size() <= 0xFF) {
        apdu.push_back(static_cast<std::byte>(data.size()));
        apdu.insert(apdu.end(), data.begin(), data.end());
    } else {
        apdu.push_back(std::byte{0x00});
        apdu.push_back(static_cast<std::byte>(data.size() >> 8U));
        apdu.push_back(static_cast<std::byte>(data.size() & 0xFFU));
        apdu.insert(apdu.end(), data.begin(), data.end());
        apdu.push_back(std::byte{0x00});
        apdu.push_back(std::byte{0x00});
    }
    return apdu;
}

bool isSuccess(std::span<const std::byte> sw) {
    return sw.size() == 2 && sw[0] == std::byte{0x90} && sw[1] == std::byte{0x00};
}

} // namespace

Result<std::vector<DataObject>> parseDataObjects(std::span<const std::byte> data) {
    std::vector<DataObject> objects;
    std::size_t pos = 0;
    while (pos < data.size()) {
        const std::byte tag = data[pos++];
        if (pos >= data.size()) {
            return std::unexpected(
                makeError(ErrorCode::NfcReaderFailed, "truncated data object in " + hex(data)));
        }
        auto length = std::to_integer<std::size_t>(data[pos++]);
        if (length == 0x81 || length == 0x82) {
            const std::size_t lengthBytes = length - 0x80;
            if (pos + lengthBytes > data.size()) {
                return std::unexpected(makeError(ErrorCode::NfcReaderFailed,
                                                 "truncated data object length in " + hex(data)));
            }
            length = 0;
            for (std::size_t i = 0; i < lengthBytes; ++i) {
                length = (length << 8U) | std::to_integer<std::size_t>(data[pos++]);
            }
        } else if (length > 0x80) {
            return std::unexpected(makeError(ErrorCode::NfcReaderFailed,
                                             "unsupported data object length in " + hex(data)));
        }
        if (pos + length > data.size()) {
            return std::unexpected(
                makeError(ErrorCode::NfcReaderFailed, "truncated data object in " + hex(data)));
        }
        objects.push_back(DataObject{.tag = tag, .value = data.subspan(pos, length)});
        pos += length;
    }
    return objects;
}

Iso15693Link::Iso15693Link(IPcscApi& api, Context& context, std::string reader, Sleeper sleeper,
                           std::stop_token stop)
    : m_api(api), m_context(context), m_reader(std::move(reader)), m_quirks(quirksFor(m_reader)),
      m_sleep(sleeper ? std::move(sleeper) : Sleeper([](std::chrono::milliseconds d) {
          std::this_thread::sleep_for(d);
      })),
      m_stop(std::move(stop)) {}

Iso15693Link::~Iso15693Link() { close(); }

Status Iso15693Link::open() {
    if (m_card.valid()) {
        return {};
    }
    auto card = m_api.connect(m_context, m_reader);
    if (!card) {
        return std::unexpected(std::move(card).error());
    }
    m_card = std::move(*card);
    m_sessionStarted = false;
    if (auto started = startSession(); !started) {
        close();
        return started;
    }
    return {};
}

Status Iso15693Link::startSession() {
    constexpr std::array<std::byte, 2> start{tagStartSession, std::byte{0x00}};
    auto session = transparent(p2ManageSession, start);
    if (!session) {
        if (session.error().code == ErrorCode::NfcReaderFailed) {
            return std::unexpected(
                makeError(ErrorCode::NfcReaderUnsupported, session.error().detail));
        }
        return std::unexpected(std::move(session).error());
    }
    // Switch protocol: ISO 15693 (02), layer 2 (high data rate) [plan 0041 feasibility record].
    constexpr std::array<std::byte, 4> iso15693{tagSwitchProtocol, std::byte{0x02}, std::byte{0x02},
                                                std::byte{0x00}};
    auto switched = transparent(p2SwitchProtocol, iso15693);
    if (!switched) {
        if (switched.error().code == ErrorCode::NfcReaderFailed) {
            return std::unexpected(
                makeError(ErrorCode::NfcReaderUnsupported, switched.error().detail));
        }
        return std::unexpected(std::move(switched).error());
    }
    m_sessionStarted = true;
    return {};
}

void Iso15693Link::close(Disposition disposition) noexcept {
    if (!m_card.valid()) {
        return;
    }
    if (m_sessionStarted) {
        constexpr std::array<std::byte, 2> end{tagEndSession, std::byte{0x00}};
        // Best effort: the card may already be gone.
        if (auto ended = transparent(p2ManageSession, end); !ended) {
            qCDebug(log::lcNfc).noquote()
                << "end session:" << QString::fromStdString(ended.error().detail);
        }
        m_sessionStarted = false;
    }
    m_api.disconnect(m_card, disposition);
}

Result<std::vector<std::byte>> Iso15693Link::transmitApdu(std::span<const std::byte> apdu) {
    if (!m_card.valid()) {
        return std::unexpected(makeError(ErrorCode::NfcTagLost, "the card is not connected"));
    }
    std::array<std::byte, maxApduSize> response{};
    auto length = m_api.transmit(m_card, apdu, response);
    if (!length) {
        return std::unexpected(std::move(length).error());
    }
    const std::span<const std::byte> received = std::span(response).first(*length);
    return std::vector<std::byte>(received.begin(), received.end());
}

Result<std::vector<std::byte>> Iso15693Link::transparent(std::byte p2,
                                                         std::span<const std::byte> objects) {
    const std::vector<std::byte> apdu = buildApdu(p2, objects);
    auto response = transmitApdu(apdu);
    if (!response) {
        return response;
    }
    if (response->size() < 2) {
        return std::unexpected(makeError(ErrorCode::NfcReaderFailed,
                                         "short response " + hex(*response) + " to " + hex(apdu)));
    }
    const std::span<const std::byte> all(*response);
    const std::span<const std::byte> sw = all.last(2);
    if (!isSuccess(sw)) {
        return std::unexpected(
            makeError(ErrorCode::NfcReaderFailed, "status " + hex(sw) + " for " + hex(apdu)));
    }
    std::vector<std::byte> data(response->begin(), response->end() - 2);
    auto parsed = parseDataObjects(data);
    if (!parsed) {
        return std::unexpected(std::move(parsed).error());
    }
    for (const DataObject& object : *parsed) {
        if (object.tag == tagStatus) {
            // C0 03 <error status> <SW1 SW2>
            if (object.value.size() != 3 || !isSuccess(object.value.subspan(1))) {
                return std::unexpected(makeError(ErrorCode::NfcReaderFailed,
                                                 "transparent exchange status " +
                                                     hex(object.value) + " for " + hex(apdu)));
            }
        }
    }
    return data;
}

Result<std::vector<std::byte>> Iso15693Link::transceive(std::span<const std::byte> frame,
                                                        std::chrono::milliseconds /*timeout*/) {
    if (frame.empty() || frame.size() > maxFrameSize) {
        return std::unexpected(makeError(ErrorCode::InternalUnexpected,
                                         std::format("ISO 15693 frame of {} B", frame.size())));
    }
    if (!m_sessionStarted) {
        return std::unexpected(makeError(ErrorCode::NfcTagLost, "no transparent session"));
    }
    std::vector<std::byte> objects;
    appendObject(objects, tagTransceive, frame);
    auto data = transparent(p2TransparentExchange, objects);
    if (!data) {
        // A failed status object here means the tag did not answer (moved away or busy).
        if (data.error().code == ErrorCode::NfcReaderFailed) {
            return std::unexpected(makeError(ErrorCode::NfcTagLost, data.error().detail));
        }
        return std::unexpected(std::move(data).error());
    }
    auto parsed = parseDataObjects(*data);
    if (!parsed) {
        return std::unexpected(std::move(parsed).error());
    }
    for (const DataObject& object : *parsed) {
        if (object.tag == tagResponse) {
            if (object.value.size() > maxFrameSize) {
                return std::unexpected(
                    makeError(ErrorCode::InternalUnexpected,
                              std::format("ISO 15693 response of {} B", object.value.size())));
            }
            return std::vector<std::byte>(object.value.begin(), object.value.end());
        }
    }
    return std::unexpected(makeError(ErrorCode::NfcTagLost, "no tag response in " + hex(*data)));
}

Status Iso15693Link::cycleField(std::chrono::milliseconds off, std::chrono::milliseconds userWait) {
    switch (m_quirks.fieldRecovery) {
    case FieldRecovery::RfDataObjects:
        return cycleRf(off);
    case FieldRecovery::AskUser:
        return awaitReplaced(userWait);
    }
    return awaitReplaced(userWait);
}

Status Iso15693Link::awaitReplaced(std::chrono::milliseconds userWait) {
    // Never RF off/on here (ADR-0412): the user's lift is the field edge. The card is released so
    // that PC/SC reports the removal and the insertion.
    close(Disposition::Leave);
    const auto deadline = std::chrono::steady_clock::now() + userWait;
    std::array<ReaderState, 1> states{};
    states[0].reader = m_reader;
    states[0].currentState = state::unaware;
    std::optional<std::uint32_t> firstEvents;
    bool seenGone = false;
    while (true) {
        if (m_stop.stop_requested()) {
            return std::unexpected(makeError(ErrorCode::Cancelled, "the reader was closed"));
        }
        const auto now = std::chrono::steady_clock::now();
        if (now >= deadline) {
            break;
        }
        const auto remaining =
            std::chrono::duration_cast<std::chrono::milliseconds>(deadline - now);
        auto changed = m_api.waitStatusChange(m_context, states, std::min(remaining, statusPoll));
        if (!changed) {
            if (changed.error().code == ErrorCode::Cancelled) {
                return std::unexpected(makeError(ErrorCode::Cancelled, "the reader was closed"));
            }
            (void)detail::sleepFor(m_stop, std::chrono::milliseconds(50));
            continue;
        }
        const std::uint32_t current = states[0].eventState & ~state::changed;
        states[0].currentState = current;
        // The upper 16 bits count card insertions and removals: a lift and a placement faster
        // than one wait still advance it by two.
        const std::uint32_t events = current >> 16U;
        if (!firstEvents) {
            firstEvents = events;
        }
        if ((current & state::present) == 0) {
            seenGone = true;
            continue;
        }
        if (!seenGone && ((events - *firstEvents) & 0xFFFFU) < 2) {
            continue; // still the same placement: no field edge yet
        }
        auto opened = open();
        if (opened) {
            qCDebug(log::lcNfc).noquote()
                << "tag placed back on" << QString::fromStdString(m_reader);
            return {};
        }
        if (opened.error().code != ErrorCode::NfcNoTag &&
            opened.error().code != ErrorCode::NfcTagLost) {
            return opened;
        }
        seenGone = true; // detected but not connectable yet: wait for the next change
    }
    const auto seconds = std::chrono::duration_cast<std::chrono::seconds>(userWait).count();
    if (!seenGone) {
        return std::unexpected(
            makeError(ErrorCode::Timeout,
                      std::format("the STICKER was not lifted and placed back on {} within {} s",
                                  m_reader, seconds)));
    }
    return std::unexpected(
        makeError(ErrorCode::NfcTagLost,
                  std::format("the STICKER was lifted but {} did not detect it again within {} s",
                              m_reader, seconds)));
}

Status Iso15693Link::cycleRf(std::chrono::milliseconds off) {
    constexpr std::array<std::byte, 2> rfOff{tagRfOff, std::byte{0x00}};
    constexpr std::array<std::byte, 2> rfOn{tagRfOn, std::byte{0x00}};
    if (m_sessionStarted) {
        auto offResult = transparent(p2ManageSession, rfOff);
        if (offResult) {
            m_sleep(off);
            auto onResult = transparent(p2ManageSession, rfOn);
            if (onResult) {
                return {};
            }
            qCDebug(log::lcNfc).noquote()
                << "RF on failed:" << QString::fromStdString(onResult.error().detail);
        } else {
            qCDebug(log::lcNfc).noquote()
                << "RF off failed:" << QString::fromStdString(offResult.error().detail);
        }
    }
    // Fallback (feasibility record): unpower the card, connect again, new session.
    m_sessionStarted = false;
    m_api.disconnect(m_card, Disposition::Unpower);
    m_sleep(off);
    return open();
}

Result<TagId> Iso15693Link::tagId() {
    constexpr std::array<std::byte, 5> getUid{std::byte{0xFF}, std::byte{0xCA}, std::byte{0x00},
                                              std::byte{0x00}, std::byte{0x00}};
    auto response = transmitApdu(getUid);
    if (!response) {
        return std::unexpected(std::move(response).error());
    }
    if (response->size() < 2 || !isSuccess(std::span<const std::byte>(*response).last(2))) {
        return std::unexpected(
            makeError(ErrorCode::NfcReaderFailed, "UID response " + hex(*response)));
    }
    return TagId(response->begin(), response->end() - 2);
}

} // namespace hwio::hw::pcsc
