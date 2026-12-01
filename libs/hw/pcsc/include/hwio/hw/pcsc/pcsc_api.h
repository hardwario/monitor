#pragma once

// IPcscApi - the typed view of the PC/SC calls the adapter needs (ADR-0341), with RAII handles.
// PcscLibrary implements it over the runtime-loaded OS library (winscard.dll, PCSC.framework,
// libpcsclite.so.1); tests use MockPcscApi (GMock) and the fake backend (HWIO_TEST_OVERRIDES).
//
// Errors are hwio::Error (mapped from SCARD_* codes by the implementation, the code in `detail`):
// dependency.pcsc_not_found (no service), nfc.no_reader, nfc.no_tag, nfc.tag_lost,
// nfc.reader_in_use, nfc.reader_failed, cancelled, timeout.
//
// Threads (ADR-0341): a Context and the Cards opened through it belong to one thread; every call
// with them happens there. cancel() is the only call allowed from another thread. The api object
// itself is stateless and shared by all threads; it must outlive every Context and Card.

#include "hwio/core/result.h"
#include "hwio/hw/pcsc/types.h"

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace hwio::hw::pcsc {

class IPcscApi;

// An opaque SCARDCONTEXT / SCARDHANDLE value (widened to 64 bits on every OS).
using RawHandle = std::uint64_t;

// An established PC/SC context; released (SCardReleaseContext) on destruction. Move-only.
class Context {
public:
    Context() = default;
    Context(IPcscApi& api, RawHandle handle) noexcept : m_api(&api), m_handle(handle) {}
    ~Context() { reset(); }
    Context(const Context&) = delete;
    Context& operator=(const Context&) = delete;
    Context(Context&& other) noexcept
        : m_api(std::exchange(other.m_api, nullptr)), m_handle(std::exchange(other.m_handle, 0)) {}
    Context& operator=(Context&& other) noexcept {
        if (this != &other) {
            reset();
            m_api = std::exchange(other.m_api, nullptr);
            m_handle = std::exchange(other.m_handle, 0);
        }
        return *this;
    }

    [[nodiscard]] bool valid() const noexcept { return m_api != nullptr; }
    [[nodiscard]] RawHandle raw() const noexcept { return m_handle; }
    void reset() noexcept;

private:
    IPcscApi* m_api = nullptr; // non-owning; outlives the context
    RawHandle m_handle = 0;
};

// A connected card; disconnected with Disposition::Leave on destruction (or explicitly with
// IPcscApi::disconnect). Move-only.
class Card {
public:
    Card() = default;
    Card(IPcscApi& api, RawHandle handle, std::uint32_t protocol) noexcept
        : m_api(&api), m_handle(handle), m_protocol(protocol) {}
    ~Card() { reset(); }
    Card(const Card&) = delete;
    Card& operator=(const Card&) = delete;
    Card(Card&& other) noexcept
        : m_api(std::exchange(other.m_api, nullptr)), m_handle(std::exchange(other.m_handle, 0)),
          m_protocol(std::exchange(other.m_protocol, 0)) {}
    Card& operator=(Card&& other) noexcept {
        if (this != &other) {
            reset();
            m_api = std::exchange(other.m_api, nullptr);
            m_handle = std::exchange(other.m_handle, 0);
            m_protocol = std::exchange(other.m_protocol, 0);
        }
        return *this;
    }

    [[nodiscard]] bool valid() const noexcept { return m_api != nullptr; }
    [[nodiscard]] RawHandle raw() const noexcept { return m_handle; }
    // The active protocol (SCARD_PROTOCOL_T0 = 1, T1 = 2).
    [[nodiscard]] std::uint32_t protocol() const noexcept { return m_protocol; }
    // Forgets the handle without disconnecting (used by IPcscApi::disconnect).
    void release() noexcept {
        m_api = nullptr;
        m_handle = 0;
        m_protocol = 0;
    }
    void reset() noexcept;

private:
    IPcscApi* m_api = nullptr; // non-owning; outlives the card
    RawHandle m_handle = 0;
    std::uint32_t m_protocol = 0;
};

class IPcscApi {
public:
    IPcscApi() = default;
    virtual ~IPcscApi() = default;
    IPcscApi(const IPcscApi&) = delete;
    IPcscApi& operator=(const IPcscApi&) = delete;
    IPcscApi(IPcscApi&&) = delete;
    IPcscApi& operator=(IPcscApi&&) = delete;

    [[nodiscard]] virtual Result<Context> establish() = 0;
    // At most maxReaders names. An empty list (SCARD_E_NO_READERS_AVAILABLE) is not an error.
    [[nodiscard]] virtual Result<std::vector<std::string>> listReaders(Context& context) = 0;
    // SCardGetStatusChange over `states` (at most maxReaders + 1), up to `timeout`.
    [[nodiscard]] virtual Result<StatusChange>
    waitStatusChange(Context& context, std::span<ReaderState> states,
                     std::chrono::milliseconds timeout) = 0;
    // SCARD_SHARE_EXCLUSIVE, protocols T=0 | T=1 (plan 0041 feasibility record).
    [[nodiscard]] virtual Result<Card> connect(Context& context, std::string_view reader) = 0;
    // Returns the number of bytes written to `out` (at most out.size()).
    [[nodiscard]] virtual Result<std::size_t> transmit(Card& card, std::span<const std::byte> apdu,
                                                       std::span<std::byte> out) = 0;
    // SCardControl with the reader-specific function number `code` (mapped to the OS's
    // SCARD_CTL_CODE by the implementation).
    [[nodiscard]] virtual Result<std::size_t> control(Card& card, std::uint32_t code,
                                                      std::span<const std::byte> in,
                                                      std::span<std::byte> out) = 0;
    // Disconnects with `disposition` and invalidates `card`.
    virtual void disconnect(Card& card, Disposition disposition) noexcept = 0;
    // Releases a context handle (Context's destructor).
    virtual void releaseContext(RawHandle context) noexcept = 0;
    // Ends a waitStatusChange() on `context` from another thread (SCardCancel).
    virtual void cancel(RawHandle context) noexcept = 0;
};

inline void Context::reset() noexcept {
    if (m_api != nullptr) {
        m_api->releaseContext(m_handle);
        m_api = nullptr;
        m_handle = 0;
    }
}

inline void Card::reset() noexcept {
    if (m_api != nullptr) {
        m_api->disconnect(*this, Disposition::Leave);
        release();
    }
}

} // namespace hwio::hw::pcsc
