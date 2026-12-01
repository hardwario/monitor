#include "sticker_app_commands.h"

#include "chester_commands.h"
#include "cli_app.h"
#include "confirm.h"
#include "flash_commands.h"
#include "hwio/core/error.h"
#include "hwio/core/json.h"
#include "hwio/core/localized_text.h"
#include "hwio/core/result.h"
#include "hwio/device/device_session.h"
#include "hwio/device/operation.h"
#include "hwio/device/profile.h"
#include "hwio/firmware/designated_firmware.h"
#include "hwio/firmware/firmware_cache.h"
#include "hwio/firmware/firmware_catalog.h"
#include "operation_runner.h"
#include "output.h"
#include "probe_options.h"
#include "progress_ui.h"
#include "stm32_commands.h"
#include "target_commands.h"
#include "terminal.h"

#include <QJsonObject>
#include <QJsonValue>
#include <QString>
#include <QStringLiteral>

#include <CLI/CLI.hpp>

#include <chrono>
#include <cstdint>
#include <expected>
#include <format>
#include <iostream>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace hwio::cli {

namespace {

constexpr std::string_view profileId = "sticker";
constexpr std::string_view targetId = "app";
constexpr std::string_view completed = "Completed";

// ADR-0410: with the probe attached the STICKER cannot sleep (the console's closing line).
constexpr std::string_view disconnectTip =
    "TIP: Disconnect the J-Link and reinsert the battery: with the probe attached the STICKER "
    "cannot sleep and drains its battery.";

// ADR-0407 (D10): what a full erase or an unlock destroys; printed even with --yes.
constexpr std::string_view identityLoss =
    "This makes the STICKER factory-blank: it erases the whole chip, including its serial "
    "number, secret key, claim token, LoRaWAN keys and configuration. Only HARDWARIO can "
    "provision it again.";

const device::DeviceProfile& stickerProfile() { return *device::ProfileRegistry::find(profileId); }

const device::TargetProfile& stickerApp() {
    return *device::findTarget(stickerProfile(), targetId);
}

Stm32CommandTarget stickerTarget(std::optional<std::chrono::seconds> wakeWindow = std::nullopt) {
    return Stm32CommandTarget{
        .profile = &stickerProfile(), .targetId = std::string(targetId), .wakeWindow = wakeWindow};
}

// ADR-0408: the prepared STICKER release, downloaded (or taken from the cache) and SHA-256
// verified; its name and version are printed before the download.
Result<Stm32PreparedImage> preparedFirmware(const Context& context, ProgressUi& ui) {
    const auto designated = device::designatedFirmwareOf(stickerApp());
    if (!designated) {
        return std::unexpected(makeError(ErrorCode::InternalUnexpected,
                                         "the sticker app target has no prepared firmware"));
    }
    ui.info(std::format("Prepared firmware: {} {}", designated->name, designated->version));
    firmware::FirmwareCache cache(firmware::FirmwareCache::defaultDirectory());
    auto catalog = chesterCatalog(&cache); // the designated download only (ADR-0281 redirects)
    auto operation = catalog->downloadDesignated(
        *designated, firmware::DownloadOptions{.noCache = false, .expectedSha256 = std::nullopt},
        [&ui](std::uint64_t done, std::uint64_t total) { ui.progress("downloading", done, total); },
        context.stop);
    auto downloaded = firmware::waitForDownload(*operation);
    ui.finish();
    if (!downloaded) {
        return std::unexpected(std::move(downloaded).error());
    }
    for (const Error& warning : downloaded->warnings) {
        ui.warning(warning);
    }
    if (!downloaded->image) {
        return std::unexpected(
            makeError(ErrorCode::FirmwareInvalidImage, "the prepared firmware is not a HEX file"));
    }
    ui.info(std::format("{} {} ({}, {} bytes, SHA-256 verified)", designated->name,
                        designated->version, downloaded->fromCache ? "cached" : "downloaded",
                        downloaded->fileBytes));
    return Stm32PreparedImage{.image = downloaded->image,
                              .name = std::string(designated->name),
                              .version = std::string(designated->version),
                              .cached = downloaded->fromCache};
}

struct FlashArguments {
    std::string file;
    std::string address;
    std::optional<int> waitForWake;
};

Result<CommandResult> flash(const Context& context, const GlobalOptions& globals,
                            const ProbeOptions& group, const ProbeOptions& own,
                            const FlashArguments& arguments) {
    Stm32FlashOptions options{.file = arguments.file,
                              .address = std::nullopt,
                              .eraseAll = false, // D8: never for a STICKER
                              .allowEeprom = false,
                              .halt = false,
                              .yes = false,
                              .prepared = std::nullopt};
    if (!arguments.address.empty()) {
        auto parsed = parseAddress(arguments.address);
        if (!parsed) {
            return std::unexpected(std::move(parsed).error());
        }
        options.address = *parsed;
    }
    if (arguments.file.empty()) {
        ProgressUi ui(context, std::cerr, stderrIsTerminal());
        auto prepared = preparedFirmware(context, ui);
        if (!prepared) {
            return std::unexpected(std::move(prepared).error());
        }
        options.prepared = std::move(*prepared);
    }
    std::optional<std::chrono::seconds> wakeWindow;
    if (arguments.waitForWake) {
        wakeWindow = std::chrono::seconds(*arguments.waitForWake);
    }
    return stm32FlashFile(context, globals, group, own, stickerTarget(wakeWindow), options);
}

QJsonObject eraseJson(const device::OperationResult& result, device::EraseScope scope) {
    QJsonObject data;
    data.insert(QStringLiteral("type"), QStringLiteral("result"));
    data.insert(QStringLiteral("profile"), toQString(profileId));
    data.insert(QStringLiteral("target"), toQString(targetId));
    data.insert(QStringLiteral("operation"), toQString(device::operationKindId(result.kind)));
    data.insert(QStringLiteral("part"), result.chip && !result.chip->name.empty()
                                            ? QJsonValue(toQString(result.chip->name))
                                            : QJsonValue(QJsonValue::Null));
    if (result.chip && result.chip->devId != 0) {
        data.insert(QStringLiteral("rdp"), result.chip->rdpLevel);
    }
    data.insert(QStringLiteral("scope"),
                scope == device::EraseScope::All ? QStringLiteral("all") : QStringLiteral("code"));
    data.insert(QStringLiteral("identityKept"),
                !device::erasesWholeChip(stickerApp(), scope)); // ADR-0407
    data.insert(QStringLiteral("durationMs"), static_cast<double>(result.duration.count()));
    return data;
}

// ADR-0407 (D10): a full erase or an unlock says what is lost - also with --yes - and asks.
Status confirmIdentityLoss(const Context& context, bool yes, std::string_view what) {
    if (yes) {
        std::cerr << what << ' ' << identityLoss << '\n';
        return {};
    }
    return confirmDestructive(context, false,
                              std::format("{} {}\nContinue? [y/N] ", what, identityLoss));
}

Result<CommandResult> erase(const Context& context, const GlobalOptions& globals,
                            const ProbeOptions& group, const ProbeOptions& own, bool all,
                            bool yes) {
    // Without --all the target's default scope: the firmware only (`storage` is kept, ADR-0407).
    const device::EraseScope scope = all ? device::EraseScope::All : stickerApp().defaultErase;
    if (device::erasesWholeChip(stickerApp(), scope)) {
        if (Status confirmed = confirmIdentityLoss(context, yes, "Erasing everything.");
            !confirmed) {
            return std::unexpected(std::move(confirmed).error());
        }
    }
    ProgressUi ui(context, std::cerr, stderrIsTerminal());
    auto outcome = runOperation(
        context, globals, group, own, targetId, ui,
        [scope](device::DeviceSession& session) { return session.erase(targetId, scope); },
        std::nullopt, &stickerProfile());
    if (!outcome) {
        return std::unexpected(std::move(outcome).error());
    }
    return CommandResult{.data = eraseJson(outcome->result, scope),
                         .humanText = std::string(completed),
                         .streamed = false};
}

Result<CommandResult> unlock(const Context& context, const GlobalOptions& globals,
                             const ProbeOptions& group, const ProbeOptions& own, bool yes) {
    // ADR-0454: the STM32WL unlock is not available before Phase 0 P0.4; the chip is not touched.
    if (Status available = device::checkUnlockAvailable(stickerApp()); !available) {
        return std::unexpected(std::move(available).error());
    }
    if (Status confirmed =
            confirmIdentityLoss(context, yes, "Unlocking removes the read-out protection.");
        !confirmed) {
        return std::unexpected(std::move(confirmed).error());
    }
    return stm32Unlock(context, globals, group, own, stickerTarget(), true);
}

} // namespace

void registerStickerAppCommands(CLI::App& sticker, CommandSlot& slot,
                                const GlobalOptions& globals) {
    CLI::App* app = sticker.add_subcommand(
        "app", "STICKER over J-Link: the STM32WLE5 (firmware, maintenance, debug console)");
    app->require_subcommand(1);
    auto group = std::make_shared<ProbeOptions>();
    addProbeOptions(*app, *group);

    auto infoOptions = std::make_shared<ProbeOptions>();
    CLI::App* info = app->add_subcommand(
        "info", "Show DEV_ID, flash size and read-out protection of the STICKER (read only)");
    addProbeOptions(*info, *infoOptions);
    info->callback([&slot, &globals, group, infoOptions] {
        slot.command = [&globals, group, infoOptions](const Context& context) {
            return stm32Info(context, globals, *group, *infoOptions, stickerTarget());
        };
    });

    struct FlashOptions {
        ProbeOptions probe;
        FlashArguments arguments;
        int waitForWake = 60;
    };
    auto flashOptions = std::make_shared<FlashOptions>();
    CLI::App* flashCommand = app->add_subcommand(
        "flash", "Flash the prepared STICKER firmware (downloaded and verified when no FILE is "
                 "given) or a .hex / .bin file; the serial number, keys and configuration are "
                 "kept");
    flashCommand
        ->add_option("file", flashOptions->arguments.file,
                     "Firmware (.hex, or .bin; default: the prepared STICKER 2.0.0 release)")
        ->option_text("FILE");
    flashCommand
        ->add_option("--address", flashOptions->arguments.address,
                     "Start address of a .bin file (default: the flash start, 0x08000000)")
        ->option_text("ADDR");
    CLI::Option* wake =
        flashCommand
            ->add_option("--wait-for-wake", flashOptions->waitForWake,
                         "Seconds to keep trying while the STICKER is asleep (reinsert its "
                         "battery meanwhile)")
            ->capture_default_str()
            ->check(CLI::Range(0, static_cast<int>(device::maxWakeWindow.count())))
            ->option_text("SECONDS");
    addProbeOptions(*flashCommand, flashOptions->probe);
    flashCommand->callback([&slot, &globals, group, flashOptions, wake] {
        flashOptions->arguments.waitForWake =
            wake->count() > 0 ? std::optional<int>(flashOptions->waitForWake) : std::nullopt;
        slot.command = [&globals, group, flashOptions](const Context& context) {
            return flash(context, globals, *group, flashOptions->probe, flashOptions->arguments);
        };
    });

    struct ResetOptions {
        ProbeOptions probe;
        bool halt = false;
    };
    auto resetOptions = std::make_shared<ResetOptions>();
    CLI::App* resetCommand = app->add_subcommand("reset", "Reset the STICKER");
    resetCommand->add_flag("--halt", resetOptions->halt, "Keep the CPU halted after the reset");
    addProbeOptions(*resetCommand, resetOptions->probe);
    resetCommand->callback([&slot, &globals, group, resetOptions] {
        slot.command = [&globals, group, resetOptions](const Context& context) {
            return stm32Reset(context, globals, *group, resetOptions->probe, stickerTarget(),
                              resetOptions->halt);
        };
    });

    struct EraseOptions {
        ProbeOptions probe;
        bool all = false;
        bool yes = false;
    };
    auto eraseOptions = std::make_shared<EraseOptions>();
    CLI::App* eraseCommand = app->add_subcommand(
        "erase", "Erase the firmware and keep the serial number, keys and configuration "
                 "(--all: everything, the STICKER becomes factory-blank)");
    eraseCommand->add_flag("--all", eraseOptions->all,
                           "Erase the whole chip, including the identity (asks)");
    eraseCommand->add_flag("--yes", eraseOptions->yes, "Do not ask before --all");
    addProbeOptions(*eraseCommand, eraseOptions->probe);
    eraseCommand->callback([&slot, &globals, group, eraseOptions] {
        slot.command = [&globals, group, eraseOptions](const Context& context) {
            return erase(context, globals, *group, eraseOptions->probe, eraseOptions->all,
                         eraseOptions->yes);
        };
    });

    struct UnlockOptions {
        ProbeOptions probe;
        bool yes = false;
    };
    auto unlockOptions = std::make_shared<UnlockOptions>();
    CLI::App* unlockCommand = app->add_subcommand(
        "unlock", "Remove read-out protection level 1 (the STICKER becomes factory-blank; not "
                  "available yet)");
    unlockCommand->add_flag("--yes", unlockOptions->yes, "Do not ask for confirmation");
    addProbeOptions(*unlockCommand, unlockOptions->probe);
    unlockCommand->callback([&slot, &globals, group, unlockOptions] {
        slot.command = [&globals, group, unlockOptions](const Context& context) {
            return unlock(context, globals, *group, unlockOptions->probe, unlockOptions->yes);
        };
    });

    // D14 (ADR-0405): debug and provisioning firmware have an RTT console.
    registerConsoleCommand(
        *app, group, slot, globals,
        ConsoleTarget{.profileId = profileId, .targetId = targetId, .endTip = disconnectTip});
}

} // namespace hwio::cli
