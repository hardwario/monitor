#include "sticker_commands.h"

#include "cli_app.h"
#include "confirm.h"
#include "exit_codes.h"
#include "hwio/core/error.h"
#include "hwio/core/localized_text.h"
#include "hwio/core/result.h"
#include "hwio/crypto/secret_key.h"
#include "hwio/device/nfc_backend.h"
#include "hwio/device/session_registry.h"
#include "hwio/device/sticker_batch_change.h"
#include "hwio/device/sticker_session.h"
#include "hwio/hw/pcsc/pcsc_api.h"
#include "hwio/hw/pcsc/reader_monitor.h"
#include "hwio/hw/pcsc/types.h"
#include "hwio/sticker/config_schema.h"
#include "hwio/sticker/formats/config_file.h"
#include "hwio/sticker/formats/config_migration.h"
#include "hwio/sticker/formats/history.h"
#include "hwio/sticker/formats/lrw_keys.h"
#include "hwio/sticker/formats/template.h"
#include "hwio/sticker/key_provider.h"
#include "hwio/sticker/proto/messages.h"
#include "hwio/sticker/sticker_client.h"
#include "hwio/stickerdb/sticker_database_host.h"
#include "nfc_support.h"
#include "output.h"
#include "sticker_app_commands.h"
#include "sticker_db_commands.h"
#include "sticker_store.h"

#include <QIODevice>
#include <QJsonArray>
#include <QJsonObject>
#include <QJsonValue>
#include <QSaveFile>
#include <QStandardPaths>
#include <QString>
#include <QStringLiteral>

#include <CLI/CLI.hpp>

#include <algorithm>
#include <array>
#include <cctype>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <ctime>
#include <expected>
#include <filesystem>
#include <format>
#include <functional>
#include <future>
#include <iostream>
#include <map>
#include <memory>
#include <optional>
#include <qtypes.h>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

namespace hwio::cli {

namespace {

namespace proto = sticker::proto;
namespace formats = sticker::formats;

QString q(std::string_view text) {
    return QString::fromUtf8(text.data(), static_cast<qsizetype>(text.size()));
}

Error usage(std::string message, std::string detail = {}) {
    Error error = makeError(ErrorCode::UsageInvalidArgument, std::move(detail));
    setUntranslatedText(error, ErrorText::Message, std::move(message));
    return error;
}

// "key  value" lines with aligned values.
std::string keyValues(const std::vector<std::pair<std::string, std::string>>& rows) {
    std::size_t width = 0;
    for (const auto& [key, value] : rows) {
        width = std::max(width, key.size());
    }
    std::string text;
    for (const auto& [key, value] : rows) {
        text += std::format("{:<{}}  {}\n", key, width, value);
    }
    return text;
}

// Info.device_status bits (Manager docs/mailbox.md §6.4, FW >= 1.5).
constexpr std::array<std::pair<unsigned, std::string_view>, 15> deviceStatusBits{{
    {0, "alarm"},
    {1, "alarm-threshold"},
    {2, "alarm-state"},
    {3, "alarm-rate"},
    {4, "alarm-no-data"},
    {5, "alarm-low-battery"},
    {8, "radio-off"},
    {9, "lrw-disabled"},
    {10, "radio-link-down"},
    {12, "nfc-down"},
    {13, "mailbox-down"},
    {14, "i2c-wedged"},
    {15, "history-down"},
    {16, "time-unsynced"},
    {17, "claim-active"},
}};

std::vector<std::string> statusNames(std::uint32_t status) {
    std::vector<std::string> names;
    for (const auto& [bit, name] : deviceStatusBits) {
        if ((status & (1U << bit)) != 0) {
            names.emplace_back(name);
        }
    }
    return names;
}

std::string joined(const std::vector<std::string>& items, std::string_view separator = ", ") {
    std::string text;
    for (const std::string& item : items) {
        text += (text.empty() ? "" : std::string(separator)) + item;
    }
    return text;
}

QJsonObject basicJson(const proto::BasicInfo& basic) {
    QJsonObject object;
    object[QStringLiteral("serial")] = static_cast<qint64>(basic.serialNumber);
    object[QStringLiteral("nonceCounter")] = static_cast<qint64>(basic.nonceCounter);
    object[QStringLiteral("configVersion")] = static_cast<qint64>(basic.configVersion);
    object[QStringLiteral("firmware")] = q(firmwareText(basic));
    return object;
}

std::string serialLine(const StickerContext& sticker) {
    std::string line = std::to_string(sticker.basic.serialNumber);
    if (sticker.device && !sticker.device->name.empty()) {
        line += "  (" + sticker.device->name + ")";
    }
    return line;
}

// The config values as {group: {name: value}} (JSON) and "group.name  value" lines; the LoRaWAN
// keys as sticker::hiddenKeyMarker unless `withKeys` (ADR-0470).
QJsonObject configJson(const proto::ConfigValues& config, bool withKeys) {
    QJsonObject root;
    for (const auto& [group, fields] : config.groups) {
        QJsonObject object;
        for (const auto& [number, value] : fields) {
            const sticker::Setting* setting = sticker::findSetting(group, number);
            if (setting == nullptr) {
                continue;
            }
            object[q(setting->name)] = q(sticker::shownSettingValue(*setting, value, withKeys));
        }
        root[q(proto::configGroupName(group))] = object;
    }
    return root;
}

std::string configText(const proto::ConfigValues& config, bool withKeys) {
    std::vector<std::pair<std::string, std::string>> rows;
    for (const auto& [group, fields] : config.groups) {
        for (const auto& [number, value] : fields) {
            if (const sticker::Setting* setting = sticker::findSetting(group, number)) {
                rows.emplace_back(sticker::settingKey(*setting),
                                  sticker::shownSettingValue(*setting, value, withKeys));
            }
        }
    }
    return keyValues(rows);
}

// True when `config` holds a LoRaWAN key (Setting::secret).
bool hasLorawanKey(const proto::ConfigValues& config) {
    return std::ranges::any_of(config.groups, [](const auto& group) {
        return std::ranges::any_of(group.second, [&group](const auto& field) {
            const sticker::Setting* setting = sticker::findSetting(group.first, field.first);
            return setting != nullptr && setting->secret;
        });
    });
}

std::string restartText(const std::optional<sticker::RestartResult>& restart) {
    if (!restart) {
        return "";
    }
    if (restart->backOnline) {
        return "The STICKER restarted and answers again.\n";
    }
    return std::format("The STICKER restarts; it did not answer again yet ({}).\n",
                       restart->waitError ? restart->waitError->message : "not waited for");
}

QJsonObject restartJson(const std::optional<sticker::RestartResult>& restart) {
    QJsonObject object;
    if (restart) {
        object[QStringLiteral("restarted")] = true;
        object[QStringLiteral("backOnline")] = restart->backOnline;
        if (restart->basic) {
            object[QStringLiteral("nonceCounter")] =
                static_cast<qint64>(restart->basic->nonceCounter);
        }
        if (restart->waitError) {
            object[QStringLiteral("waitError")] = q(idOf(restart->waitError->code));
        }
    }
    return object;
}

// ---- options ------------------------------------------------------------------------------------

struct BasicOptions {
    NfcOptions nfc;
};

struct ConfigGetOptions {
    NfcOptions nfc;
    std::string section;
    std::string out;       // Manager config export (.json / .csv), with the LoRaWAN keys
    bool withKeys = false; // ADR-0470: the LoRaWAN keys on standard output / --json
};

struct ConfigSetOptions {
    NfcOptions nfc;
    std::vector<std::string> assignments;
    std::string from; // Manager config file (.json / .csv)
    bool save = false;
    bool yes = false;
};

struct OutOptions {
    NfcOptions nfc;
    std::string out;
};

struct ParamGetOptions {
    NfcOptions nfc;
    std::vector<std::string> keys;
};

struct HistoryOptions {
    NfcOptions nfc;
    std::string out; // history CSV
    std::uint32_t maxPages = 400;
    std::optional<std::uint32_t> from;
    std::optional<std::uint32_t> to;
};

struct W1Options {
    NfcOptions nfc;
    std::uint32_t slot = 0;
    std::string rom;
    bool yes = false;
};

struct CommandOptions {
    NfcOptions nfc;
    std::string name;
    std::uint32_t kind = 1;
    std::optional<std::uint32_t> repeat;
    bool yes = false;
};

struct KeyOptions {
    NfcOptions nfc;
    bool yes = false;
};

struct ClaimActiveOptions {
    NfcOptions nfc;
    std::string token;
    bool yes = false;
};

// ---- files --------------------------------------------------------------------------------------

std::string isoNow() {
    const auto now = std::chrono::floor<std::chrono::seconds>(std::chrono::system_clock::now());
    return std::format("{:%Y-%m-%dT%H:%M:%SZ}", now);
}

// Writes `text` to `path` (atomic: temporary file + rename). Error: io.write_failed.
Status writeTextFile(const std::string& path, const std::string& text) {
    QSaveFile file(QString::fromStdString(path));
    if (!file.open(QIODevice::WriteOnly) ||
        file.write(text.data(), static_cast<qint64>(text.size())) !=
            static_cast<qint64>(text.size()) ||
        !file.commit()) {
        return std::unexpected(
            makeError(ErrorCode::IoWriteFailed, path + ": " + file.errorString().toStdString()));
    }
    return {};
}

bool endsWith(const std::string& text, std::string_view suffix) {
    if (text.size() < suffix.size()) {
        return false;
    }
    return std::equal(suffix.rbegin(), suffix.rend(), text.rbegin(), [](char a, char b) {
        return std::tolower(static_cast<unsigned char>(a)) ==
               std::tolower(static_cast<unsigned char>(b));
    });
}

std::string notesText(const std::vector<formats::ConfigNote>& notes) {
    std::string text;
    for (const formats::ConfigNote& note : notes) {
        text += "Note: " + formats::configNoteText(note) + "\n";
    }
    return text;
}

formats::DeviceConfig deviceConfig(const proto::BasicInfo& basic,
                                   const std::optional<sticker::DeviceKeys>& device,
                                   proto::ConfigValues config) {
    formats::DeviceConfig d;
    d.serial = basic.serialNumber;
    if (device && !device->name.empty()) {
        d.name = device->name;
    }
    d.firmware = firmwareText(basic);
    d.configVersion = basic.configVersion;
    d.config = std::move(config);
    return d;
}

// ---- commands -----------------------------------------------------------------------------------

Result<CommandResult> basicInfo(const Context& context, const BasicOptions& options) {
    auto sticker = openSticker(context, options.nfc, KeyNeed::Any);
    if (!sticker) {
        return std::unexpected(std::move(sticker).error());
    }
    QJsonObject data = basicJson(sticker->basic);
    data[QStringLiteral("reader")] = q(sticker->reader);
    std::vector<std::pair<std::string, std::string>> rows{
        {"Serial", serialLine(*sticker)},
        {"Firmware", std::format("{}   config version {}", firmwareText(sticker->basic),
                                 sticker->basic.configVersion)},
        {"Nonce counter", std::to_string(sticker->basic.nonceCounter)},
    };
    if (sticker->device) {
        data[QStringLiteral("name")] = q(sticker->device->name);
    }
    return CommandResult{.data = data, .humanText = keyValues(rows), .streamed = false};
}

Result<CommandResult> claimInfo(const Context& context, const BasicOptions& options) {
    auto sticker = openSticker(context, options.nfc, KeyNeed::Any);
    if (!sticker) {
        return std::unexpected(std::move(sticker).error());
    }
    return runOnSticker(
        *sticker, "claim-info", [](sticker::StickerClient& client) -> Result<CommandResult> {
            auto claim = client.claimInfo();
            if (!claim) {
                return std::unexpected(std::move(claim).error());
            }
            QJsonObject data;
            data[QStringLiteral("serial")] = static_cast<qint64>(claim->serialNumber);
            data[QStringLiteral("claimToken")] = q(hexText(claim->claimToken));
            return CommandResult{.data = data,
                                 .humanText =
                                     keyValues({{"Serial", std::to_string(claim->serialNumber)},
                                                {"Claim token", hexText(claim->claimToken)}}),
                                 .streamed = false};
        });
}

QJsonObject infoJson(const StickerContext& s, const proto::Info& info) {
    QJsonObject data = basicJson(s.basic);
    const std::uint32_t status = info.deviceStatus.value_or(0);
    QJsonArray statusArray;
    for (const std::string& name : statusNames(status)) {
        statusArray.append(q(name));
    }
    data[QStringLiteral("deviceStatus")] = static_cast<qint64>(status);
    data[QStringLiteral("status")] = statusArray;
    if (info.battery) {
        data[QStringLiteral("batteryMv")] = static_cast<qint64>(*info.battery);
    }
    if (info.uptimeS) {
        data[QStringLiteral("uptimeS")] = static_cast<qint64>(*info.uptimeS);
    }
    if (info.unixTime) {
        data[QStringLiteral("unixTime")] = static_cast<qint64>(*info.unixTime);
    }
    if (info.resetCause) {
        data[QStringLiteral("resetCause")] = static_cast<qint64>(*info.resetCause);
    }
    if (info.devEui) {
        data[QStringLiteral("devEui")] = q(hexText(*info.devEui));
    }
    if (info.claimToken) {
        data[QStringLiteral("claimToken")] = q(hexText(*info.claimToken));
    }
    if (info.buildType) {
        data[QStringLiteral("buildType")] = static_cast<qint64>(*info.buildType);
    }
    QJsonArray alarms;
    for (const proto::AlarmStatus& alarm : info.activeAlarms) {
        QJsonObject a;
        a[QStringLiteral("slot")] = static_cast<qint64>(alarm.slot);
        a[QStringLiteral("type")] = static_cast<qint64>(alarm.type);
        a[QStringLiteral("channel")] = static_cast<qint64>(alarm.channel);
        alarms.append(a);
    }
    data[QStringLiteral("activeAlarms")] = alarms;
    if (s.device) {
        data[QStringLiteral("name")] = q(s.device->name);
    }
    return data;
}

std::vector<std::pair<std::string, std::string>> infoRows(const StickerContext& s,
                                                          const proto::Info& info) {
    const std::uint32_t status = info.deviceStatus.value_or(0);
    std::vector<std::pair<std::string, std::string>> rows{
        {"Serial", serialLine(s)},
        {"Firmware",
         std::format("{}   config version {}", firmwareText(s.basic), s.basic.configVersion)},
        {"Status", status == 0 ? std::string("ok") : joined(statusNames(status))},
    };
    if (info.battery) {
        rows.emplace_back("Battery", std::format("{} mV", *info.battery));
    }
    if (info.uptimeS) {
        rows.emplace_back("Uptime", std::format("{} s", *info.uptimeS));
    }
    if (info.devEui) {
        rows.emplace_back("DevEUI", hexText(*info.devEui));
    }
    if (!info.activeAlarms.empty()) {
        rows.emplace_back("Active alarms", std::to_string(info.activeAlarms.size()));
    }
    return rows;
}

Result<CommandResult> info(const Context& context, const BasicOptions& options) {
    auto sticker = openSticker(context, options.nfc, KeyNeed::Owner);
    if (!sticker) {
        return std::unexpected(std::move(sticker).error());
    }
    const StickerContext& s = *sticker;
    return runOnSticker(*sticker, "info",
                        [&s](sticker::StickerClient& client) -> Result<CommandResult> {
                            auto info = client.info();
                            if (!info) {
                                return std::unexpected(std::move(info).error());
                            }
                            return CommandResult{.data = infoJson(s, *info),
                                                 .humanText = keyValues(infoRows(s, *info)),
                                                 .streamed = false};
                        });
}

Result<CommandResult> radioState(const Context& context, const BasicOptions& options) {
    auto sticker = openSticker(context, options.nfc, KeyNeed::Owner);
    if (!sticker) {
        return std::unexpected(std::move(sticker).error());
    }
    return runOnSticker(
        *sticker, "radio-state", [](sticker::StickerClient& client) -> Result<CommandResult> {
            auto state = client.radioState();
            if (!state) {
                return std::unexpected(std::move(state).error());
            }
            QJsonObject data;
            std::vector<std::pair<std::string, std::string>> rows;
            for (const proto::ScalarField& field : proto::radioStateFields()) {
                if (const auto it = state->fields.find(field.number); it != state->fields.end()) {
                    data[q(field.name)] = static_cast<qint64>(it->second);
                    rows.emplace_back(std::string(field.name), std::to_string(it->second));
                }
            }
            return CommandResult{.data = data, .humanText = keyValues(rows), .streamed = false};
        });
}

Result<CommandResult> configGet(const Context& context, const ConfigGetOptions& options) {
    std::optional<proto::ConfigGroup> section;
    if (!options.section.empty()) {
        section = proto::configGroupFromName(options.section);
        if (!section) {
            return std::unexpected(usage(
                std::format("Unknown section \"{}\" (lorawan, application, sensors, alarms, p2p).",
                            options.section)));
        }
    }
    auto sticker = openSticker(context, options.nfc, KeyNeed::Owner);
    if (!sticker) {
        return std::unexpected(std::move(sticker).error());
    }
    const StickerContext& s = *sticker;
    const std::string out = options.out;
    const bool withKeys = options.withKeys;
    return runOnSticker(
        *sticker, "config-get",
        [section, &s, out, withKeys](sticker::StickerClient& client) -> Result<CommandResult> {
            auto config = client.config();
            if (!config) {
                return std::unexpected(std::move(config).error());
            }
            if (section) {
                std::erase_if(config->groups,
                              [&section](const auto& entry) { return entry.first != *section; });
            }
            CommandResult result{.data = configJson(*config, withKeys),
                                 .humanText = configText(*config, withKeys),
                                 .streamed = false};
            if (!out.empty()) {
                // ADR-0470: the Manager's config export with the LoRaWAN keys, so that the file
                // can be applied again with `config set --from` (standard output stays without
                // them unless --with-keys).
                const std::vector<formats::DeviceConfig> devices{
                    deviceConfig(s.basic, s.device, *config)};
                const std::string text =
                    endsWith(out, ".csv")
                        ? formats::buildConfigExportCsv(devices, formats::allExportSections(),
                                                        formats::ExportKeys::With)
                        : formats::buildConfigExportJson(devices, isoNow(),
                                                         formats::allExportSections(),
                                                         formats::ExportKeys::With);
                if (Status written = writeTextFile(out, text); !written) {
                    return std::unexpected(std::move(written).error());
                }
                result.humanText = std::format("Written to {}.\n", out);
                QJsonObject data = result.data.toObject();
                data[QStringLiteral("file")] = q(out);
                result.data = data;
            } else if (!withKeys && hasLorawanKey(*config)) {
                // Every output mode: stderr is not the JSON channel (ADR-0470).
                std::cerr << "The LoRaWAN keys are hidden. Show them with --with-keys or write "
                             "them to a file with --out FILE.\n";
            }
            return result;
        });
}

// The settings named by KEY=VALUE arguments that match `rule` ("group.name"), checked on the name
// alone, before any value is parsed (a refused value is never quoted).
std::vector<std::string> assignedSettings(const std::vector<std::string>& assignments,
                                          bool (*rule)(const sticker::Setting&)) {
    std::vector<std::string> names;
    for (const std::string& assignment : assignments) {
        const std::size_t equals = assignment.find('=');
        if (equals == std::string::npos) {
            continue; // parseAssignments reports it
        }
        const sticker::Setting* setting =
            sticker::findSetting(std::string_view(assignment).substr(0, equals));
        if (setting != nullptr && rule(*setting)) {
            names.push_back(sticker::settingKey(*setting));
        }
    }
    return names;
}

// ADR-0469: a LoRaWAN key is never a command-line argument (the shell history keeps it).
Status refuseKeyAssignments(const std::vector<std::string>& assignments) {
    const std::vector<std::string> keys = assignedSettings(
        assignments, [](const sticker::Setting& setting) { return setting.secret; });
    if (keys.empty()) {
        return {};
    }
    return std::unexpected(usage(std::format(
        "{}: a LoRaWAN key is not taken as KEY=VALUE, because the shell history would keep it. "
        "Put it in a configuration file and give --from FILE.",
        joined(keys))));
}

// ADR-0469: the settings of one STICKER are never written to a batch.
Status refusePerDeviceAssignments(const std::vector<std::string>& assignments) {
    const std::vector<std::string> names =
        assignedSettings(assignments, [](const sticker::Setting& setting) {
            return sticker::isPerDeviceSetting(setting);
        });
    if (names.empty()) {
        return {};
    }
    return std::unexpected(usage(std::format(
        "{} cannot be changed in a batch: DevEUI, JoinEUI, DevAddr and the LoRaWAN keys belong "
        "to one STICKER. Change them on one STICKER with `hwio sticker config set` (LoRaWAN keys "
        "only with --from FILE).",
        joined(names))));
}

Result<proto::ConfigValues> parseAssignments(const std::vector<std::string>& assignments) {
    proto::ConfigValues changes;
    for (const std::string& assignment : assignments) {
        const std::size_t equals = assignment.find('=');
        if (equals == std::string::npos) {
            return std::unexpected(usage(std::format("\"{}\" is not KEY=VALUE.", assignment)));
        }
        const std::string key = assignment.substr(0, equals);
        const sticker::Setting* setting = sticker::findSetting(key);
        if (setting == nullptr || !setting->onWire || !setting->group) {
            return std::unexpected(usage(std::format("Unknown setting \"{}\".", key)));
        }
        auto value =
            sticker::parseSettingValue(*setting, std::string_view(assignment).substr(equals + 1));
        if (!value) {
            return std::unexpected(std::move(value).error());
        }
        changes.set(*setting->group, setting->field, std::move(*value));
    }
    return changes;
}

// --from FILE (nullopt without it).
Result<std::optional<formats::ConfigFile>> readFromFile(const std::string& from) {
    if (from.empty()) {
        return std::optional<formats::ConfigFile>{};
    }
    auto read = formats::readConfigFile(std::filesystem::path(from));
    if (!read) {
        return std::unexpected(std::move(read).error());
    }
    return std::optional<formats::ConfigFile>(std::move(*read));
}

// The file's entry for this serial, else its only entry.
Result<const formats::ImportedConfig*> fileEntry(const formats::ConfigFile& file,
                                                 std::uint32_t serial, const std::string& from) {
    const formats::ImportedConfig* entry = nullptr;
    for (const formats::ImportedConfig& device : file.devices) {
        if (device.serial == serial || (!device.serial && file.devices.size() == 1)) {
            entry = &device;
        }
    }
    if (entry == nullptr && file.devices.size() == 1) {
        entry = &file.devices.front();
    }
    if (entry == nullptr) {
        return std::unexpected(
            usage(std::format("{} has no configuration for STICKER {}.", from, serial)));
    }
    return entry;
}

Result<CommandResult> setParamResult(sticker::StickerClient& client,
                                     const proto::ConfigValues& values, bool save) {
    auto result = client.setParam(values, save);
    if (!result) {
        return std::unexpected(std::move(result).error());
    }
    QJsonObject data = restartJson(result->restart);
    data[QStringLiteral("changed")] = static_cast<qint64>(result->fields);
    data[QStringLiteral("frames")] = result->frames;
    data[QStringLiteral("saved")] = save;
    std::string text =
        std::format("Changed {} setting{}.", result->fields, result->fields == 1 ? "" : "s");
    text += save ? " Saved.\n" : " Not saved: they are lost at the next restart (use --save).\n";
    text += restartText(result->restart);
    return CommandResult{.data = data, .humanText = std::move(text), .streamed = false};
}

Result<CommandResult> configSet(const Context& context, const ConfigSetOptions& options) {
    if (Status refused = refuseKeyAssignments(options.assignments); !refused) {
        return std::unexpected(std::move(refused).error());
    }
    auto assigned = parseAssignments(options.assignments);
    if (!assigned) {
        return std::unexpected(std::move(assigned).error());
    }
    auto read = readFromFile(options.from);
    if (!read) {
        return std::unexpected(std::move(read).error());
    }
    const std::optional<formats::ConfigFile> file = std::move(*read);
    if (assigned->empty() && !file) {
        return std::unexpected(usage("Give at least one KEY=VALUE or --from FILE."));
    }
    if (options.save) {
        if (Status confirmed =
                confirmDestructive(context, options.yes,
                                   "The STICKER saves the settings and restarts. Continue? [y/N] ");
            !confirmed) {
            return std::unexpected(std::move(confirmed).error());
        }
    }
    auto sticker = openSticker(context, options.nfc, KeyNeed::Owner);
    if (!sticker) {
        return std::unexpected(std::move(sticker).error());
    }
    proto::ConfigValues values;
    std::string notes;
    if (file) {
        auto entry = fileEntry(*file, sticker->basic.serialNumber, options.from);
        if (!entry) {
            return std::unexpected(std::move(entry).error());
        }
        values = (*entry)->config;
        notes = notesText((*entry)->notes);
        if (!notes.empty() && context.mode == OutputMode::Human) {
            std::cerr << notes;
        }
    }
    values.merge(*assigned); // KEY=VALUE wins over the file
    if (values.empty()) {
        return std::unexpected(usage("Nothing to change."));
    }
    const bool save = options.save;
    return runOnSticker(*sticker, "config-set", [&values, save](sticker::StickerClient& client) {
        return setParamResult(client, values, save);
    });
}

Result<CommandResult> paramGet(const Context& context, const ParamGetOptions& options) {
    proto::GetParam selection;
    for (const std::string& key : options.keys) {
        const sticker::Setting* setting = sticker::findSetting(key);
        if (setting == nullptr || !setting->onWire || !setting->group) {
            return std::unexpected(usage(std::format("Unknown setting \"{}\".", key)));
        }
        selection.fields[*setting->group].push_back(setting->field);
    }
    auto sticker = openSticker(context, options.nfc, KeyNeed::Owner);
    if (!sticker) {
        return std::unexpected(std::move(sticker).error());
    }
    return runOnSticker(*sticker, "param-get",
                        [&selection](sticker::StickerClient& client) -> Result<CommandResult> {
                            auto values = client.param(selection);
                            if (!values) {
                                return std::unexpected(std::move(values).error());
                            }
                            return CommandResult{.data = configJson(*values, true),
                                                 .humanText = configText(*values, true),
                                                 .streamed = false};
                        });
}

Result<CommandResult> history(const Context& context, const HistoryOptions& options) {
    auto sticker = openSticker(context, options.nfc, KeyNeed::Owner);
    if (!sticker) {
        return std::unexpected(std::move(sticker).error());
    }
    const std::uint32_t maxPages = options.maxPages;
    const std::string out = options.out;
    proto::ReqHistoryPage request{
        .fromUnix = options.from, .toUnix = options.to, .startOrd = std::nullopt};
    return runOnSticker(
        *sticker, "history",
        [request, maxPages, out](sticker::StickerClient& client) -> Result<CommandResult> {
            auto frames = client.history(request, maxPages);
            if (!frames) {
                return std::unexpected(std::move(frames).error());
            }
            if (!out.empty()) {
                std::vector<formats::DecodedHistoryFrame> decoded;
                std::size_t records = 0;
                for (const proto::HistoryFrame& frame : *frames) {
                    decoded.push_back(formats::decodeHistoryFrame(frame));
                    records += decoded.back().records.size();
                    if (records >= sticker::maxHistoryRecords) {
                        break; // plan 0041: at most 4000 records
                    }
                }
                if (Status written = writeTextFile(out, formats::buildHistoryCsv(decoded));
                    !written) {
                    return std::unexpected(std::move(written).error());
                }
                QJsonObject data;
                data[QStringLiteral("file")] = q(out);
                data[QStringLiteral("pages")] = static_cast<qint64>(frames->size());
                data[QStringLiteral("records")] = static_cast<qint64>(records);
                return CommandResult{.data = data,
                                     .humanText =
                                         std::format("{} record{} written to {}.\n", records,
                                                     records == 1 ? "" : "s", out),
                                     .streamed = false};
            }
            QJsonArray pages;
            std::vector<std::vector<std::string>> rows;
            for (const proto::HistoryFrame& frame : *frames) {
                QJsonObject page;
                page[QStringLiteral("t0Unix")] = static_cast<qint64>(frame.t0Unix);
                page[QStringLiteral("intervalS")] = static_cast<qint64>(frame.intervalS);
                page[QStringLiteral("timeSynced")] = frame.timeSynced.value_or(true);
                page[QStringLiteral("channels")] = q(hexText(frame.channels));
                page[QStringLiteral("w1Types")] = q(hexText(frame.w1Types));
                page[QStringLiteral("samples")] = q(hexText(frame.samples));
                page[QStringLiteral("nextOrd")] = static_cast<qint64>(frame.nextOrd.value_or(0));
                pages.append(page);
                rows.push_back({std::to_string(frame.t0Unix), std::to_string(frame.intervalS),
                                hexText(frame.channels), std::to_string(frame.samples.size())});
            }
            QJsonObject data;
            data[QStringLiteral("pages")] = pages;
            const bool more = !frames->empty() && frames->back().hasMore.value_or(false);
            data[QStringLiteral("complete")] = !more;
            std::string text =
                formatTable({"T0 (UNIX)", "INTERVAL S", "CHANNELS", "SAMPLE BYTES"}, rows);
            text += std::format("{} page{}{}.\n", frames->size(), frames->size() == 1 ? "" : "s",
                                more ? "; more history is left (raise --max-pages)" : "");
            return CommandResult{.data = data, .humanText = std::move(text), .streamed = false};
        });
}

Result<CommandResult> w1Scan(const Context& context, const BasicOptions& options) {
    auto sticker = openSticker(context, options.nfc, KeyNeed::Owner);
    if (!sticker) {
        return std::unexpected(std::move(sticker).error());
    }
    return runOnSticker(
        *sticker, "w1-scan", [](sticker::StickerClient& client) -> Result<CommandResult> {
            auto roms = client.w1Scan();
            if (!roms) {
                return std::unexpected(std::move(roms).error());
            }
            QJsonArray list;
            std::string text;
            for (const proto::Bytes& rom : *roms) {
                list.append(q(hexText(rom)));
                text += hexText(rom) + "\n";
            }
            if (roms->empty()) {
                text = "No 1-Wire device found.\n";
            }
            QJsonObject data;
            data[QStringLiteral("roms")] = list;
            return CommandResult{.data = data, .humanText = std::move(text), .streamed = false};
        });
}

Result<CommandResult> w1Slot(const Context& context, const W1Options& options, bool assign) {
    if (options.slot < 1 || options.slot > 4) {
        return std::unexpected(usage("The 1-Wire slot is 1 to 4."));
    }
    const std::string key = std::format("sensors.sensor{}_rom", options.slot);
    auto changes =
        parseAssignments({key + "=" + (assign ? options.rom : std::string("0000000000000000"))});
    if (!changes) {
        return std::unexpected(std::move(changes).error());
    }
    if (Status confirmed = confirmDestructive(
            context, options.yes,
            std::format("1-Wire slot {} is {} and the STICKER restarts. Continue? [y/N] ",
                        options.slot, assign ? "assigned" : "cleared"));
        !confirmed) {
        return std::unexpected(std::move(confirmed).error());
    }
    auto sticker = openSticker(context, options.nfc, KeyNeed::Owner);
    if (!sticker) {
        return std::unexpected(std::move(sticker).error());
    }
    const proto::ConfigValues values = std::move(*changes);
    return runOnSticker(
        *sticker, "w1-slot", [&values](sticker::StickerClient& client) -> Result<CommandResult> {
            auto result = client.setParam(values, true);
            if (!result) {
                return std::unexpected(std::move(result).error());
            }
            return CommandResult{.data = restartJson(result->restart),
                                 .humanText = "Saved.\n" + restartText(result->restart),
                                 .streamed = false};
        });
}

// The LoRaWAN keys and identifiers of a configuration.
proto::ConfigValues lorawanKeys(const proto::ConfigValues& config) {
    proto::ConfigValues keys;
    const auto lorawan = config.groups.find(proto::ConfigGroup::Lorawan);
    if (lorawan == config.groups.end()) {
        return keys;
    }
    for (const std::uint32_t field : {6U, 7U, 8U, 9U, 10U, 11U, 12U, 5U}) {
        if (const auto it = lorawan->second.find(field); it != lorawan->second.end()) {
            keys.set(proto::ConfigGroup::Lorawan, field, it->second);
        }
    }
    return keys;
}

// --out FILE: CSV, text or JSON by the extension.
std::string lorawanKeysFileText(const std::string& out,
                                const std::vector<formats::LorawanEntry>& entries) {
    if (endsWith(out, ".csv")) {
        return formats::buildLorawanKeysCsv(entries);
    }
    if (endsWith(out, ".txt")) {
        return formats::lorawanKeysText(entries.front()) + "\n";
    }
    return formats::buildLorawanKeysJson(entries);
}

Result<CommandResult> writeLorawanKeys(const std::string& out, std::uint32_t serial,
                                       const proto::ConfigValues& keys) {
    const auto group = keys.groups.find(proto::ConfigGroup::Lorawan);
    const std::vector<formats::LorawanEntry> entries{formats::LorawanEntry{
        .serial = serial,
        .lorawan = group != keys.groups.end() ? group->second
                                              : std::map<std::uint32_t, proto::FieldValue>{}}};
    if (Status written = writeTextFile(out, lorawanKeysFileText(out, entries)); !written) {
        return std::unexpected(std::move(written).error());
    }
    QJsonObject data;
    data[QStringLiteral("file")] = q(out);
    return CommandResult{
        .data = data, .humanText = std::format("Written to {}.\n", out), .streamed = false};
}

Result<CommandResult> lrwKeys(const Context& context, const OutOptions& options) {
    auto sticker = openSticker(context, options.nfc, KeyNeed::Owner);
    if (!sticker) {
        return std::unexpected(std::move(sticker).error());
    }
    const std::uint32_t serial = sticker->basic.serialNumber;
    const std::string out = options.out;
    return runOnSticker(*sticker, "lrw-keys",
                        [serial, out](sticker::StickerClient& client) -> Result<CommandResult> {
                            auto config = client.config();
                            if (!config) {
                                return std::unexpected(std::move(config).error());
                            }
                            const proto::ConfigValues keys = lorawanKeys(*config);
                            if (!out.empty()) {
                                return writeLorawanKeys(out, serial, keys);
                            }
                            return CommandResult{.data = configJson(keys, true),
                                                 .humanText = configText(keys, true),
                                                 .streamed = false};
                        });
}

// `command NAME`: the single-command operations.
struct NamedCommand {
    std::string_view name;
    bool destructive;
    std::string_view question; // what happens (destructive)
};

constexpr std::array namedCommands{
    NamedCommand{.name = "sample", .destructive = false, .question = ""},
    NamedCommand{.name = "clock-sync", .destructive = false, .question = ""},
    NamedCommand{.name = "join", .destructive = false, .question = ""},
    NamedCommand{.name = "buzzer", .destructive = false, .question = ""},
    NamedCommand{.name = "save",
                 .destructive = true,
                 .question = "The STICKER saves its settings and restarts."},
    NamedCommand{.name = "reboot", .destructive = true, .question = "The STICKER restarts."},
    NamedCommand{.name = "reset-counters",
                 .destructive = true,
                 .question = "The STICKER resets its hall and input counters."},
    NamedCommand{.name = "calibration",
                 .destructive = true,
                 .question = "The STICKER restarts into calibration mode."},
    NamedCommand{
        .name = "device-reset",
        .destructive = true,
        .question =
            "The STICKER resets sensors, alarms, intervals and history settings (it keeps its "
            "identity and LoRaWAN) and restarts."},
    NamedCommand{.name = "lrw-reset",
                 .destructive = true,
                 .question = "The STICKER forgets its LoRaWAN session and restarts."},
    NamedCommand{.name = "factory-reset",
                 .destructive = true,
                 .question =
                     "The STICKER keeps only its identity, drops the LoRaWAN session and keys and "
                     "restarts; it must join again."},
};

Result<CommandResult> restartedResult(Result<sticker::RestartResult> r) {
    if (!r) {
        return std::unexpected(std::move(r).error());
    }
    return CommandResult{
        .data = restartJson(*r), .humanText = "Done.\n" + restartText(*r), .streamed = false};
}

Result<CommandResult> doneResult(Status s) {
    if (!s) {
        return std::unexpected(std::move(s).error());
    }
    return CommandResult{.data = QJsonObject(), .humanText = "Done.\n", .streamed = false};
}

Result<CommandResult> sampleResult(sticker::StickerClient& client) {
    auto telemetry = client.sample();
    if (!telemetry) {
        return std::unexpected(std::move(telemetry).error());
    }
    QJsonObject data;
    std::vector<std::pair<std::string, std::string>> rows;
    for (const proto::ScalarField& field : proto::telemetryFields()) {
        if (const auto v = telemetry->scalars.find(field.number); v != telemetry->scalars.end()) {
            data[q(field.name)] = static_cast<qint64>(v->second);
            rows.emplace_back(std::string(field.name), std::to_string(v->second));
        }
    }
    QJsonArray w1;
    for (const proto::SensorReading& reading : telemetry->w1Sensors) {
        QJsonObject r;
        r[QStringLiteral("slot")] = static_cast<qint64>(reading.slot);
        r[QStringLiteral("type")] = static_cast<qint64>(reading.type);
        QJsonArray values;
        for (const std::int32_t value : reading.values) {
            values.append(value);
        }
        r[QStringLiteral("values")] = values;
        w1.append(r);
        rows.emplace_back(std::format("w1 slot {}", reading.slot),
                          std::format("{} value(s)", reading.values.size()));
    }
    data[QStringLiteral("w1Sensors")] = w1;
    return CommandResult{.data = data, .humanText = keyValues(rows), .streamed = false};
}

Result<CommandResult> clockSyncResult(sticker::StickerClient& client) {
    const auto now = static_cast<std::uint32_t>(std::time(nullptr));
    auto synced = client.clockSync(now);
    if (!synced) {
        return std::unexpected(std::move(synced).error());
    }
    QJsonObject data;
    data[QStringLiteral("unixTime")] = static_cast<qint64>(synced->unixTime.value_or(now));
    return CommandResult{
        .data = data, .humanText = std::format("Clock set to {} (UTC).\n", now), .streamed = false};
}

// Runs the named command (a name of `namedCommands`) on the client.
Result<CommandResult> runNamedCommand(sticker::StickerClient& client, const std::string& name,
                                      const CommandOptions& options) {
    if (name == "sample") {
        return sampleResult(client);
    }
    if (name == "clock-sync") {
        return clockSyncResult(client);
    }
    if (name == "join") {
        return doneResult(client.lrwJoin());
    }
    if (name == "buzzer") {
        return doneResult(client.buzzer(options.kind, options.repeat));
    }
    if (name == "reset-counters") {
        return doneResult(client.resetCounters(proto::ResetCounters{
            .hallLeft = true, .hallRight = true, .inputA = true, .inputB = true}));
    }
    if (name == "save") {
        return restartedResult(client.settingsSave());
    }
    if (name == "reboot") {
        return restartedResult(client.reboot());
    }
    if (name == "calibration") {
        return restartedResult(client.enterCalibration());
    }
    if (name == "device-reset") {
        return restartedResult(client.deviceReset());
    }
    if (name == "lrw-reset") {
        return restartedResult(client.lrwReset());
    }
    return restartedResult(client.factoryReset());
}

Error unknownNamedCommand(const std::string& name) {
    std::vector<std::string> names;
    names.reserve(namedCommands.size());
    for (const NamedCommand& c : namedCommands) {
        names.emplace_back(c.name);
    }
    return usage(std::format("Unknown command \"{}\" ({}).", name, joined(names)));
}

Result<CommandResult> namedCommand(const Context& context, const CommandOptions& options) {
    // NOLINTNEXTLINE(readability-qualified-auto): an iterator, not a pointer, in the MSVC STL
    const auto it = std::ranges::find(namedCommands, options.name, &NamedCommand::name);
    if (it == namedCommands.end()) {
        return std::unexpected(unknownNamedCommand(options.name));
    }
    if (it->destructive) {
        if (Status confirmed = confirmDestructive(context, options.yes,
                                                  std::string(it->question) + " Continue? [y/N] ");
            !confirmed) {
            return std::unexpected(std::move(confirmed).error());
        }
    }
    auto sticker = openSticker(context, options.nfc, KeyNeed::Owner);
    if (!sticker) {
        return std::unexpected(std::move(sticker).error());
    }
    const std::string name(it->name);
    const CommandOptions& copy = options;
    return runOnSticker(*sticker, "command " + name, [name, copy](sticker::StickerClient& client) {
        return runNamedCommand(client, name, copy);
    });
}

// set-key / vendor-reset (ADR-0344, kept by ADR-0463): new random key -> database of saved
// STICKERs (staged, previous kept) -> command -> confirmed with the new key -> committed. If the
// database cannot be written, the command is not sent.
Result<CommandResult> changeKey(const Context& context, const KeyOptions& options, bool vendor) {
    if (Status confirmed = confirmDestructive(
            context, options.yes,
            vendor ? "vendor-reset wipes everything but the serial number and the vendor token, "
                     "installs a new secret key and restarts the STICKER. Continue? [y/N] "
                   : "The STICKER gets a new secret key (saved in Monitor's database first) and "
                     "restarts. Continue? [y/N] ");
        !confirmed) {
        return std::unexpected(std::move(confirmed).error());
    }
    auto sticker = openSticker(context, options.nfc, vendor ? KeyNeed::Vendor : KeyNeed::Owner);
    if (!sticker) {
        return std::unexpected(std::move(sticker).error());
    }
    const std::uint32_t serial = sticker->basic.serialNumber;
    const crypto::SecretKey next = crypto::SecretKey::random();
    if (!sticker->keys) { // the process has no database of saved STICKERs
        return std::unexpected(
            makeError(ErrorCode::StickerDbUnavailable, "no database of saved STICKERs"));
    }
    sticker::IKeyProvider& keys = *sticker->keys;
    if (Status staged = keys.stageNewSecret(serial, next); !staged) {
        return std::unexpected(std::move(staged).error()); // nothing was sent
    }
    return runOnSticker(
        *sticker, vendor ? "vendor-reset" : "set-key",
        [&next, &keys, serial, vendor](sticker::StickerClient& client) -> Result<CommandResult> {
            auto restart = vendor ? client.vendorReset(next) : client.setSecretKey(next);
            if (!restart) {
                if (restart.error().code == ErrorCode::StickerRejected ||
                    restart.error().code == ErrorCode::StickerDeviceError) {
                    // Certainly not applied; the command's error is the one reported.
                    [[maybe_unused]] const Status rolledBack = keys.rollbackNewSecret(serial);
                }
                return std::unexpected(std::move(restart).error());
            }
            QJsonObject data = restartJson(*restart);
            if (!restart->backOnline) {
                data[QStringLiteral("confirmed")] = false;
                return CommandResult{
                    .data = data,
                    .humanText =
                        "The command was accepted, but the STICKER did not answer again yet. "
                        "Monitor keeps both keys; run `hwio sticker info` to confirm.\n",
                    .streamed = false};
            }
            // Confirm with the new key (encrypted get_info), then drop the previous key.
            auto confirmed = client.info();
            if (!confirmed) {
                data[QStringLiteral("confirmed")] = false;
                return CommandResult{.data = data,
                                     .humanText =
                                         "The STICKER is back but did not confirm the new key; "
                                         "Monitor keeps both keys.\n",
                                     .failure = std::move(confirmed).error()};
            }
            if (Status committed = keys.commitNewSecret(serial); !committed) {
                return std::unexpected(std::move(committed).error());
            }
            data[QStringLiteral("confirmed")] = true;
            return CommandResult{
                .data = data,
                .humanText = "The STICKER uses the new secret key; it is saved in Monitor's "
                             "database.\n",
                .streamed = false};
        });
}

Result<CommandResult> claimActive(const Context& context, const ClaimActiveOptions& options) {
    std::optional<proto::Bytes> token;
    if (!options.token.empty()) {
        auto key = crypto::SecretKey::fromHex(options.token); // the same 32-hex-digit format
        if (!key) {
            return std::unexpected(usage("The claim token is 32 hexadecimal digits."));
        }
        token = proto::Bytes(key->bytes().begin(), key->bytes().end());
    }
    if (Status confirmed = confirmDestructive(context, options.yes,
                                              "The claim window of the STICKER opens again (anyone "
                                              "with the claim token can claim it) "
                                              "and it restarts. Continue? [y/N] ");
        !confirmed) {
        return std::unexpected(std::move(confirmed).error());
    }
    auto sticker = openSticker(context, options.nfc, KeyNeed::Owner);
    if (!sticker) {
        return std::unexpected(std::move(sticker).error());
    }
    return runOnSticker(
        *sticker, "claim-active",
        [&token](sticker::StickerClient& client) -> Result<CommandResult> {
            auto result = client.claimActive(token);
            if (!result) {
                return std::unexpected(std::move(result).error());
            }
            QJsonObject data = restartJson(result->restart);
            data[QStringLiteral("claimToken")] = q(hexText(result->claim.claimToken));
            auto verified = result->restart.backOnline ? client.claimInfo()
                                                       : Result<proto::ClaimInfo>(std::unexpected(
                                                             makeError(ErrorCode::StickerNoReply)));
            data[QStringLiteral("claimWindowOpen")] = verified.has_value();
            return CommandResult{.data = data,
                                 .humanText = std::format("Claim window open; claim token {}.\n{}",
                                                          hexText(result->claim.claimToken),
                                                          restartText(result->restart)),
                                 .streamed = false};
        });
}

// ---- templates (ADR-0350) -----------------------------------------------------------------------

struct TemplateOptions {
    NfcOptions nfc;
    std::string dir; // --dir (default <AppData>/templates)
    std::string name;
    std::string file;
    std::string hex;      // import --hex
    std::string sections; // save --sections
    bool showHex = false;
    bool save = false;
    bool yes = false;
};

std::filesystem::path templateDir(const TemplateOptions& options) {
    if (!options.dir.empty()) {
        return {options.dir};
    }
    return std::filesystem::path(
               QStandardPaths::writableLocation(QStandardPaths::AppDataLocation).toStdU16String()) /
           "templates";
}

constexpr std::array<std::pair<std::string_view, formats::TemplateSection>, 5> templateSectionNames{
    {
        {"lorawan", formats::TemplateSection::LorawanBasics},
        {"interval", formats::TemplateSection::Interval},
        {"sensors", formats::TemplateSection::Sensors},
        {"history", formats::TemplateSection::History},
        {"alarms", formats::TemplateSection::Alarms},
    }};

Result<std::set<formats::TemplateSection>> parseSections(const std::string& text) {
    if (text.empty()) {
        return formats::allTemplateSections();
    }
    std::set<formats::TemplateSection> sections;
    std::size_t start = 0;
    while (start <= text.size()) {
        const std::size_t comma = text.find(',', start);
        const std::string name =
            text.substr(start, comma == std::string::npos ? std::string::npos : comma - start);
        // NOLINTNEXTLINE(readability-qualified-auto): an iterator, not a pointer, in the MSVC STL
        const auto it =
            std::ranges::find(templateSectionNames, std::string_view(name),
                              &std::pair<std::string_view, formats::TemplateSection>::first);
        if (it == templateSectionNames.end()) {
            return std::unexpected(usage(std::format(
                "Unknown template section \"{}\" (lorawan, interval, sensors, history, alarms).",
                name)));
        }
        sections.insert(it->second);
        if (comma == std::string::npos) {
            break;
        }
        start = comma + 1;
    }
    return sections;
}

QJsonObject templateJson(const formats::ConfigTemplate& t) {
    QJsonObject object;
    object[QStringLiteral("name")] = q(t.name);
    object[QStringLiteral("createdAt")] = q(t.createdAtIso);
    if (t.sourceSerial) {
        object[QStringLiteral("sourceSerial")] = static_cast<qint64>(*t.sourceSerial);
    }
    object[QStringLiteral("config")] = configJson(t.config, true);
    return object;
}

Result<formats::ConfigTemplate> loadTemplate(const TemplateOptions& options) {
    const formats::TemplateStore store(templateDir(options));
    auto loaded = store.load(options.name);
    if (!loaded) {
        return std::unexpected(std::move(loaded).error());
    }
    if (!*loaded) {
        return std::unexpected(makeError(
            ErrorCode::IoFileNotFound,
            std::format("no template \"{}\" in {}", options.name, store.directory().string())));
    }
    return std::move(**loaded);
}

Result<CommandResult> templateList(const Context& /*context*/, const TemplateOptions& options) {
    const formats::TemplateStore store(templateDir(options));
    auto listing = store.list();
    if (!listing) {
        return std::unexpected(std::move(listing).error());
    }
    QJsonArray list;
    std::vector<std::vector<std::string>> rows;
    for (const formats::ConfigTemplate& t : listing->templates) {
        list.append(q(t.name));
        rows.push_back({t.name, std::to_string(t.config.fieldCount()), t.createdAtIso});
    }
    QJsonObject data;
    data[QStringLiteral("directory")] = q(store.directory().string());
    data[QStringLiteral("templates")] = list;
    std::string text = rows.empty()
                           ? std::format("No templates in {}.\n", store.directory().string())
                           : formatTable({"NAME", "SETTINGS", "CREATED"}, rows);
    for (const std::filesystem::path& skipped : listing->skipped) {
        text += std::format("Skipped (not a template): {}\n", skipped.string());
    }
    return CommandResult{.data = data, .humanText = std::move(text), .streamed = false};
}

Result<CommandResult> templateShow(const Context& /*context*/, const TemplateOptions& options) {
    auto t = loadTemplate(options);
    if (!t) {
        return std::unexpected(std::move(t).error());
    }
    QJsonObject data = templateJson(*t);
    std::string text = configText(t->config, true);
    if (options.showHex) {
        const std::string hex = formats::templateToHex(*t);
        data[QStringLiteral("hex")] = q(hex);
        text = hex + "\n";
    }
    return CommandResult{.data = data, .humanText = std::move(text), .streamed = false};
}

Result<CommandResult> templateSave(const Context& context, const TemplateOptions& options) {
    auto sections = parseSections(options.sections);
    if (!sections) {
        return std::unexpected(std::move(sections).error());
    }
    auto sticker = openSticker(context, options.nfc, KeyNeed::Owner);
    if (!sticker) {
        return std::unexpected(std::move(sticker).error());
    }
    const std::uint32_t serial = sticker->basic.serialNumber;
    proto::ConfigValues values;
    auto read = runOnSticker(
        *sticker, "template-save",
        [&values](sticker::StickerClient& client) -> Result<CommandResult> {
            auto config = client.config();
            if (!config) {
                return std::unexpected(std::move(config).error());
            }
            values = std::move(*config); // this thread waits on the future: no concurrent access
            return CommandResult{};
        });
    if (!read) {
        return std::unexpected(std::move(read).error());
    }
    formats::ConfigTemplate t;
    t.name = options.name;
    t.createdAtIso = isoNow();
    t.sourceSerial = serial;
    t.config = formats::curateTemplate(values, *sections);
    formats::TemplateStore store(templateDir(options));
    if (Status saved = store.save(t); !saved) {
        return std::unexpected(std::move(saved).error());
    }
    return CommandResult{.data = templateJson(t),
                         .humanText =
                             std::format("Template \"{}\" saved ({} settings) in {}.\n", t.name,
                                         t.config.fieldCount(), store.directory().string()),
                         .streamed = false};
}

Result<CommandResult> templateApply(const Context& context, const TemplateOptions& options) {
    auto t = loadTemplate(options);
    if (!t) {
        return std::unexpected(std::move(t).error());
    }
    if (options.save) {
        if (Status confirmed =
                confirmDestructive(context, options.yes,
                                   std::format("The template \"{}\" is applied and saved; the "
                                               "STICKER restarts. Continue? [y/N] ",
                                               t->name));
            !confirmed) {
            return std::unexpected(std::move(confirmed).error());
        }
    }
    auto sticker = openSticker(context, options.nfc, KeyNeed::Owner);
    if (!sticker) {
        return std::unexpected(std::move(sticker).error());
    }
    const proto::ConfigValues values = t->config;
    // Manager config_sections.dart: a template with alarms rewrites the whole alarm table.
    const bool alarmsReplace =
        formats::templateSections(values).contains(formats::TemplateSection::Alarms);
    const bool save = options.save;
    return runOnSticker(
        *sticker, "template-apply",
        [&values, save, alarmsReplace](sticker::StickerClient& client) -> Result<CommandResult> {
            auto result = client.setParam(values, save, alarmsReplace);
            if (!result) {
                return std::unexpected(std::move(result).error());
            }
            QJsonObject data = restartJson(result->restart);
            data[QStringLiteral("changed")] = static_cast<qint64>(result->fields);
            data[QStringLiteral("saved")] = save;
            return CommandResult{.data = data,
                                 .humanText =
                                     std::format("Applied {} settings.{}\n{}", result->fields,
                                                 save ? " Saved." : " Not saved (use --save).",
                                                 restartText(result->restart)),
                                 .streamed = false};
        });
}

Result<CommandResult> templateImport(const Context& /*context*/, const TemplateOptions& options) {
    formats::TemplateStore store(templateDir(options));
    Result<formats::ConfigTemplate> t = std::unexpected(makeError(ErrorCode::UsageInvalidArgument));
    if (!options.hex.empty()) {
        if (options.name.empty()) {
            return std::unexpected(usage("Give the template a name with --name."));
        }
        t = formats::templateFromHex(options.hex, options.name, isoNow());
        if (t) {
            if (Status saved = store.save(*t); !saved) {
                return std::unexpected(std::move(saved).error());
            }
        }
    } else if (!options.file.empty()) {
        t = store.importFile(std::filesystem::path(options.file));
    } else {
        return std::unexpected(usage("Give a template FILE or --hex HEX."));
    }
    if (!t) {
        return std::unexpected(std::move(t).error());
    }
    std::string text =
        std::format("Template \"{}\" imported ({} settings).\n", t->name, t->config.fieldCount());
    text += notesText(t->migrationNotes);
    return CommandResult{.data = templateJson(*t), .humanText = std::move(text), .streamed = false};
}

Result<CommandResult> templateExport(const Context& /*context*/, const TemplateOptions& options) {
    const formats::TemplateStore store(templateDir(options));
    if (Status exported = store.exportFile(options.name, std::filesystem::path(options.file));
        !exported) {
        return std::unexpected(std::move(exported).error());
    }
    QJsonObject data;
    data[QStringLiteral("file")] = q(options.file);
    return CommandResult{.data = data,
                         .humanText = std::format("Written to {}.\n", options.file),
                         .streamed = false};
}

Result<CommandResult> templateDelete(const Context& context, const TemplateOptions& options) {
    if (Status confirmed = confirmDestructive(
            context, options.yes,
            std::format("The template \"{}\" is deleted. Continue? [y/N] ", options.name));
        !confirmed) {
        return std::unexpected(std::move(confirmed).error());
    }
    formats::TemplateStore store(templateDir(options));
    if (Status removed = store.remove(options.name); !removed) {
        return std::unexpected(std::move(removed).error());
    }
    return CommandResult{.data = QJsonObject(), .humanText = "Deleted.\n", .streamed = false};
}

// ---- batch (ADR-0350)
// ----------------------------------------------------------------------------

struct BatchOptions {
    NfcOptions nfc;
    std::string out;
    std::string format = "json";
    std::uint32_t count = 0; // 0 = until Ctrl+C
};

// Waits until the reader reports no tag (the user lifts the STICKER), or stop.
void waitForRemoval(const Context& context, hw::pcsc::IPcscApi& api, const std::string& reader) {
    while (!context.stop.stop_requested()) {
        auto readers = hw::pcsc::enumerateReaders(api);
        if (!readers) {
            return;
        }
        const auto it = std::ranges::find(*readers, reader, &hw::pcsc::ReaderInfo::name);
        if (it == readers->end() || !it->tagPresent) {
            return;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(300));
    }
}

// The next STICKER of the batch; nullopt: none yet (keep waiting) or one without a key (reported).
Result<std::optional<StickerContext>> nextBatchSticker(const Context& context,
                                                       const BatchOptions& options) {
    auto sticker = openSticker(context, options.nfc, KeyNeed::Owner);
    if (sticker) {
        return std::optional<StickerContext>(std::move(*sticker));
    }
    if (sticker.error().code == ErrorCode::NfcNoTag ||
        sticker.error().code == ErrorCode::Cancelled) {
        return std::optional<StickerContext>{}; // keep waiting
    }
    if (sticker.error().code == ErrorCode::StickerUnknownDevice) {
        if (context.output != nullptr) {
            context.output->printError(sticker.error());
        }
        return std::optional<StickerContext>{};
    }
    return std::unexpected(std::move(sticker).error());
}

// Reads the configuration of a STICKER not seen yet into `devices` and reports it.
void readBatchConfig(const Context& context, StickerContext& sticker,
                     std::vector<formats::DeviceConfig>& devices,
                     std::vector<std::uint32_t>& seen) {
    const std::uint32_t serial = sticker.basic.serialNumber;
    if (std::ranges::find(seen, serial) != seen.end()) {
        return;
    }
    proto::ConfigValues config;
    auto read = runOnSticker(sticker, "batch",
                             [&config](sticker::StickerClient& client) -> Result<CommandResult> {
                                 auto values = client.config();
                                 if (!values) {
                                     return std::unexpected(std::move(values).error());
                                 }
                                 // The worker waits: the future synchronises.
                                 config = std::move(*values);
                                 return CommandResult{};
                             });
    QJsonObject event;
    event[QStringLiteral("serial")] = static_cast<qint64>(serial);
    if (read) {
        if (context.stickers != nullptr) { // ADR-0466: the read with its configuration
            context.stickers->keep(
                context.stickers->host().recordRead(serial, sticker.basic, config));
        }
        devices.push_back(deviceConfig(sticker.basic, sticker.device, std::move(config)));
        seen.push_back(serial);
        event[QStringLiteral("ok")] = true;
    } else {
        event[QStringLiteral("ok")] = false;
        event[QStringLiteral("error")] = q(idOf(read.error().code));
    }
    if (context.output != nullptr) {
        context.output->printEvent(
            event, read ? std::format("{}  read ({} so far)\n", serial, devices.size())
                        : std::format("{}  {}\n", serial, read.error().message));
    }
}

Result<CommandResult> batchResult(const BatchOptions& options,
                                  const std::vector<formats::DeviceConfig>& devices) {
    QJsonObject data;
    data[QStringLiteral("devices")] = static_cast<qint64>(devices.size());
    std::string text =
        std::format("{} STICKER{} read.\n", devices.size(), devices.size() == 1 ? "" : "s");
    if (!options.out.empty() && !devices.empty()) {
        const std::string file =
            options.format == "csv"
                ? formats::buildConfigExportCsv(devices, formats::allExportSections())
                : formats::buildConfigExportJson(devices, isoNow());
        if (Status written = writeTextFile(options.out, file); !written) {
            return std::unexpected(std::move(written).error());
        }
        data[QStringLiteral("file")] = q(options.out);
        text += std::format("Written to {}.\n", options.out);
    }
    return CommandResult{.data = data, .humanText = std::move(text), .streamed = true};
}

Result<CommandResult> batchScan(const Context& context, const BatchOptions& options) {
    if (options.format != "json" && options.format != "csv") {
        return std::unexpected(usage("--format is json or csv."));
    }
    std::vector<formats::DeviceConfig> devices;
    std::vector<std::uint32_t> seen;
    if (context.mode == OutputMode::Human) {
        std::cerr << "Place the STICKERs on the reader one after another; Ctrl+C ends.\n";
    }
    while (!context.stop.stop_requested() &&
           (options.count == 0 || devices.size() < options.count)) {
        auto next = nextBatchSticker(context, options);
        if (!next) {
            return std::unexpected(std::move(next).error());
        }
        if (!*next) {
            continue;
        }
        StickerContext& sticker = **next;
        readBatchConfig(context, sticker, devices, seen);
        sticker.session->close();
        if (options.count != 0 && devices.size() >= options.count) {
            break;
        }
        waitForRemoval(context, *sticker.api, sticker.reader);
    }
    return batchResult(options, devices);
}

// ---- batch change (plan 0068 A4, ADR-0465, ADR-0468)
// ---------------------------------------------

struct BatchChangeOptions {
    NfcOptions nfc;
    std::vector<std::string> assignments; // KEY=VALUE
    std::string from;                     // --from FILE (a config file with one entry)
    std::string templateName;             // --template NAME
    std::string dir;                      // --dir (templates; default <AppData>/templates)
    std::uint32_t count = 0;              // 0 = until Ctrl+C
    std::string report;                   // --report FILE (CSV)
    bool yes = false;
};

// The selection of `batch change`: the template, then the file, then KEY=VALUE (wins). A setting
// named with KEY=VALUE that cannot be changed in a batch is an error; one that comes from the
// template or the file is left out with a note on stderr. ADR-0469: the per-device LoRaWAN
// settings (DevEUI, JoinEUI, DevAddr, the four keys) as KEY=VALUE are a usage error; from the
// template or the file they are left out and one stderr line names them.
Result<device::StickerBatchSelection> batchSelection(const Context& context,
                                                     const BatchChangeOptions& options) {
    if (Status refused = refusePerDeviceAssignments(options.assignments); !refused) {
        return std::unexpected(std::move(refused).error());
    }
    auto assigned = parseAssignments(options.assignments);
    if (!assigned) {
        return std::unexpected(std::move(assigned).error());
    }
    proto::ConfigValues values;
    if (!options.templateName.empty()) {
        TemplateOptions t;
        t.dir = options.dir;
        t.name = options.templateName;
        auto loaded = loadTemplate(t);
        if (!loaded) {
            return std::unexpected(std::move(loaded).error());
        }
        values = loaded->config;
    }
    auto read = readFromFile(options.from);
    if (!read) {
        return std::unexpected(std::move(read).error());
    }
    if (*read) {
        const formats::ConfigFile& file = **read;
        if (file.devices.size() != 1) {
            return std::unexpected(
                usage(std::format("{} has {} configurations; --from needs a file with one.",
                                  options.from, file.devices.size())));
        }
        const std::string notes = notesText(file.devices.front().notes);
        if (!notes.empty() && context.mode == OutputMode::Human) {
            std::cerr << notes;
        }
        values.merge(file.devices.front().config);
    }
    device::BatchSelectionFromConfig from = device::batchSelectionFrom(values);
    if (!from.perDevice.empty()) {
        // Every output mode: stderr is not the JSON channel. The engine's list, so the GUI's Fill
        // from template / file and the CLI name the same settings (ADR-0469).
        std::cerr << std::format("Not taken over, they belong to one STICKER: {}\n",
                                 joined(from.perDevice));
    }
    std::vector<std::string> otherDropped = from.dropped;
    std::erase_if(otherDropped, [&from](const std::string& name) {
        return std::ranges::find(from.perDevice, name) != from.perDevice.end();
    });
    if (!otherDropped.empty() && context.mode == OutputMode::Human) {
        std::cerr << std::format("Left out (cannot be changed in a batch): {}\n",
                                 joined(otherDropped));
    }
    device::BatchSelectionFromConfig direct = device::batchSelectionFrom(*assigned);
    if (!direct.dropped.empty()) {
        return std::unexpected(usage(std::format(
            "{} cannot be changed in a batch (1-Wire slots and settings that are not writable "
            "over NFC are changed one STICKER at a time).",
            joined(direct.dropped))));
    }
    device::StickerBatchSelection selection = std::move(from.selection);
    selection.settings.merge(direct.selection.settings);
    if (direct.selection.replaceAlarms) {
        selection.replaceAlarms = true;
        selection.alarmRules = std::move(direct.selection.alarmRules);
    }
    if (selection.empty()) {
        return std::unexpected(
            usage("Give at least one KEY=VALUE, --template NAME or --from FILE."));
    }
    if (Status valid = device::validateBatchSelection(selection); !valid) {
        return std::unexpected(std::move(valid).error());
    }
    return selection;
}

// One line per STICKER.
std::string batchLine(const device::StickerBatchResult& r) {
    std::string who = r.serial ? std::to_string(*r.serial) : std::string("(unknown)");
    if (!r.name.empty()) {
        who += "  (" + r.name + ")";
    }
    switch (r.outcome) {
    case device::StickerBatchOutcome::Unchanged:
        return std::format("{}  already has these settings\n", who);
    case device::StickerBatchOutcome::Written:
        return std::format("{}  changed: {}; the STICKER restarts\n", who, joined(r.changed));
    case device::StickerBatchOutcome::NotConfirmed:
        return std::format("{}  not confirmed: place it again to check\n", who);
    case device::StickerBatchOutcome::Failed:
        break;
    }
    return std::format("{}  failed: {}\n", who, r.error ? r.error->message : std::string());
}

QJsonObject batchEvent(const device::StickerBatchResult& r) {
    QJsonObject event;
    event[QStringLiteral("serial")] =
        r.serial ? QJsonValue(static_cast<qint64>(*r.serial)) : QJsonValue();
    event[QStringLiteral("name")] = q(r.name);
    event[QStringLiteral("firmware")] = q(r.firmware);
    event[QStringLiteral("result")] = q(device::batchOutcomeId(r.outcome));
    QJsonArray changed;
    for (const std::string& name : r.changed) {
        changed.append(q(name));
    }
    event[QStringLiteral("changed")] = changed;
    if (r.error) {
        event[QStringLiteral("error")] = q(idOf(r.error->code));
    }
    return event;
}

// Opens a session on `reader` and waits for a tag (Ctrl+C closes it).
Result<std::unique_ptr<device::StickerSession>>
openBatchSession(const Context& context, device::SessionRegistry& registry,
                 const std::shared_ptr<hw::pcsc::IPcscApi>& api, const std::string& reader,
                 const NfcOptions& options, Result<proto::BasicInfo>& basic) {
    const auto wait =
        std::chrono::milliseconds(static_cast<std::int64_t>(options.waitSeconds * 1000));
    auto session = device::StickerSession::create(
        registry, device::StickerSession::Options{.api = api,
                                                  .reader = reader,
                                                  .profile = nullptr,
                                                  .tagWait = wait,
                                                  .expectedSerial = options.serial,
                                                  .onStateChanged = {}});
    if (!session) {
        return std::unexpected(std::move(session).error());
    }
    std::future<Result<proto::BasicInfo>> opened = (*session)->open();
    while (opened.wait_for(std::chrono::milliseconds(100)) != std::future_status::ready) {
        if (context.stop.stop_requested()) {
            (*session)->close(); // cancels the wait
        }
    }
    try {
        basic = opened.get();
    } catch (const std::future_error&) {
        basic = std::unexpected(makeError(ErrorCode::Cancelled, "closed"));
    }
    return std::move(*session);
}

// Runs the change on the opened STICKER and waits for it (Ctrl+C closes the session).
device::StickerBatchResult changeOnSticker(const Context& context,
                                           device::StickerBatchChange& engine,
                                           device::StickerSession& session,
                                           const proto::BasicInfo& basic) {
    std::future<Result<device::StickerBatchResult>> pending = engine.change(session, basic);
    while (pending.wait_for(std::chrono::milliseconds(100)) != std::future_status::ready) {
        if (context.stop.stop_requested()) {
            session.close(); // cancels the operation
            break;
        }
    }
    Result<device::StickerBatchResult> got =
        std::unexpected(makeError(ErrorCode::Cancelled, "the STICKER session was closed"));
    try {
        got = pending.get();
    } catch (const std::future_error&) {
        got = std::unexpected(makeError(ErrorCode::Cancelled, "the job was dropped by the close"));
    }
    return got ? std::move(*got)
               : device::StickerBatchChange::failed(std::move(got).error(), basic.serialNumber, {},
                                                    device::stickerFirmwareText(basic));
}

// ADR-0024: the exit code of a run is the category of its worst failure (the highest exit code;
// a STICKER whose write was not confirmed counts as a failure).
std::optional<Error> worstFailure(const std::vector<device::StickerBatchResult>& rows) {
    std::optional<Error> worst;
    for (const device::StickerBatchResult& r : rows) {
        if (!r.error || (r.outcome != device::StickerBatchOutcome::Failed &&
                         r.outcome != device::StickerBatchOutcome::NotConfirmed)) {
            continue;
        }
        if (!worst ||
            exitCodeFor(categoryOf(r.error->code)) > exitCodeFor(categoryOf(worst->code))) {
            worst = *r.error;
        }
    }
    return worst;
}

Result<CommandResult> batchSummary(const std::vector<device::StickerBatchResult>& rows,
                                   const std::string& report);

// ADR-0466: every result of `batch change` is recorded in the database (not waited for).
class CliBatchRecorder final : public device::IStickerBatchRecorder {
public:
    explicit CliBatchRecorder(StickerStore& store) : m_store(&store) {}
    void recordBatchResult(const device::StickerBatchResult& result,
                           const device::StickerBatchSelection& selection) override {
        if (auto record = device::batchResultRecord(result, selection)) {
            m_store->keep(m_store->host().recordResult(record->serial, std::move(record->resultId),
                                                       std::move(record->written)));
        }
    }

private:
    StickerStore* m_store;
};

// The keys and the recorder of a `batch change` run (the database of saved STICKERs).
struct BatchKeys {
    std::unique_ptr<stickerdb::HostKeyProvider> provider; // null: no database in this process
    std::unique_ptr<CliBatchRecorder> recorder;
};

// The engine of `batch change`: the selection, the database and the confirmation.
Result<device::StickerBatchChange> batchEngine(const Context& context,
                                               const BatchChangeOptions& options, BatchKeys& keys) {
    auto selection = batchSelection(context, options);
    if (!selection) {
        return std::unexpected(std::move(selection).error());
    }
    if (Status confirmed = confirmDestructive(
            context, options.yes,
            std::format("Each STICKER placed on the reader gets {} setting{} where they differ, "
                        "saves them and restarts. Continue? [y/N] ",
                        selection->count(), selection->count() == 1 ? "" : "s"));
        !confirmed) {
        return std::unexpected(std::move(confirmed).error());
    }
    if (context.stickers != nullptr) {
        keys.provider = std::make_unique<stickerdb::HostKeyProvider>(context.stickers->host());
        keys.recorder = std::make_unique<CliBatchRecorder>(*context.stickers);
    }
    return device::StickerBatchChange::create(
        device::StickerBatchChange::Options{.selection = std::move(*selection),
                                            .keys = keys.provider.get(),
                                            .recorder = keys.recorder.get()});
}

// One opened STICKER of `batch change`: the read is recorded (ADR-0466); a database error (keys
// locked, busy) is the row's error, not "no key"; otherwise the change runs.
device::StickerBatchResult changeOnOpened(const Context& context,
                                          device::StickerBatchChange& engine, const BatchKeys& keys,
                                          device::StickerSession& session,
                                          const proto::BasicInfo& basic) {
    if (context.stickers != nullptr) {
        context.stickers->keep(
            context.stickers->host().recordRead(basic.serialNumber, basic, std::nullopt));
    }
    if (keys.provider) {
        if (auto looked = keys.provider->lookup(basic.serialNumber); !looked) {
            return device::StickerBatchChange::failed(std::move(looked).error(), basic.serialNumber,
                                                      {}, device::stickerFirmwareText(basic));
        }
    }
    return changeOnSticker(context, engine, session, basic);
}

Result<CommandResult> batchChange(const Context& context, const BatchChangeOptions& options) {
    BatchKeys keys;
    auto engine = batchEngine(context, options, keys);
    if (!engine) {
        return std::unexpected(std::move(engine).error());
    }
    auto api = device::createPcscApi();
    if (!api) {
        return std::unexpected(std::move(api).error());
    }
    auto readers = listNfcReaders(**api);
    if (!readers) {
        return std::unexpected(std::move(readers).error());
    }
    auto reader = chooseReader(*readers, options.nfc.reader);
    if (!reader) {
        return std::unexpected(std::move(reader).error());
    }
    device::SessionRegistry registry;
    if (context.mode == OutputMode::Human) {
        std::cerr << "Place the STICKERs on the reader one after another; Ctrl+C ends.\n";
    }
    std::vector<device::StickerBatchResult> rows;
    const std::size_t limit = options.count == 0
                                  ? device::maxBatchRows
                                  : std::min<std::size_t>(options.count, device::maxBatchRows);
    while (!context.stop.stop_requested() && rows.size() < limit) {
        Result<proto::BasicInfo> basic = std::unexpected(Error{});
        auto session = openBatchSession(context, registry, *api, *reader, options.nfc, basic);
        if (!session) {
            return std::unexpected(std::move(session).error());
        }
        std::optional<device::StickerBatchResult> row;
        if (basic) {
            row = changeOnOpened(context, *engine, keys, **session, *basic);
        } else if (device::classifyBatchOpenError(basic.error().code) ==
                   device::BatchOpenError::Device) {
            row = device::StickerBatchChange::failed(std::move(basic).error());
        } else if (device::classifyBatchOpenError(basic.error().code) ==
                   device::BatchOpenError::Reader) {
            (*session)->close();
            return std::unexpected(std::move(basic).error());
        }
        (*session)->close(); // MB_EN cleared; a written STICKER restarts on its own
        if (!row) {
            continue; // no tag yet, or Ctrl+C
        }
        engine->record(*row);
        if (context.output != nullptr) {
            context.output->printEvent(batchEvent(*row), batchLine(*row));
        }
        rows.push_back(std::move(*row));
        if (rows.size() >= limit) {
            break;
        }
        waitForRemoval(context, **api, *reader);
    }
    return batchSummary(rows, options.report);
}

// The summary of a run (the final envelope) and the --report file.
Result<CommandResult> batchSummary(const std::vector<device::StickerBatchResult>& rows,
                                   const std::string& report) {
    const auto counted = [&rows](device::StickerBatchOutcome outcome) {
        return static_cast<qint64>(
            std::ranges::count(rows, outcome, &device::StickerBatchResult::outcome));
    };
    QJsonObject data;
    data[QStringLiteral("changed")] = counted(device::StickerBatchOutcome::Written);
    data[QStringLiteral("unchanged")] = counted(device::StickerBatchOutcome::Unchanged);
    data[QStringLiteral("notConfirmed")] = counted(device::StickerBatchOutcome::NotConfirmed);
    data[QStringLiteral("failed")] = counted(device::StickerBatchOutcome::Failed);
    std::string text = std::format(
        "Changed {} · Already set {} · Failed {}{}\n",
        counted(device::StickerBatchOutcome::Written),
        counted(device::StickerBatchOutcome::Unchanged),
        counted(device::StickerBatchOutcome::Failed),
        counted(device::StickerBatchOutcome::NotConfirmed) > 0
            ? std::format(" · Not confirmed {}", counted(device::StickerBatchOutcome::NotConfirmed))
            : std::string());
    if (!report.empty()) {
        if (Status written = writeTextFile(report, device::buildBatchReportCsv(rows)); !written) {
            return std::unexpected(std::move(written).error());
        }
        data[QStringLiteral("report")] = q(report);
        text += std::format("Report written to {}.\n", report);
    }
    // Not `streamed`: the summary is the final envelope after the per-STICKER lines, and the
    // exit code is the worst failure's (main() exits 0 for streamed results).
    return CommandResult{.data = data,
                         .humanText = std::move(text),
                         .streamed = false,
                         .failure = worstFailure(rows)};
}

template <class Options>
void onCommand(CLI::App* command, CommandSlot& slot, const std::shared_ptr<Options>& options,
               Result<CommandResult> (*fn)(const Context&, const Options&)) {
    command->callback([&slot, options, fn] {
        slot.command = [options, fn](const Context& context) { return fn(context, *options); };
    });
}

} // namespace

void registerStickerCommands(CLI::App& app, CommandSlot& slot, const GlobalOptions& globals) {
    CLI::App* sticker =
        app.add_subcommand("sticker", "HARDWARIO STICKER: configuration and commands over NFC; "
                                      "`app`: firmware over J-Link");
    sticker->require_subcommand(1);

    const auto simple =
        [&slot, sticker](const char* name, const char* help,
                         Result<CommandResult> (*fn)(const Context&, const BasicOptions&)) {
            auto options = std::make_shared<BasicOptions>();
            CLI::App* command = sticker->add_subcommand(name, help);
            addNfcOptions(*command, options->nfc);
            onCommand(command, slot, options, fn);
        };
    simple("basic-info", "Serial, firmware and nonce counter (no key needed)", basicInfo);
    simple("claim-info", "Serial and claim token while the claim window is open (no key needed)",
           claimInfo);
    simple("info", "Device info and status", info);
    simple("radio-state", "Radio link state and counters", radioState);
    auto lrwOptions = std::make_shared<OutOptions>();
    CLI::App* lrw =
        sticker->add_subcommand("lrw-keys", "LoRaWAN identity and keys from the configuration");
    addNfcOptions(*lrw, lrwOptions->nfc);
    lrw->add_option("--out", lrwOptions->out,
                    "Write them to FILE (.json, .csv or .txt, Manager format)")
        ->option_text("FILE");
    onCommand(lrw, slot, lrwOptions, lrwKeys);

    CLI::App* config = sticker->add_subcommand("config", "Read or change the configuration");
    config->require_subcommand(1);
    auto getOptions = std::make_shared<ConfigGetOptions>();
    CLI::App* get = config->add_subcommand("get", "Read the configuration");
    addNfcOptions(*get, getOptions->nfc);
    get->add_option("--section", getOptions->section,
                    "Only one section (lorawan, application, sensors, alarms, p2p)")
        ->option_text("S");
    get->add_option("--out", getOptions->out,
                    "Write a config export (.json or .csv, Manager format, with the LoRaWAN keys)")
        ->option_text("FILE");
    get->add_flag("--with-keys", getOptions->withKeys,
                  "Show the LoRaWAN keys (hidden as " + std::string(sticker::hiddenKeyMarker) +
                      " without it)");
    onCommand(get, slot, getOptions, configGet);
    auto setOptions = std::make_shared<ConfigSetOptions>();
    CLI::App* set = config->add_subcommand(
        "set", "Change settings (KEY=VALUE, e.g. application.interval_report=900)");
    addNfcOptions(*set, setOptions->nfc);
    set->add_option("assignments", setOptions->assignments,
                    "KEY=VALUE pairs (LoRaWAN keys only with --from FILE)");
    set->add_option("--from", setOptions->from,
                    "Settings from a config file (Manager export, .json or .csv; KEY=VALUE wins)")
        ->option_text("FILE");
    set->add_flag("--save", setOptions->save, "Save the settings (the STICKER restarts)");
    set->add_flag("-y,--yes", setOptions->yes, "Do not ask before saving");
    onCommand(set, slot, setOptions, configSet);

    CLI::App* param = sticker->add_subcommand("param", "Read selected settings");
    param->require_subcommand(1);
    auto paramOptions = std::make_shared<ParamGetOptions>();
    CLI::App* paramGetCommand = param->add_subcommand("get", "Read the named settings (get_param)");
    addNfcOptions(*paramGetCommand, paramOptions->nfc);
    paramGetCommand
        ->add_option("settings", paramOptions->keys, "Setting names (e.g. lorawan.lrw_region)")
        ->required();
    onCommand(paramGetCommand, slot, paramOptions, paramGet);

    auto historyOptions = std::make_shared<HistoryOptions>();
    CLI::App* historyCommand = sticker->add_subcommand("history", "Read the measurement history");
    addNfcOptions(*historyCommand, historyOptions->nfc);
    historyCommand->add_option("--max-pages", historyOptions->maxPages, "Pages to read at most")
        ->capture_default_str()
        ->check(CLI::Range(1U, 4000U));
    historyCommand
        ->add_option("--out", historyOptions->out, "Write the history as CSV (Manager columns)")
        ->option_text("FILE");
    historyCommand->add_option("--from", historyOptions->from, "Start time (UNIX seconds)")
        ->option_text("T");
    historyCommand->add_option("--to", historyOptions->to, "End time (UNIX seconds)")
        ->option_text("T");
    onCommand(historyCommand, slot, historyOptions, history);

    CLI::App* w1 = sticker->add_subcommand("w1", "1-Wire bus and slots");
    w1->require_subcommand(1);
    auto scanOptions = std::make_shared<BasicOptions>();
    CLI::App* scan = w1->add_subcommand("scan", "List the devices on the 1-Wire bus");
    addNfcOptions(*scan, scanOptions->nfc);
    onCommand(scan, slot, scanOptions, w1Scan);
    auto assignOptions = std::make_shared<W1Options>();
    CLI::App* assign =
        w1->add_subcommand("assign", "Assign a ROM to a slot (saved; the STICKER restarts)");
    addNfcOptions(*assign, assignOptions->nfc);
    assign->add_option("slot", assignOptions->slot, "Slot 1 to 4")->required();
    assign->add_option("rom", assignOptions->rom, "ROM, 16 hex digits")->required();
    assign->add_flag("-y,--yes", assignOptions->yes, "Do not ask");
    assign->callback([&slot, assignOptions] {
        slot.command = [assignOptions](const Context& c) {
            return w1Slot(c, *assignOptions, true);
        };
    });
    auto clearOptions = std::make_shared<W1Options>();
    CLI::App* clear = w1->add_subcommand("clear", "Clear a slot (saved; the STICKER restarts)");
    addNfcOptions(*clear, clearOptions->nfc);
    clear->add_option("slot", clearOptions->slot, "Slot 1 to 4")->required();
    clear->add_flag("-y,--yes", clearOptions->yes, "Do not ask");
    clear->callback([&slot, clearOptions] {
        slot.command = [clearOptions](const Context& c) { return w1Slot(c, *clearOptions, false); };
    });

    auto commandOptions = std::make_shared<CommandOptions>();
    CLI::App* command = sticker->add_subcommand(
        "command", "Run a command: sample, clock-sync, join, buzzer, save, reboot, reset-counters, "
                   "calibration, device-reset, lrw-reset, factory-reset");
    addNfcOptions(*command, commandOptions->nfc);
    command->add_option("name", commandOptions->name, "Command")->required();
    command->add_option("--kind", commandOptions->kind, "buzzer: melody (0 stop, 1-3)")
        ->capture_default_str();
    command->add_option("--repeat", commandOptions->repeat, "buzzer: repeat every N seconds")
        ->option_text("N");
    command->add_flag("-y,--yes", commandOptions->yes, "Do not ask before destructive commands");
    onCommand(command, slot, commandOptions, namedCommand);

    auto keyOptions = std::make_shared<KeyOptions>();
    CLI::App* setKey = sticker->add_subcommand(
        "set-key", "Give the STICKER a new random secret key (saved in Monitor's database)");
    addNfcOptions(*setKey, keyOptions->nfc);
    setKey->add_flag("-y,--yes", keyOptions->yes, "Do not ask");
    setKey->callback([&slot, keyOptions] {
        slot.command = [keyOptions](const Context& c) { return changeKey(c, *keyOptions, false); };
    });
    auto vendorOptions = std::make_shared<KeyOptions>();
    CLI::App* vendorReset = sticker->add_subcommand(
        "vendor-reset",
        "Vendor reset with the vendor token and a new random secret key (saved in Monitor's "
        "database)");
    addNfcOptions(*vendorReset, vendorOptions->nfc);
    vendorReset->add_flag("-y,--yes", vendorOptions->yes, "Do not ask");
    vendorReset->callback([&slot, vendorOptions] {
        slot.command = [vendorOptions](const Context& c) {
            return changeKey(c, *vendorOptions, true);
        };
    });

    auto claimOptions = std::make_shared<ClaimActiveOptions>();
    CLI::App* claim = sticker->add_subcommand(
        "claim-active", "Open the claim window again (optionally with a new claim token)");
    addNfcOptions(*claim, claimOptions->nfc);
    claim->add_option("--token", claimOptions->token, "New claim token, 32 hex digits")
        ->option_text("HEX");
    claim->add_flag("-y,--yes", claimOptions->yes, "Do not ask");
    onCommand(claim, slot, claimOptions, claimActive);
    // templates
    CLI::App* templates =
        sticker->add_subcommand("template", "Configuration templates (files, Manager format)");
    templates->require_subcommand(1);
    const auto templateCommand =
        [&slot, templates](const char* name, const char* help,
                           Result<CommandResult> (*fn)(const Context&, const TemplateOptions&),
                           const std::function<void(CLI::App&, TemplateOptions&)>& extra) {
            auto options = std::make_shared<TemplateOptions>();
            CLI::App* command = templates->add_subcommand(name, help);
            command
                ->add_option("--dir", options->dir,
                             "Template folder (default: in the application data)")
                ->option_text("DIR");
            extra(*command, *options);
            onCommand(command, slot, options, fn);
        };
    templateCommand("list", "List the templates", templateList, [](CLI::App&, TemplateOptions&) {});
    templateCommand("show", "Show a template (--hex: the share string)", templateShow,
                    [](CLI::App& c, TemplateOptions& o) {
                        c.add_option("name", o.name, "Template name")->required();
                        c.add_flag("--hex", o.showHex, "Print the hex share string");
                    });
    templateCommand("save", "Save the configuration of the STICKER as a template", templateSave,
                    [](CLI::App& c, TemplateOptions& o) {
                        addNfcOptions(c, o.nfc);
                        c.add_option("name", o.name, "Template name")->required();
                        c.add_option(
                             "--sections", o.sections,
                             "Sections: lorawan,interval,sensors,history,alarms (default: all)")
                            ->option_text("LIST");
                    });
    templateCommand("apply", "Apply a template to the STICKER", templateApply,
                    [](CLI::App& c, TemplateOptions& o) {
                        addNfcOptions(c, o.nfc);
                        c.add_option("name", o.name, "Template name")->required();
                        c.add_flag("--save", o.save, "Save the settings (the STICKER restarts)");
                        c.add_flag("-y,--yes", o.yes, "Do not ask before saving");
                    });
    templateCommand("import", "Import a template file or a hex share string", templateImport,
                    [](CLI::App& c, TemplateOptions& o) {
                        c.add_option("file", o.file, "Template file (.json)");
                        c.add_option("--hex", o.hex, "Hex share string")->option_text("HEX");
                        c.add_option("--name", o.name, "Name of a template imported from --hex")
                            ->option_text("NAME");
                    });
    templateCommand("export", "Write a template to a file", templateExport,
                    [](CLI::App& c, TemplateOptions& o) {
                        c.add_option("name", o.name, "Template name")->required();
                        c.add_option("file", o.file, "Output file")->required();
                    });
    templateCommand("delete", "Delete a template", templateDelete,
                    [](CLI::App& c, TemplateOptions& o) {
                        c.add_option("name", o.name, "Template name")->required();
                        c.add_flag("-y,--yes", o.yes, "Do not ask");
                    });

    // batch
    CLI::App* batch = sticker->add_subcommand("batch", "Work with many STICKERs one after another");
    batch->require_subcommand(1);
    auto batchOptions = std::make_shared<BatchOptions>();
    CLI::App* scanBatch = batch->add_subcommand(
        "scan", "Read the configuration of each STICKER placed on the reader, until Ctrl+C");
    addNfcOptions(*scanBatch, batchOptions->nfc);
    scanBatch->add_option("--out", batchOptions->out, "Write the configurations (Manager export)")
        ->option_text("FILE");
    scanBatch->add_option("--format", batchOptions->format, "json or csv")->capture_default_str();
    scanBatch
        ->add_option("--count", batchOptions->count, "Stop after N STICKERs (0 = until Ctrl+C)")
        ->capture_default_str();
    onCommand(scanBatch, slot, batchOptions, batchScan);
    // Plan 0068 A4 (ADR-0465, ADR-0468).
    auto changeOptions = std::make_shared<BatchChangeOptions>();
    CLI::App* changeBatch = batch->add_subcommand(
        "change", "Change the given settings on each STICKER placed on the reader: read, write "
                  "only what differs (saved; the STICKER restarts), until Ctrl+C");
    addNfcOptions(*changeBatch, changeOptions->nfc);
    changeBatch->add_option("assignments", changeOptions->assignments,
                            "KEY=VALUE pairs (e.g. application.interval_report=900)");
    changeBatch
        ->add_option("--from", changeOptions->from,
                     "Settings from a config file with one configuration (KEY=VALUE wins)")
        ->option_text("FILE");
    changeBatch->add_option("--template", changeOptions->templateName, "Settings from a template")
        ->option_text("NAME");
    changeBatch
        ->add_option("--dir", changeOptions->dir,
                     "Template folder (default: in the application data)")
        ->option_text("DIR");
    changeBatch
        ->add_option("--count", changeOptions->count,
                     "Stop after N STICKERs (0 = until Ctrl+C; at most 1000)")
        ->capture_default_str();
    changeBatch
        ->add_option("--report", changeOptions->report,
                     "Write the results as CSV (serial, name, result, changed settings, error, "
                     "time)")
        ->option_text("FILE");
    changeBatch->add_flag("-y,--yes", changeOptions->yes, "Do not ask before starting");
    onCommand(changeBatch, slot, changeOptions, batchChange);

    // Plan 0068: the database of saved STICKERs (phase C: import).
    registerStickerDbCommands(*sticker, slot);

    // Plan 0058 (ADR-0409): the J-Link target `app` (no NFC reader is used by these).
    registerStickerAppCommands(*sticker, slot, globals);
}

} // namespace hwio::cli
