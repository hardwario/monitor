#pragma once

// PcscLibrary - the only object that calls the OS PC/SC library (ADR-0341, ADR-0028 pattern):
// winscard.dll (Windows), /System/Library/Frameworks/PCSC.framework/PCSC (macOS),
// libpcsclite.so.1 (Linux), loaded at runtime with our own declarations (src/pcsc_abi.h). In builds
// with HWIO_TEST_OVERRIDES the environment variable HWIO_PCSC_LIBRARY replaces the path.
//
// The library is loaded once per process (it is a system service client, stateless across
// contexts). Thread safety: as IPcscApi (contexts per thread; cancel() from any thread).

#include "hwio/core/result.h"
#include "hwio/hw/pcsc/pcsc_api.h"
#include "hwio/hw/pcsc/types.h"

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace hwio::hw::pcsc {

// The library this OS uses ("libpcsclite.so.1", ...), after the test override.
[[nodiscard]] std::filesystem::path defaultLibraryPath();

class PcscLibrary final : public IPcscApi {
    struct Passkey {
        explicit Passkey() = default;
    };

public:
    struct Impl;

    // Errors: dependency.pcsc_not_found (the library cannot be loaded or lacks a function; the
    // path and the missing symbols in `detail`).
    [[nodiscard]] static Result<std::shared_ptr<PcscLibrary>>
    load(const std::filesystem::path& path = defaultLibraryPath());

    PcscLibrary(Passkey key, std::unique_ptr<Impl> impl);
    ~PcscLibrary() override;
    PcscLibrary(const PcscLibrary&) = delete;
    PcscLibrary& operator=(const PcscLibrary&) = delete;
    PcscLibrary(PcscLibrary&&) = delete;
    PcscLibrary& operator=(PcscLibrary&&) = delete;

    [[nodiscard]] const std::filesystem::path& path() const noexcept;

    // IPcscApi
    [[nodiscard]] Result<Context> establish() override;
    [[nodiscard]] Result<std::vector<std::string>> listReaders(Context& context) override;
    [[nodiscard]] Result<StatusChange> waitStatusChange(Context& context,
                                                        std::span<ReaderState> states,
                                                        std::chrono::milliseconds timeout) override;
    [[nodiscard]] Result<Card> connect(Context& context, std::string_view reader) override;
    [[nodiscard]] Result<std::size_t> transmit(Card& card, std::span<const std::byte> apdu,
                                               std::span<std::byte> out) override;
    [[nodiscard]] Result<std::size_t> control(Card& card, std::uint32_t code,
                                              std::span<const std::byte> in,
                                              std::span<std::byte> out) override;
    void disconnect(Card& card, Disposition disposition) noexcept override;
    void releaseContext(RawHandle context) noexcept override;
    void cancel(RawHandle context) noexcept override;

private:
    std::unique_ptr<Impl> m_impl;
};

// The hwio::Error for a PC/SC return code (`rv` as uint32): dependency.pcsc_not_found
// (no service / service stopped), nfc.no_reader (no / unknown / unavailable reader), nfc.no_tag
// (no card), nfc.tag_lost (removed / unpowered / unresponsive card), nfc.reader_in_use (sharing
// violation), cancelled, timeout, nfc.reader_failed (anything else). `what` names the call.
[[nodiscard]] Error errorFromScard(std::uint32_t rv, std::string_view what);

} // namespace hwio::hw::pcsc
