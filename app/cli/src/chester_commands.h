#pragma once

// `hwio chester app console` and `hwio chester app command` (plan/features/0002-m1-jlink-rtt.md,
// py-hardwario compatible options).

#include "cli_app.h"
#include "hwio/core/result.h"
#include "hwio/device/device_session.h"
#include "probe_options.h"

#include <CLI/App.hpp>

#include <memory>
#include <optional>
#include <string>
#include <string_view>

namespace hwio::cli {

// --jlink-speed: "auto" (nullopt: the automatic speed, as pylink; ADR-0090) or a fixed speed in
// kHz, device::minSpeedKhz..device::maxSpeedKhz. Errors: usage.invalid_argument (English text).
[[nodiscard]] Result<std::optional<int>> parseJLinkSpeed(std::string_view text);

// Plan 0044: the session options of `chester app console` (also used by `remote host`).
[[nodiscard]] Result<device::SessionOptions>
appConsoleSessionOptions(const ProbeOptions& group, const ProbeOptions& own, int latencyMs,
                         bool autoReconnect, bool reset, const std::string& consoleFile,
                         bool consoleFileGiven);

// Plan 0058 (ADR-0409): the device whose RTT console `console` opens - a profile, its console
// target and the line printed after the console ended (human mode).
struct ConsoleTarget {
    std::string_view profileId; // "chester", "sticker"
    std::string_view targetId;  // "app"
    std::string_view endTip;
};

// The session options of a console of `target` (as appConsoleSessionOptions for CHESTER).
[[nodiscard]] Result<device::SessionOptions>
consoleSessionOptions(const ConsoleTarget& target, const ProbeOptions& group,
                      const ProbeOptions& own, int latencyMs, bool autoReconnect, bool reset,
                      const std::string& consoleFile, bool consoleFileGiven);

// Adds `console` (the options of `hwio chester app console`) to `targetGroup` for `target`
// (plan 0058: also `hwio sticker app console`). The target must exist and have an RTT console.
void registerConsoleCommand(CLI::App& targetGroup, const std::shared_ptr<ProbeOptions>& group,
                            CommandSlot& slot, const GlobalOptions& globals,
                            const ConsoleTarget& target);

void registerChesterCommands(CLI::App& app, CommandSlot& slot, const GlobalOptions& globals);

} // namespace hwio::cli
