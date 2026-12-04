#pragma once

// Shared plumbing of `hwio nfc …` and `hwio sticker …` (plan 0041, ADR-0346): the PC/SC backend,
// the reader choice (--reader, else the only reader with a tag), the STICKER session and the key
// file (--keys / $HWIO_STICKER_KEYS). English only (ADR-0027). The CLI holds no STICKER logic:
// everything runs in libs/sticker through device::StickerSession.

#include "cli_app.h"
#include "hwio/core/result.h"
#include "hwio/device/session_registry.h"
#include "hwio/device/sticker_session.h"
#include "hwio/hw/pcsc/pcsc_api.h"
#include "hwio/hw/pcsc/types.h"
#include "hwio/sticker/key_provider.h"
#include "hwio/sticker/proto/messages.h"
#include "hwio/sticker/sticker_client.h"

#include <CLI/App.hpp>

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <stop_token>
#include <string>
#include <vector>

namespace hwio::cli {

struct NfcOptions {
    std::string reader;                  // --reader (substring of the PC/SC name)
    std::string keys;                    // --keys (else $HWIO_STICKER_KEYS)
    std::optional<std::uint32_t> serial; // --serial
    double waitSeconds = 25.0;           // --wait
};

// Adds --reader, --keys, --serial, --wait.
void addNfcOptions(CLI::App& command, NfcOptions& options);

// The readers of the backend. Errors: dependency.pcsc_not_found, ...
[[nodiscard]] Result<std::vector<hw::pcsc::ReaderInfo>> listNfcReaders(hw::pcsc::IPcscApi& api);

// The reader to use: --reader (unique substring match), else the only reader with a tag, else the
// only reader that is not a SAM slot. Errors: nfc.no_reader, usage.invalid_argument (ambiguous).
[[nodiscard]] Result<std::string> chooseReader(const std::vector<hw::pcsc::ReaderInfo>& readers,
                                               const std::string& wanted);

// The keys (plan 0068 A1: an IKeyProvider): the key file --keys, else $HWIO_STICKER_KEYS.
struct LoadedKeys {
    std::unique_ptr<sticker::IKeyProvider> provider; // null when neither is set
    std::string source;                              // the file, for messages
};
[[nodiscard]] Result<LoadedKeys> loadKeys(const NfcOptions& options);

// An open STICKER: backend, registry and session (owned for the command's run).
struct StickerContext {
    std::shared_ptr<hw::pcsc::IPcscApi> api;
    std::unique_ptr<device::SessionRegistry> registry;
    std::unique_ptr<device::StickerSession> session;
    sticker::proto::BasicInfo basic;
    std::unique_ptr<sticker::IKeyProvider> keys; // null: no key file
    std::string keysSource;                      // the key file, for messages
    std::optional<sticker::DeviceKeys> device;   // this STICKER's row of the key file
    std::string reader;
    std::stop_token stop; // Ctrl+C: runOnSticker() closes the session (e.g. a wait for the user)
};

enum class KeyNeed : std::uint8_t {
    None,   // plain channel only
    Owner,  // secret key required
    Vendor, // vendor token required
    Any,    // keys loaded when available
};

// Opens the STICKER: chooses the reader, waits for a tag, bootstraps, finds its keys (`need`),
// hands the keys to the client and picks the current / previous secret key. Errors: those of the
// steps, sticker.unknown_device (no key for the serial).
[[nodiscard]] Result<StickerContext> openSticker(const Context& context, const NfcOptions& options,
                                                 KeyNeed need);

// Runs `operation` with the client on the session's worker thread and waits for it; Ctrl+C
// (StickerContext::stop) closes the session, which cancels the operation (error: cancelled).
[[nodiscard]] Result<CommandResult>
runOnSticker(StickerContext& sticker, const std::string& name,
             std::function<Result<CommandResult>(sticker::StickerClient&)> operation);

// "2.0.0".
[[nodiscard]] std::string firmwareText(const sticker::proto::BasicInfo& basic);
// Lowercase hex.
[[nodiscard]] std::string hexText(std::span<const std::byte> bytes);

} // namespace hwio::cli
