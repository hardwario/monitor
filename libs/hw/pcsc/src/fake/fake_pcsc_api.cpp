#include "hwio/hw/pcsc/fake_pcsc_api.h"

#include "hwio/core/error.h"
#include "hwio/core/result.h"
#include "hwio/hw/pcsc/pcsc_api.h"
#include "hwio/hw/pcsc/types.h"

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <format>
#include <initializer_list>
#include <iostream>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace hwio::hw::pcsc {

namespace {

using Bytes = std::vector<std::byte>;

constexpr std::byte b(unsigned value) { return static_cast<std::byte>(value); }

void append(Bytes& out, std::initializer_list<unsigned> values) {
    for (const unsigned value : values) {
        out.push_back(b(value));
    }
}

// The status object and the trailing SW of a successful transparent APDU.
Bytes okObjects() { return Bytes{b(0xC0), b(0x03), b(0x00), b(0x90), b(0x00)}; }

Result<std::size_t> copyOut(const Bytes& response, std::span<std::byte> out) {
    if (response.size() > out.size()) {
        return std::unexpected(makeError(ErrorCode::NfcReaderFailed, "fake: response too long"));
    }
    std::ranges::copy(response, out.begin());
    return response.size();
}

Bytes statusWord(unsigned sw1, unsigned sw2) { return Bytes{b(sw1), b(sw2)}; }

// A transparent-APDU error answered in the status object (C0 03 01 SW1 SW2) and 90 00.
Bytes objectError(unsigned sw1, unsigned sw2) {
    return Bytes{b(0xC0), b(0x03), b(0x01), b(sw1), b(sw2), b(0x90), b(0x00)};
}

// The ATR an ISO 15693 tag reports through a PC/SC Part 3 reader.
Bytes iso15693Atr() {
    return Bytes{b(0x3B), b(0x8F), b(0x80), b(0x01), b(0x80), b(0x4F), b(0x0C),
                 b(0xA0), b(0x00), b(0x00), b(0x03), b(0x06), b(0x0B), b(0x00),
                 b(0x13), b(0x00), b(0x00), b(0x00), b(0x00), b(0x70)};
}

// The data of a short (Lc 1 B) or extended (00 HH LL ... 00 00) APDU; nullopt = too short.
std::optional<std::span<const std::byte>> apduData(std::span<const std::byte> apdu) {
    if (apdu[4] != b(0x00)) {
        const auto lc = std::to_integer<std::size_t>(apdu[4]);
        if (apdu.size() < 5 + lc) {
            return std::nullopt;
        }
        return apdu.subspan(5, lc);
    }
    if (apdu.size() < 7) {
        return std::nullopt;
    }
    const std::size_t lc =
        (std::to_integer<std::size_t>(apdu[5]) << 8U) | std::to_integer<std::size_t>(apdu[6]);
    if (apdu.size() < 7 + lc) {
        return std::nullopt;
    }
    return apdu.subspan(7, lc);
}

// The payload of a 95 len frame (1-byte or 0x81 / 0x82 lengths); nullopt = too short.
std::optional<Bytes> transceiveFrame(std::span<const std::byte> data) {
    std::size_t pos = 1;
    auto length = std::to_integer<std::size_t>(data[pos++]);
    if (length == 0x81 && pos < data.size()) {
        length = std::to_integer<std::size_t>(data[pos++]);
    } else if (length == 0x82 && pos + 1 < data.size()) {
        length = (std::to_integer<std::size_t>(data[pos]) << 8U) |
                 std::to_integer<std::size_t>(data[pos + 1]);
        pos += 2;
    }
    if (pos + length > data.size()) {
        return std::nullopt;
    }
    return Bytes(data.begin() + static_cast<std::ptrdiff_t>(pos),
                 data.begin() + static_cast<std::ptrdiff_t>(pos + length));
}

// The response to a transceive: the tag's answer in a 97 object, or 64 01 without one.
Bytes transceiveResponse(const std::optional<Bytes>& answer) {
    if (!answer) {
        // No response from the tag (PC/SC Part 3: status 64 01).
        return objectError(0x64, 0x01);
    }
    Bytes response = okObjects();
    append(response, {0x92, 0x01, 0x00, 0x96, 0x02, 0x00, 0x00, 0x97});
    if (answer->size() >= 0x80) {
        response.push_back(b(0x81));
    }
    response.push_back(static_cast<std::byte>(answer->size()));
    response.insert(response.end(), answer->begin(), answer->end());
    append(response, {0x90, 0x00});
    return response;
}

} // namespace

FakePcscApi::FakePcscApi() = default;
FakePcscApi::~FakePcscApi() = default;

void FakePcscApi::changedLocked() {
    ++m_generation;
    m_changed.notify_all();
}

void FakePcscApi::setServiceError(std::optional<ErrorCode> code) {
    const std::scoped_lock lock(m_mutex);
    m_serviceError = code;
    changedLocked();
}

void FakePcscApi::addReader(std::string name) {
    const std::scoped_lock lock(m_mutex);
    m_readers.try_emplace(std::move(name));
    changedLocked();
}

void FakePcscApi::removeReader(std::string_view name) {
    const std::scoped_lock lock(m_mutex);
    if (const auto it = m_readers.find(name); it != m_readers.end()) {
        m_readers.erase(it);
    }
    changedLocked();
}

void FakePcscApi::setTag(std::string_view reader, std::shared_ptr<IFakeTag> tag) {
    const std::scoped_lock lock(m_mutex);
    if (const auto it = m_readers.find(reader); it != m_readers.end()) {
        it->second.tag = std::move(tag);
        it->second.returnsAt.reset();
        ++it->second.events;
        if (!it->second.tag) {
            it->second.connected = false;
            it->second.session = false;
        }
    }
    changedLocked();
}

void FakePcscApi::setTransparentSupported(std::string_view reader, bool supported) {
    const std::scoped_lock lock(m_mutex);
    if (const auto it = m_readers.find(reader); it != m_readers.end()) {
        it->second.transparentSupported = supported;
    }
}

void FakePcscApi::loseTagAfter(std::string_view reader, int count,
                               std::chrono::milliseconds absentFor) {
    const std::scoped_lock lock(m_mutex);
    if (const auto it = m_readers.find(reader); it != m_readers.end()) {
        it->second.loseAfter = count;
        it->second.absentFor = absentFor;
    }
}

void FakePcscApi::setInUse(std::string_view reader, bool inUse) {
    const std::scoped_lock lock(m_mutex);
    if (const auto it = m_readers.find(reader); it != m_readers.end()) {
        it->second.inUse = inUse;
        ++it->second.events;
    }
    changedLocked();
}

void FakePcscApi::setRfKillsReader(std::string_view reader, bool kills) {
    const std::scoped_lock lock(m_mutex);
    if (const auto it = m_readers.find(reader); it != m_readers.end()) {
        it->second.rfKills = kills;
    }
}

void FakePcscApi::replug(std::string_view reader) {
    const std::scoped_lock lock(m_mutex);
    if (const auto it = m_readers.find(reader); it != m_readers.end()) {
        it->second.dead = false;
        ++it->second.events;
    }
    changedLocked();
}

void FakePcscApi::setUserReplaces(std::string_view reader, std::chrono::milliseconds absentFor) {
    const std::scoped_lock lock(m_mutex);
    if (const auto it = m_readers.find(reader); it != m_readers.end()) {
        it->second.userAbsent = absentFor;
    }
}

int FakePcscApi::rfObjectCount() const {
    const std::scoped_lock lock(m_mutex);
    return m_rfObjects;
}

int FakePcscApi::userLifts() const {
    const std::scoped_lock lock(m_mutex);
    return m_userLifts;
}

int FakePcscApi::transceiveCount() const {
    const std::scoped_lock lock(m_mutex);
    return m_transceives;
}

int FakePcscApi::fieldCycles() const {
    const std::scoped_lock lock(m_mutex);
    return m_fieldCycles;
}

int FakePcscApi::openContexts() const {
    const std::scoped_lock lock(m_mutex);
    return static_cast<int>(m_contexts.size());
}

int FakePcscApi::openCards() const {
    const std::scoped_lock lock(m_mutex);
    return static_cast<int>(m_cards.size());
}

bool FakePcscApi::tagPresentLocked(Reader& reader) {
    if (!reader.tag || reader.dead) {
        return false;
    }
    if (reader.returnsAt) {
        if (reader.absentFor.count() > 0 && std::chrono::steady_clock::now() >= *reader.returnsAt) {
            reader.returnsAt.reset();
            ++reader.events;
            return true;
        }
        return false;
    }
    return true;
}

std::uint32_t FakePcscApi::stateLocked(Reader& reader) {
    std::uint32_t value = tagPresentLocked(reader) ? state::present : state::empty;
    if (reader.inUse || reader.connected) {
        value |= state::inUse | state::exclusive;
    }
    return value | ((reader.events & 0xFFFFU) << 16U);
}

Result<Context> FakePcscApi::establish() {
    const std::scoped_lock lock(m_mutex);
    if (m_serviceError) {
        return std::unexpected(makeError(*m_serviceError, "fake: SCardEstablishContext"));
    }
    const RawHandle handle = m_nextHandle++;
    m_contexts.insert(handle);
    return Context(*this, handle);
}

Result<std::vector<std::string>> FakePcscApi::listReaders(Context& context) {
    const std::scoped_lock lock(m_mutex);
    if (m_serviceError) {
        return std::unexpected(makeError(*m_serviceError, "fake: SCardListReaders"));
    }
    if (!m_contexts.contains(context.raw())) {
        return std::unexpected(makeError(ErrorCode::NfcReaderFailed, "fake: invalid context"));
    }
    std::vector<std::string> names;
    names.reserve(m_readers.size());
    for (const auto& [name, reader] : m_readers) {
        names.push_back(name);
    }
    return names;
}

Result<std::uint32_t>
FakePcscApi::entryStateLocked(ReaderState& entry,
                              std::optional<std::chrono::steady_clock::time_point>& wakeAt) {
    if (entry.reader == pnpNotificationReader) {
        return static_cast<std::uint32_t>(m_readers.size()) << 16U;
    }
    const auto it = m_readers.find(entry.reader);
    if (it == m_readers.end()) {
        return std::unexpected(
            makeError(ErrorCode::NfcNoReader, "fake: unknown reader " + entry.reader));
    }
    const std::uint32_t now = stateLocked(it->second);
    if (it->second.returnsAt && it->second.absentFor.count() > 0) {
        wakeAt = wakeAt ? std::min(*wakeAt, *it->second.returnsAt) : *it->second.returnsAt;
    }
    const auto present = (now & state::present) != 0;
    entry.atr = present ? iso15693Atr() : Bytes{};
    return now;
}

Result<bool>
FakePcscApi::pollStatesLocked(std::span<ReaderState> states,
                              std::optional<std::chrono::steady_clock::time_point>& wakeAt) {
    bool any = false;
    for (ReaderState& entry : states) {
        const auto now = entryStateLocked(entry, wakeAt);
        if (!now) {
            return std::unexpected(now.error());
        }
        if (*now != (entry.currentState & ~state::changed)) {
            entry.eventState = *now | state::changed;
            any = true;
        } else {
            entry.eventState = *now;
        }
    }
    return any;
}

Result<StatusChange> FakePcscApi::waitStatusChange(Context& context, std::span<ReaderState> states,
                                                   std::chrono::milliseconds timeout) {
    std::unique_lock lock(m_mutex);
    const auto deadline = std::chrono::steady_clock::now() + timeout;
    while (true) {
        if (m_cancelled.erase(context.raw()) > 0) {
            return std::unexpected(makeError(ErrorCode::Cancelled, "fake: SCardCancel"));
        }
        if (m_serviceError) {
            return std::unexpected(makeError(*m_serviceError, "fake: SCardGetStatusChange"));
        }
        std::optional<std::chrono::steady_clock::time_point> wakeAt;
        const auto any = pollStatesLocked(states, wakeAt);
        if (!any) {
            return std::unexpected(any.error());
        }
        if (*any) {
            return StatusChange::Changed;
        }
        const std::uint64_t generation = m_generation;
        auto until = deadline;
        if (wakeAt) {
            until = std::min(until, *wakeAt + std::chrono::milliseconds(1));
        }
        if (std::chrono::steady_clock::now() >= deadline) {
            return StatusChange::Timeout;
        }
        m_changed.wait_until(lock, until, [&] {
            return m_generation != generation || m_cancelled.contains(context.raw());
        });
    }
}

Result<Card> FakePcscApi::connect(Context& context, std::string_view readerName) {
    const std::scoped_lock lock(m_mutex);
    if (!m_contexts.contains(context.raw())) {
        return std::unexpected(makeError(ErrorCode::NfcReaderFailed, "fake: invalid context"));
    }
    const auto it = m_readers.find(readerName);
    if (it == m_readers.end()) {
        return std::unexpected(makeError(ErrorCode::NfcNoReader, "fake: unknown reader"));
    }
    Reader& reader = it->second;
    if (reader.inUse || reader.connected) {
        return std::unexpected(makeError(ErrorCode::NfcReaderInUse, "fake: sharing violation"));
    }
    if (!tagPresentLocked(reader)) {
        return std::unexpected(makeError(ErrorCode::NfcNoTag, "fake: no card"));
    }
    reader.connected = true;
    reader.session = false;
    const RawHandle handle = m_nextHandle++;
    m_cards.emplace(handle, CardState{.reader = std::string(readerName)});
    changedLocked();
    return Card(*this, handle, 2);
}

std::optional<Result<std::size_t>>
FakePcscApi::transceiveLocked(Card& card, CardMap::iterator cardIt, Reader& reader,
                              std::span<const std::byte> data, std::span<std::byte> out,
                              Bytes& frame) {
    if (!reader.session) {
        return copyOut(objectError(0x6A, 0x81), out);
    }
    ++m_transceives;
    if (reader.loseAfter == 0) {
        reader.loseAfter = -1;
        reader.returnsAt = std::chrono::steady_clock::now() + reader.absentFor;
        ++reader.events;
        reader.connected = false;
        m_cards.erase(cardIt);
        card.release();
        changedLocked();
        return std::unexpected(makeError(ErrorCode::NfcTagLost, "fake: card removed"));
    }
    if (reader.loseAfter > 0) {
        --reader.loseAfter;
    }
    auto payload = transceiveFrame(data);
    if (!payload) {
        return copyOut(statusWord(0x67, 0x00), out);
    }
    frame = std::move(*payload);
    return std::nullopt;
}

std::optional<Result<std::size_t>>
FakePcscApi::transparentLocked(Card& card, CardMap::iterator cardIt, Reader& reader,
                               std::span<const std::byte> data, std::span<std::byte> out,
                               Bytes& frame) {
    const std::byte tagByte = data[0];
    Bytes response = okObjects();
    switch (std::to_integer<unsigned>(tagByte)) {
    case 0x81:
        reader.session = true;
        append(response, {0x90, 0x00});
        return copyOut(response, out);
    case 0x82:
        reader.session = false;
        append(response, {0x90, 0x00});
        return copyOut(response, out);
    case 0x8F:
        append(response, {0x8F, 0x02, 0x90, 0x00, 0x90, 0x00});
        return copyOut(response, out);
    case 0x83:
    case 0x84: {
        ++m_rfObjects;
        if (reader.rfKills) {
            // The ACR1581 of 2026-11-23: "card removed", never detected again until re-plugged.
            // stderr directly: the CLI does not print Qt warnings, the end-to-end tests look for
            // it.
            std::cerr << "fake: RF off/on sent to " << cardIt->second.reader
                      << " - the reader lost the tag until it is re-plugged\n";
            reader.dead = true;
            reader.connected = false;
            reader.session = false;
            ++reader.events;
            m_cards.erase(cardIt);
            card.release();
            changedLocked();
            return std::unexpected(makeError(ErrorCode::NfcTagLost, "fake: card removed"));
        }
        const bool on = tagByte == b(0x84);
        if (on) {
            ++m_fieldCycles;
        }
        const std::shared_ptr<IFakeTag> tag = reader.tag;
        append(response, {0x90, 0x00});
        // The tag reacts outside the lock.
        const std::size_t length = response.size();
        if (auto copied = copyOut(response, out); !copied) {
            return copied;
        }
        m_mutex.unlock();
        tag->field(on);
        m_mutex.lock();
        return length;
    }
    case 0x95:
        return transceiveLocked(card, cardIt, reader, data, out, frame);
    default:
        return copyOut(objectError(0x6A, 0x81), out);
    }
}

Result<std::size_t> FakePcscApi::transmit(Card& card, std::span<const std::byte> apdu,
                                          std::span<std::byte> out) {
    std::shared_ptr<IFakeTag> tag;
    Bytes frame;
    {
        const std::scoped_lock lock(m_mutex);
        const auto cardIt = m_cards.find(card.raw());
        if (cardIt == m_cards.end()) {
            return std::unexpected(makeError(ErrorCode::NfcTagLost, "fake: invalid card"));
        }
        const auto it = m_readers.find(cardIt->second.reader);
        if (it == m_readers.end()) {
            return std::unexpected(makeError(ErrorCode::NfcNoReader, "fake: reader removed"));
        }
        Reader& reader = it->second;
        if (!tagPresentLocked(reader)) {
            return std::unexpected(makeError(ErrorCode::NfcTagLost, "fake: card removed"));
        }
        if (apdu.size() < 5 || apdu[0] != b(0xFF)) {
            return copyOut(statusWord(0x6E, 0x00), out);
        }
        if (apdu[1] == b(0xCA)) {
            Bytes response = reader.tag->uid();
            append(response, {0x90, 0x00});
            return copyOut(response, out);
        }
        if (apdu[1] != b(0xC2)) {
            return copyOut(statusWord(0x6D, 0x00), out);
        }
        if (!reader.transparentSupported) {
            return copyOut(statusWord(0x6A, 0x81), out);
        }
        const auto data = apduData(apdu);
        if (!data || data->size() < 2) {
            return copyOut(statusWord(0x67, 0x00), out);
        }
        if (auto done = transparentLocked(card, cardIt, reader, *data, out, frame)) {
            return *std::move(done);
        }
        tag = reader.tag;
    }
    return copyOut(transceiveResponse(tag->transceive(frame)), out);
}

Result<std::size_t> FakePcscApi::control(Card& /*card*/, std::uint32_t code,
                                         std::span<const std::byte> /*in*/,
                                         std::span<std::byte> /*out*/) {
    return std::unexpected(makeError(ErrorCode::NfcReaderFailed,
                                     std::format("fake: SCardControl {} not supported", code)));
}

void FakePcscApi::disconnect(Card& card, Disposition disposition) noexcept {
    std::shared_ptr<IFakeTag> tag;
    {
        const std::scoped_lock lock(m_mutex);
        const auto it = m_cards.find(card.raw());
        if (it != m_cards.end()) {
            if (const auto reader = m_readers.find(it->second.reader); reader != m_readers.end()) {
                reader->second.connected = false;
                reader->second.session = false;
                if (disposition == Disposition::Unpower) {
                    tag = reader->second.tag;
                    ++m_fieldCycles;
                } else if (reader->second.userAbsent.count() > 0 &&
                           tagPresentLocked(reader->second)) {
                    // The simulated user lifts the STICKER and places it back later.
                    tag = reader->second.tag;
                    ++m_userLifts;
                    reader->second.absentFor = reader->second.userAbsent;
                    reader->second.returnsAt =
                        std::chrono::steady_clock::now() + reader->second.userAbsent;
                    ++reader->second.events;
                }
            }
            m_cards.erase(it);
            changedLocked();
        }
    }
    if (tag) {
        tag->field(false);
        tag->field(true);
    }
    card.release();
}

void FakePcscApi::releaseContext(RawHandle context) noexcept {
    const std::scoped_lock lock(m_mutex);
    m_contexts.erase(context);
    m_cancelled.erase(context);
}

void FakePcscApi::cancel(RawHandle context) noexcept {
    const std::scoped_lock lock(m_mutex);
    if (m_contexts.contains(context)) {
        m_cancelled.insert(context);
    }
    m_changed.notify_all();
}

} // namespace hwio::hw::pcsc
