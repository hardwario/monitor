#include "nfc_support.h"

#include "cli_app.h"
#include "cli_log.h"
#include "hwio/core/error.h"
#include "hwio/core/json.h"
#include "hwio/core/localized_text.h"
#include "hwio/core/result.h"
#include "hwio/device/nfc_backend.h"
#include "hwio/device/session_registry.h"
#include "hwio/device/sticker_session.h"
#include "hwio/hw/pcsc/pcsc_api.h"
#include "hwio/hw/pcsc/reader_monitor.h"
#include "hwio/hw/pcsc/types.h"
#include "hwio/sticker/mailbox_session.h"
#include "hwio/sticker/proto/messages.h"
#include "hwio/sticker/sticker_client.h"
#include "hwio/stickerdb/sticker_database_host.h"
#include "output.h"
#include "sticker_store.h"

#include <QString>
#include <QtEnvironmentVariables>

#include <CLI/CLI.hpp>

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <format>
#include <functional>
#include <future>
#include <iostream>
#include <memory>
#include <optional>
#include <span>
#include <stop_token>
#include <string>
#include <utility>
#include <vector>

namespace hwio::cli {

namespace {

Error usage(std::string message, std::string detail = {}) {
    Error error = makeError(ErrorCode::UsageInvalidArgument, std::move(detail));
    setUntranslatedText(error, ErrorText::Message, std::move(message));
    return error;
}

bool isSamSlot(const std::string& name) { return name.find(" SAM]") != std::string::npos; }

} // namespace

void addNfcOptions(CLI::App& command, NfcOptions& options) {
    command
        .add_option("--reader", options.reader,
                    "NFC reader (part of its name; default: the only reader with a tag)")
        ->option_text("NAME");
    command
        .add_option("--serial", options.serial,
                    "Expected STICKER serial number (refuse another device)")
        ->option_text("N");
    command
        .add_option("--wait", options.waitSeconds, "Seconds to wait for a STICKER on the reader")
        ->capture_default_str()
        ->check(CLI::Range(0.0, 3600.0))
        ->option_text("S");
}

Result<std::vector<hw::pcsc::ReaderInfo>> listNfcReaders(hw::pcsc::IPcscApi& api) {
    return hw::pcsc::enumerateReaders(api);
}

Result<std::string> chooseReader(const std::vector<hw::pcsc::ReaderInfo>& readers,
                                 const std::string& wanted) {
    if (readers.empty()) {
        return std::unexpected(makeError(ErrorCode::NfcNoReader, "no PC/SC reader"));
    }
    if (!wanted.empty()) {
        std::vector<const hw::pcsc::ReaderInfo*> matches;
        for (const hw::pcsc::ReaderInfo& reader : readers) {
            if (reader.name == wanted) {
                return reader.name;
            }
            if (reader.name.find(wanted) != std::string::npos) {
                matches.push_back(&reader);
            }
        }
        // A combined reader's SAM slot never talks ISO 15693: prefer the other slot.
        if (matches.size() > 1) {
            std::erase_if(matches,
                          [](const hw::pcsc::ReaderInfo* r) { return isSamSlot(r->name); });
        }
        if (matches.size() == 1) {
            return matches.front()->name;
        }
        if (matches.empty()) {
            return std::unexpected(
                makeError(ErrorCode::NfcNoReader, std::format("no reader matches \"{}\"", wanted)));
        }
        return std::unexpected(
            usage(std::format("More than one NFC reader matches \"{}\". Give more of its name with "
                              "--reader (see `hwio nfc readers`).",
                              wanted)));
    }
    std::vector<const hw::pcsc::ReaderInfo*> withTag;
    std::vector<const hw::pcsc::ReaderInfo*> usable;
    for (const hw::pcsc::ReaderInfo& reader : readers) {
        if (reader.tagPresent) {
            withTag.push_back(&reader);
        }
        if (!isSamSlot(reader.name)) {
            usable.push_back(&reader);
        }
    }
    if (withTag.size() == 1) {
        return withTag.front()->name;
    }
    if (withTag.empty() && usable.size() == 1) {
        return usable.front()->name; // wait for a tag on it
    }
    return std::unexpected(usage("More than one NFC reader can be used. Choose one with --reader "
                                 "(see `hwio nfc readers`)."));
}

std::string firmwareText(const sticker::proto::BasicInfo& basic) {
    return std::format("{}.{}.{}", basic.fwMajor, basic.fwMinor, basic.fwPatch);
}

std::string hexText(std::span<const std::byte> bytes) {
    std::string text;
    for (const std::byte b : bytes) {
        text += std::format("{:02x}", std::to_integer<unsigned>(b));
    }
    return text;
}

namespace {

// Chooses the reader and creates the session (not opened yet).
// On readers without RF off/on (ADR-0412) the session waits for the user: say so at once, on the
// worker thread (the main thread blocks on the result). stderr, also with --json.
void promptOnState(sticker::SessionState state) {
    if (state == sticker::SessionState::AwaitingReplace) {
        std::cerr << "Lift the STICKER and place it back.\n" << std::flush;
    }
}

Status connectSticker(StickerContext& sticker, const NfcOptions& options) {
    auto api = device::createPcscApi();
    if (!api) {
        return std::unexpected(std::move(api).error());
    }
    sticker.api = std::move(*api);
    auto readers = listNfcReaders(*sticker.api);
    if (!readers) {
        return std::unexpected(std::move(readers).error());
    }
    auto reader = chooseReader(*readers, options.reader);
    if (!reader) {
        return std::unexpected(std::move(reader).error());
    }
    sticker.reader = *reader;
    sticker.registry = std::make_unique<device::SessionRegistry>();
    const auto wait =
        std::chrono::milliseconds(static_cast<std::int64_t>(options.waitSeconds * 1000));
    auto session = device::StickerSession::create(
        *sticker.registry, device::StickerSession::Options{.api = sticker.api,
                                                           .reader = sticker.reader,
                                                           .profile = nullptr,
                                                           .tagWait = wait,
                                                           .expectedSerial = options.serial,
                                                           .onStateChanged = promptOnState});
    if (!session) {
        return std::unexpected(std::move(session).error());
    }
    sticker.session = std::move(*session);
    return {};
}

// Waits for the tag and bootstraps the session (Ctrl+C cancels the wait).
Status bootstrapSticker(const Context& context, StickerContext& sticker) {
    std::future<Result<sticker::proto::BasicInfo>> opened = sticker.session->open();
    while (opened.wait_for(std::chrono::milliseconds(100)) != std::future_status::ready) {
        if (context.stop.stop_requested()) {
            sticker.session->close(); // cancels the wait
        }
    }
    auto basic = opened.get();
    if (!basic) {
        return std::unexpected(std::move(basic).error());
    }
    sticker.basic = *basic;
    return {};
}

// sticker.unknown_device when the database has no key the command needs.
Status checkKeyNeed(const StickerContext& sticker, KeyNeed need) {
    const bool haveOwner = sticker.device && sticker.device->secretKey;
    const bool haveVendor = sticker.device && sticker.device->vendorKey;
    if ((need == KeyNeed::Owner && !haveOwner) || (need == KeyNeed::Vendor && !haveVendor)) {
        Error error = makeError(ErrorCode::StickerUnknownDevice,
                                std::format("serial {}", sticker.basic.serialNumber));
        setUntranslatedText(error, ErrorText::Message,
                            std::format("No {} of STICKER {} is saved in Monitor's database of "
                                        "saved STICKERs.",
                                        need == KeyNeed::Vendor ? "vendor token" : "secret key",
                                        sticker.basic.serialNumber));
        setUntranslatedText(error, ErrorText::Suggestion,
                            "Import the key file of the STICKER once with `hwio sticker db "
                            "import FILE`.");
        return std::unexpected(std::move(error));
    }
    return {};
}

// ADR-0466: the read is recorded (not waited for; StickerStore waits before the process ends),
// then the keys are looked up when the command may use them.
Status findStickerKeys(const Context& context, StickerContext& sticker, KeyNeed need) {
    if (context.stickers == nullptr) {
        return {};
    }
    stickerdb::StickerDatabaseHost& host = context.stickers->host();
    context.stickers->keep(
        host.recordRead(sticker.basic.serialNumber, sticker.basic, std::nullopt));
    if (need == KeyNeed::None) {
        return {};
    }
    sticker.keys = std::make_unique<stickerdb::HostKeyProvider>(host);
    auto found = sticker.keys->lookup(sticker.basic.serialNumber);
    if (!found) {
        if (need == KeyNeed::Owner || need == KeyNeed::Vendor) {
            return std::unexpected(std::move(found).error());
        }
        qCWarning(lcCli).noquote()
            << "Saved STICKERs: no keys:" << toQString(idOf(found.error().code))
            << toQString(found.error().detail);
        return {};
    }
    sticker.device = std::move(*found);
    return {};
}

// Hands the device's keys to the client and picks the current / previous secret key.
Result<CommandResult> applyKeys(const sticker::DeviceKeys& device, sticker::StickerClient& client) {
    if (device.secretKey) {
        client.setOwnerKey(device.secretKey->clone());
    }
    if (device.previousSecretKey) {
        client.setPreviousOwnerKey(device.previousSecretKey->clone());
    }
    if (device.vendorKey) {
        client.setVendorKey(device.vendorKey->clone());
    }
    if (!device.secretKey) {
        return CommandResult{};
    }
    auto selected = client.selectOwnerKey();
    if (!selected) {
        return std::unexpected(std::move(selected).error());
    }
    CommandResult result;
    if (*selected == sticker::OwnerKeyChoice::Previous) {
        result.humanText = "The STICKER still uses its previous secret key (the last key change "
                           "was not confirmed).\n";
    }
    return result;
}

} // namespace

Result<StickerContext> openSticker(const Context& context, const NfcOptions& options,
                                   KeyNeed need) {
    StickerContext sticker;
    sticker.stop = context.stop;
    if (context.stickers != nullptr) {
        // Created before the STICKER is opened: the one-time notices come first.
        (void)context.stickers->host();
    }
    if (auto connected = connectSticker(sticker, options); !connected) {
        return std::unexpected(std::move(connected).error());
    }
    if (auto opened = bootstrapSticker(context, sticker); !opened) {
        return std::unexpected(std::move(opened).error());
    }
    if (auto found = findStickerKeys(context, sticker, need); !found) {
        return std::unexpected(std::move(found).error());
    }
    if (auto checked = checkKeyNeed(sticker, need); !checked) {
        return std::unexpected(std::move(checked).error());
    }
    if (sticker.device) {
        const sticker::DeviceKeys& device = *sticker.device;
        auto choice = runOnSticker(sticker, "keys", [&device](sticker::StickerClient& client) {
            return applyKeys(device, client);
        });
        if (!choice) {
            return std::unexpected(std::move(choice).error());
        }
        if (!choice->humanText.empty() && context.mode == OutputMode::Human) {
            std::cerr << choice->humanText; // a note, not the command's result
        }
    }
    return sticker;
}

Result<CommandResult>
runOnSticker(StickerContext& sticker, const std::string& name,
             std::function<Result<CommandResult>(sticker::StickerClient&)> operation) {
    std::future<Result<CommandResult>> result =
        sticker.session->run<CommandResult>(name, std::move(operation));
    while (result.wait_for(std::chrono::milliseconds(100)) != std::future_status::ready) {
        if (sticker.stop.stop_requested()) {
            sticker.session->close(); // cancels a wait (restart, lift); joins the worker
            break;
        }
    }
    try {
        return result.get();
    } catch (const std::future_error&) { // the job was dropped by the close
        return std::unexpected(makeError(ErrorCode::Cancelled, "the STICKER session was closed"));
    }
}

} // namespace hwio::cli
