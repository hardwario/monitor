#include "hwio/device/sticker_batch_change.h"

#include "hwio/core/error.h"
#include "hwio/core/result.h"
#include "hwio/device/sticker_session.h"
#include "hwio/sticker/config_schema.h"
#include "hwio/sticker/formats/alarm_rules.h"
#include "hwio/sticker/formats/csv.h"
#include "hwio/sticker/key_provider.h"
#include "hwio/sticker/proto/messages.h"
#include "hwio/sticker/proto/wire.h"
#include "hwio/sticker/sticker_client.h"

#include <chrono>
#include <cstdint>
#include <expected>
#include <format>
#include <future>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace hwio::device {

namespace {

namespace formats = sticker::formats;
using sticker::Setting;
using sticker::proto::ConfigGroup;
using sticker::proto::ConfigValues;
using sticker::proto::FieldValue;

Error invalid(std::string detail) {
    return makeError(ErrorCode::UsageInvalidArgument, std::move(detail));
}

// sensor1_rom .. sensor4_rom, sensor1_type .. sensor4_type (plan 0068 D8).
bool isW1Slot(const Setting& setting) {
    const std::string_view name = setting.name;
    if (setting.group != ConfigGroup::Sensors || name.size() < 9 || !name.starts_with("sensor")) {
        return false;
    }
    const char slot = name[6];
    const std::string_view rest = name.substr(7);
    return slot >= '1' && slot <= '4' && (rest == "_rom" || rest == "_type");
}

std::optional<formats::AlarmRule> ruleOf(const FieldValue* value) {
    const auto* bytes = value != nullptr ? std::get_if<sticker::proto::Bytes>(value) : nullptr;
    return bytes != nullptr ? formats::decodeAlarmRule(*bytes) : std::nullopt;
}

std::string fieldName(ConfigGroup group, std::uint32_t field) {
    const Setting* setting = sticker::findSetting(group, field);
    return setting != nullptr ? sticker::settingKey(*setting)
                              : std::format("{}.{}", sticker::proto::configGroupName(group), field);
}

std::string isoTime(std::chrono::system_clock::time_point at) {
    return std::format("{:%FT%TZ}", std::chrono::floor<std::chrono::seconds>(at));
}

} // namespace

bool isAlarmRule(const Setting& setting) {
    return setting.group == ConfigGroup::Alarms && setting.field >= formats::alarmRuleField(0) &&
           setting.field < formats::alarmRuleField(0) + formats::alarmRuleCount;
}

bool batchSelectable(const Setting& setting) {
    return setting.group.has_value() && setting.onWire && setting.nfcWritable &&
           !isW1Slot(setting) && !sticker::isPerDeviceSetting(setting) && !isAlarmRule(setting);
}

namespace {

// One setting of the selection (not an alarm rule).
[[nodiscard]] Status validateBatchSetting(ConfigGroup group, std::uint32_t field,
                                          const sticker::proto::FieldValue& value) {
    const Setting* setting = sticker::findSetting(group, field);
    if (setting != nullptr && sticker::isPerDeviceSetting(*setting)) {
        // ADR-0469: the same value on every STICKER would be wrong.
        return std::unexpected(
            invalid(std::format("{} belongs to one STICKER and cannot be changed in a batch",
                                fieldName(group, field))));
    }
    if (setting == nullptr || !batchSelectable(*setting)) {
        return std::unexpected(
            invalid(std::format("{} cannot be changed in a batch", fieldName(group, field))));
    }
    return sticker::validateSettingValue(*setting, value);
}

} // namespace

Status validateBatchSelection(const StickerBatchSelection& selection) {
    if (selection.empty()) {
        return std::unexpected(invalid("no setting is selected"));
    }
    for (const auto& [group, fields] : selection.settings.groups) {
        for (const auto& [field, value] : fields) {
            if (Status valid = validateBatchSetting(group, field, value); !valid) {
                return valid;
            }
        }
    }
    for (const auto& [group, fields] : selection.alarmRules.groups) {
        for (const auto& [field, value] : fields) {
            const Setting* setting = sticker::findSetting(group, field);
            if (setting == nullptr || !isAlarmRule(*setting)) {
                return std::unexpected(
                    invalid(std::format("{} is not an alarm rule", fieldName(group, field))));
            }
            if (!selection.replaceAlarms) {
                return std::unexpected(invalid("alarm rules without the alarm table selected"));
            }
            if (Status valid = sticker::validateSettingValue(*setting, value); !valid) {
                return valid;
            }
        }
    }
    return {};
}

BatchSelectionFromConfig batchSelectionFrom(const ConfigValues& config) {
    BatchSelectionFromConfig out;
    for (const auto& [group, fields] : config.groups) {
        for (const auto& [field, value] : fields) {
            const Setting* setting = sticker::findSetting(group, field);
            if (setting != nullptr && isAlarmRule(*setting)) {
                out.selection.replaceAlarms = true;
                out.selection.alarmRules.set(group, field, value);
            } else if (setting != nullptr && batchSelectable(*setting)) {
                out.selection.settings.set(group, field, value);
            } else {
                out.dropped.push_back(fieldName(group, field));
                if (setting != nullptr && sticker::isPerDeviceSetting(*setting)) {
                    out.perDevice.push_back(fieldName(group, field));
                }
            }
        }
    }
    return out;
}

BatchDifferences batchDifferences(const ConfigValues& device,
                                  const StickerBatchSelection& selection) {
    BatchDifferences diff;
    for (const auto& [group, fields] : selection.settings.groups) {
        for (const auto& [field, value] : fields) {
            const FieldValue* current = device.find(group, field);
            if (current == nullptr || *current != value) {
                diff.write.set(group, field, value);
                diff.changed.push_back(fieldName(group, field));
            }
        }
    }
    if (selection.replaceAlarms) {
        bool differs = false;
        for (std::uint32_t index = 0; index < formats::alarmRuleCount && !differs; ++index) {
            const std::uint32_t field = formats::alarmRuleField(index);
            differs = ruleOf(device.find(ConfigGroup::Alarms, field)) !=
                      ruleOf(selection.alarmRules.find(ConfigGroup::Alarms, field));
        }
        if (differs) {
            // alarms_replace clears the table first: the whole selected table is sent.
            diff.replaceAlarms = true;
            for (std::uint32_t index = 0; index < formats::alarmRuleCount; ++index) {
                const std::uint32_t field = formats::alarmRuleField(index);
                const FieldValue* rule = selection.alarmRules.find(ConfigGroup::Alarms, field);
                if (ruleOf(rule)) {
                    diff.write.set(ConfigGroup::Alarms, field, *rule);
                }
            }
            diff.changed.emplace_back(batchAlarmsName);
        }
    }
    return diff;
}

std::string_view batchOutcomeId(StickerBatchOutcome outcome) noexcept {
    switch (outcome) {
    case StickerBatchOutcome::Unchanged:
        return "unchanged";
    case StickerBatchOutcome::Written:
        return "written";
    case StickerBatchOutcome::NotConfirmed:
        return "not_confirmed";
    case StickerBatchOutcome::Failed:
        return "failed";
    }
    return "failed";
}

BatchOpenError classifyBatchOpenError(ErrorCode code) noexcept {
    switch (code) {
    case ErrorCode::NfcNoTag:
    case ErrorCode::NfcTagLost:
    case ErrorCode::Cancelled:
    case ErrorCode::NfcReaderInUse:
        return BatchOpenError::Wait;
    case ErrorCode::StickerUnknownDevice:
    case ErrorCode::StickerRejected:
    case ErrorCode::StickerLegacyFirmware:
    case ErrorCode::StickerFirmwareNotAnswering:
    case ErrorCode::StickerUnsupportedConfigVersion:
    case ErrorCode::StickerNoPower:
    case ErrorCode::StickerNoReply:
    case ErrorCode::StickerDeviceError:
    case ErrorCode::StickerOutcomeUnknown:
        return BatchOpenError::Device;
    default:
        return BatchOpenError::Reader; // nfc.no_reader, dependency.pcsc_not_found, reader failed
    }
}

StickerBatchResult changeSticker(sticker::StickerClient& client,
                                 const StickerBatchSelection& selection) {
    StickerBatchResult result;
    auto config = client.config();
    if (!config) {
        result.outcome = StickerBatchOutcome::Failed;
        result.error = std::move(config).error();
        return result;
    }
    BatchDifferences diff = batchDifferences(*config, selection);
    result.changed = std::move(diff.changed);
    if (result.changed.empty()) {
        result.outcome = StickerBatchOutcome::Unchanged;
        return result;
    }
    // D14: move on after the STICKER's answer; the caller closes the session.
    const bool wait = client.waitsForRestart();
    client.setWaitForRestart(false);
    auto written = client.setParam(diff.write, /*save=*/true, diff.replaceAlarms);
    client.setWaitForRestart(wait);
    if (written) {
        result.outcome = StickerBatchOutcome::Written;
    } else {
        result.outcome = written.error().code == ErrorCode::StickerOutcomeUnknown
                             ? StickerBatchOutcome::NotConfirmed
                             : StickerBatchOutcome::Failed;
        result.error = std::move(written).error();
    }
    return result;
}

Result<StickerBatchChange> StickerBatchChange::create(Options options) {
    if (Status valid = validateBatchSelection(options.selection); !valid) {
        return std::unexpected(std::move(valid).error());
    }
    return StickerBatchChange(std::move(options));
}

std::future<Result<StickerBatchResult>>
StickerBatchChange::change(StickerSession& session, const sticker::proto::BasicInfo& basic) const {
    const std::uint32_t serial = basic.serialNumber;
    std::string firmware = stickerFirmwareText(basic);
    std::promise<Result<StickerBatchResult>> ready;
    if (m_options.keys == nullptr) {
        ready.set_value(failed(makeError(ErrorCode::StickerUnknownDevice, "no key provider"),
                               serial, {}, std::move(firmware)));
        return ready.get_future();
    }
    const std::optional<sticker::DeviceKeys> keys = m_options.keys->find(serial);
    std::string name = keys ? keys->name : std::string();
    if (!keys || !keys->secretKey) {
        ready.set_value(failed(makeError(ErrorCode::StickerUnknownDevice,
                                         std::format("no secret key for serial {}", serial)),
                               serial, std::move(name), std::move(firmware)));
        return ready.get_future();
    }
    // The keys are handed over by the session (its own lookup on this thread), then the change
    // runs on the worker; both jobs run in order on the one worker.
    auto applied = std::make_shared<std::future<Result<AppliedStickerKeys>>>(
        session.applyKeys(*m_options.keys));
    return session.run<StickerBatchResult>(
        "batch-change",
        [applied, selection = m_options.selection, serial, name = std::move(name),
         firmware =
             std::move(firmware)](sticker::StickerClient& client) -> Result<StickerBatchResult> {
            StickerBatchResult result;
            Result<AppliedStickerKeys> keysApplied =
                std::unexpected(makeError(ErrorCode::Cancelled, "the keys were not handed over"));
            try {
                // The key job ran before this one on the same worker: its result is ready.
                if (applied->wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
                    keysApplied = applied->get();
                }
            } catch (const std::future_error&) {
                keysApplied = std::unexpected(
                    makeError(ErrorCode::Cancelled, "the key job was dropped by a close"));
            }
            if (keysApplied) {
                result = changeSticker(client, selection);
            } else {
                result.error = std::move(keysApplied).error();
            }
            result.serial = serial;
            result.name = name;
            result.firmware = firmware;
            result.at = std::chrono::system_clock::now();
            return result;
        });
}

StickerBatchResult StickerBatchChange::failed(Error error, std::optional<std::uint32_t> serial,
                                              std::string name, std::string firmware) {
    StickerBatchResult result;
    result.serial = serial;
    result.name = std::move(name);
    result.firmware = std::move(firmware);
    result.outcome = StickerBatchOutcome::Failed;
    result.error = std::move(error);
    result.at = std::chrono::system_clock::now();
    return result;
}

void StickerBatchChange::record(const StickerBatchResult& result) const {
    if (m_options.recorder != nullptr) {
        m_options.recorder->recordBatchResult(result, m_options.selection);
    }
}

std::optional<BatchResultRecord> batchResultRecord(const StickerBatchResult& result,
                                                   const StickerBatchSelection& selection) {
    if (!result.serial) {
        return std::nullopt;
    }
    BatchResultRecord record;
    record.serial = *result.serial;
    if (result.outcome == StickerBatchOutcome::Failed && result.error) {
        record.resultId = std::string(idOf(result.error->code));
    } else {
        record.resultId = std::string(batchOutcomeId(result.outcome));
    }
    if (result.outcome == StickerBatchOutcome::Written) {
        sticker::proto::ConfigValues written = selection.settings;
        if (selection.replaceAlarms) {
            written.merge(selection.alarmRules);
        }
        record.written = std::move(written);
    }
    return record;
}

std::string buildBatchReportCsv(std::span<const StickerBatchResult> results) {
    std::vector<std::vector<std::string>> rows;
    rows.reserve(results.size() + 1);
    rows.push_back({"serial", "name", "result", "changed_settings", "error", "time"});
    for (const StickerBatchResult& r : results) {
        std::string changed;
        for (const std::string& name : r.changed) {
            changed += changed.empty() ? name : ";" + name;
        }
        const std::string serial =
            r.serial.transform([](std::uint32_t n) { return std::to_string(n); }).value_or("");
        const std::string error =
            r.error.transform([](const Error& e) { return std::string(idOf(e.code)); })
                .value_or("");
        rows.push_back({serial, r.name, std::string(batchOutcomeId(r.outcome)), std::move(changed),
                        error, isoTime(r.at)});
    }
    return formats::encodeCsv(rows);
}

std::string stickerFirmwareText(const sticker::proto::BasicInfo& basic) {
    return std::format("{}.{}.{}", basic.fwMajor, basic.fwMinor, basic.fwPatch);
}

} // namespace hwio::device
