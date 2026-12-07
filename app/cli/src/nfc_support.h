#pragma once

// Shared plumbing of `hwio nfc …` and `hwio sticker …` (plan 0041, ADR-0346): the PC/SC backend,
// the reader choice (--reader, else the only reader with a tag), the STICKER session and its keys
// from the database of saved STICKERs (plan 0068, ADR-0468: no key-file option). English only
// (ADR-0027). The CLI holds no STICKER logic:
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
#include "hwio/stickerdb/sticker_database_host.h"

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
    std::optional<std::uint32_t> serial; // --serial
    double waitSeconds = 25.0;           // --wait
};

// Adds --reader, --serial, --wait.
void addNfcOptions(CLI::App& command, NfcOptions& options);

// The readers of the backend. Errors: dependency.pcsc_not_found, ...
[[nodiscard]] Result<std::vector<hw::pcsc::ReaderInfo>> listNfcReaders(hw::pcsc::IPcscApi& api);

// The reader to use: --reader (unique substring match), else the only reader with a tag, else the
// only reader that is not a SAM slot. Errors: nfc.no_reader, usage.invalid_argument (ambiguous).
[[nodiscard]] Result<std::string> chooseReader(const std::vector<hw::pcsc::ReaderInfo>& readers,
                                               const std::string& wanted);

// An open STICKER: backend, registry and session (owned for the command's run).
struct StickerContext {
    std::shared_ptr<hw::pcsc::IPcscApi> api;
    std::unique_ptr<device::SessionRegistry> registry;
    std::unique_ptr<device::StickerSession> session;
    sticker::proto::BasicInfo basic;
    // The database (plan 0068) as the key provider of key changes; null: the command needs no
    // key, or the process has no database (Context::stickers null).
    std::unique_ptr<stickerdb::HostKeyProvider> keys;
    std::optional<sticker::DeviceKeys> device; // this STICKER's saved keys
    std::string reader;
    std::stop_token stop; // Ctrl+C: runOnSticker() closes the session (e.g. a wait for the user)
};

enum class KeyNeed : std::uint8_t {
    None,   // plain channel only
    Owner,  // secret key required
    Vendor, // vendor token required
    Any,    // keys loaded when available
};

// Opens the STICKER: chooses the reader, waits for a tag, bootstraps, records the read in the
// database of saved STICKERs (ADR-0466; a failed record never fails the command), finds its keys
// (`need`), hands the keys to the client and picks the current / previous secret key. Errors:
// those of the steps, sticker.unknown_device (no key saved for the serial), and with
// KeyNeed::Owner / Vendor the database's (stickerdb.unavailable, stickerdb.key_unavailable, ...);
// KeyNeed::Any goes on without keys when the database cannot give them.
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
