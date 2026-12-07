#pragma once

// StickerBatchChange - the batch change of STICKER settings (plan 0068 step A2, ADR-0465): the
// user selects settings once, then STICKERs are placed one after another; each one is read first
// (paged get_config), the selected settings are compared, and only the differing ones are written
// with `save` on the last set_param frame (`alarms_replace` when the alarm table is selected and
// differs: the whole selected table is sent). The batch does not wait for the restart: after the
// STICKER's answer the result is Written and the caller closes the session (MB_EN cleared; no
// field recovery, so no lift prompt on ask-user readers) and waits for the next tag.
//
// Results per STICKER: Unchanged (nothing differs, nothing written, no restart), Written (the
// STICKER acknowledged the write), NotConfirmed (sticker.outcome_unknown: the reply to the
// restarting write was lost; placing it again checks) and Failed (the error: no key, wrong key,
// rejected value, ...). Open failures of a STICKER (classifyBatchOpenError() Device) are Failed
// results too; only reader-level errors stop a run.
//
// 1-Wire sensor addresses and slot types (sensorN_rom, sensorN_type) cannot be selected (D8);
// neither can settings that are not writable over NFC.
//
// The engine is a per-opened-STICKER step: it owns no session and no loop. GUI and CLI open the
// sessions, wait for tags and call it. Everything here is plain values (no Qt type crosses a
// thread); changeSticker() runs on the session's worker, everything else on the owner thread.
//
// Bounded: at most maxBatchRows results per run (the caller's list), the changed-setting names of
// one result by the schema (≤ 75 settings + "alarms").

#include "hwio/core/error.h"
#include "hwio/core/result.h"
#include "hwio/device/sticker_session.h"
#include "hwio/sticker/config_schema.h"
#include "hwio/sticker/key_provider.h"
#include "hwio/sticker/proto/messages.h"
#include "hwio/sticker/sticker_client.h"

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <future>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace hwio::device {

// Rows of one run (plan 0068: at most 1000; GUI list and CLI report).
inline constexpr std::size_t maxBatchRows = 1000;
// The name of the alarm table in the changed settings ("Replace all alarms with these N").
inline constexpr std::string_view batchAlarmsName = "alarms";

// What a batch change writes.
struct StickerBatchSelection {
    // The selected settings, alarm rules (alarm_0..15) excluded.
    sticker::proto::ConfigValues settings;
    // "Replace all alarms with these N": the alarm table is selected as one setting.
    bool replaceAlarms = false;
    // The new alarm table (only alarm_0..15 of the Alarms group; a missing rule is empty). Used
    // only with replaceAlarms; may be empty (every rule cleared).
    sticker::proto::ConfigValues alarmRules;

    [[nodiscard]] bool empty() const { return settings.empty() && !replaceAlarms; }
    // Selected settings, the alarm table counting as one.
    [[nodiscard]] std::size_t count() const {
        return settings.fieldCount() + (replaceAlarms ? 1U : 0U);
    }
};

// A setting a batch may change: on the wire, writable over NFC, not a 1-Wire sensor address or
// slot type (sensorN_rom, sensorN_type), not one of the seven settings that belong to one STICKER
// (sticker::isPerDeviceSetting(): DevEUI, JoinEUI, DevAddr and the four LoRaWAN keys, ADR-0469)
// and not an alarm rule (those go as the table).
[[nodiscard]] bool batchSelectable(const sticker::Setting& setting);
// The alarm rule fields alarm_0..15.
[[nodiscard]] bool isAlarmRule(const sticker::Setting& setting);

// Errors (usage.invalid_argument, the setting in the detail): nothing selected, a setting that is
// not batchSelectable() (a per-device setting: "... belongs to one STICKER"), an invalid value,
// alarm rules in `settings` or other fields in `alarmRules`.
[[nodiscard]] Status validateBatchSelection(const StickerBatchSelection& selection);

// A configuration (a template, a config file's entry) as a selection: every batchSelectable()
// setting it has; its alarm rules make the alarm table selected when it has any rule field.
// Settings that cannot be selected (1-Wire, not NFC-writable, per-device) are left out and named
// in `dropped` ("sensors.sensor1_rom"); the per-device ones (ADR-0469) are named in `perDevice`
// as well, so a caller can say "Not taken over, they belong to one STICKER: ...".
struct BatchSelectionFromConfig {
    StickerBatchSelection selection;
    std::vector<std::string> dropped;   // every setting left out, in the configuration's order
    std::vector<std::string> perDevice; // the subset of `dropped` that isPerDeviceSetting()
};
[[nodiscard]] BatchSelectionFromConfig
batchSelectionFrom(const sticker::proto::ConfigValues& config);

// What would be written to a STICKER with `device` as its configuration: the differing selected
// settings, and the whole selected alarm table when any rule differs (rules compared decoded;
// an empty rule equals a missing one).
struct BatchDifferences {
    sticker::proto::ConfigValues write; // set_param content (the alarm rules included)
    bool replaceAlarms = false;         // alarms_replace on the first frame
    std::vector<std::string> changed;   // "application.interval_report", ..., "alarms"
    [[nodiscard]] bool empty() const { return changed.empty(); }
};
[[nodiscard]] BatchDifferences batchDifferences(const sticker::proto::ConfigValues& device,
                                                const StickerBatchSelection& selection);

enum class StickerBatchOutcome : std::uint8_t {
    Unchanged,    // already has the settings: nothing written
    Written,      // acknowledged; the STICKER restarts with them
    NotConfirmed, // sticker.outcome_unknown: the write may have happened
    Failed,       // `error`
};
// Stable English ids for reports and --json: "unchanged", "written", "not_confirmed", "failed".
[[nodiscard]] std::string_view batchOutcomeId(StickerBatchOutcome outcome) noexcept;

struct StickerBatchResult {
    std::optional<std::uint32_t> serial; // none when the STICKER failed before its basic info
    std::string name;                    // from the key provider ("" = none)
    std::string firmware;                // "2.0.0" ("" = unknown)
    StickerBatchOutcome outcome = StickerBatchOutcome::Failed;
    // The settings written (Written), sent (NotConfirmed) or that would have been written
    // (Failed after the read): "application.interval_report", ..., "alarms". Never values.
    std::vector<std::string> changed;
    std::optional<Error> error; // Failed and NotConfirmed
    std::chrono::system_clock::time_point at;
};

// What a failed open means for a run (plan 0068 "Open failures become rows").
enum class BatchOpenError : std::uint8_t {
    Wait,   // no tag yet, the tag left, cancelled, the reader busy: keep waiting
    Device, // this STICKER cannot be changed: a Failed result, then wait for the next tag
    Reader, // the reader cannot be used: the run stops
};
[[nodiscard]] BatchOpenError classifyBatchOpenError(ErrorCode code) noexcept;

// On the session's worker, after the keys were handed to the client: reads the configuration,
// compares and writes the differences with `save` without waiting for the restart. serial, name
// and firmware are left for the caller. Never throws.
[[nodiscard]] StickerBatchResult changeSticker(sticker::StickerClient& client,
                                               const StickerBatchSelection& selection);

// Plan 0068 phase C (ADR-0466): what the database of saved STICKERs records of a result
// (StickerDatabase::recordResult): the result id - "unchanged", "written", "not_confirmed" or the
// error id of a failure (sticker.unknown_device, ...) - and, for a written STICKER, the selected
// settings (its values now; the alarm table included when it was selected). nullopt for a result
// without a serial (the STICKER failed before its basic info).
struct BatchResultRecord {
    std::uint32_t serial = 0;
    std::string resultId;
    std::optional<sticker::proto::ConfigValues> written;
};
[[nodiscard]] std::optional<BatchResultRecord>
batchResultRecord(const StickerBatchResult& result, const StickerBatchSelection& selection);

// "Record result" - every result of a run is offered here (owner thread) with the run's
// selection, so the database of saved STICKERs can keep the last result and the change log
// (batchResultRecord()). Implementations must not block the owner thread.
class IStickerBatchRecorder {
public:
    virtual ~IStickerBatchRecorder() = default;
    virtual void recordBatchResult(const StickerBatchResult& result,
                                   const StickerBatchSelection& selection) = 0;

protected:
    IStickerBatchRecorder() = default;
    IStickerBatchRecorder(const IStickerBatchRecorder&) = default;
    IStickerBatchRecorder& operator=(const IStickerBatchRecorder&) = default;
    IStickerBatchRecorder(IStickerBatchRecorder&&) = default;
    IStickerBatchRecorder& operator=(IStickerBatchRecorder&&) = default;
};

class StickerBatchChange {
public:
    struct Options {
        StickerBatchSelection selection;
        // Owner thread only (IKeyProvider is not thread-safe); outlives the engine. Null: every
        // STICKER fails with sticker.unknown_device.
        sticker::IKeyProvider* keys = nullptr;
        IStickerBatchRecorder* recorder = nullptr; // null: results are not recorded
    };

    // Errors: those of validateBatchSelection().
    [[nodiscard]] static Result<StickerBatchChange> create(Options options);

    [[nodiscard]] const StickerBatchSelection& selection() const noexcept {
        return m_options.selection;
    }

    // Owner thread, `session` opened with `basic`: looks up the keys (no secret key: Failed with
    // sticker.unknown_device, nothing sent), hands them over on the worker (StickerSession::
    // applyKeys) and runs changeSticker() there. The future gets the complete result (serial,
    // name, firmware, time); its error (cancelled, internal.queue_full, nfc.tag_lost) or a broken
    // promise (a close dropped the job) means no result came: the caller makes a failed() one.
    // After Written / NotConfirmed the caller closes the session.
    [[nodiscard]] std::future<Result<StickerBatchResult>>
    change(StickerSession& session, const sticker::proto::BasicInfo& basic) const;

    // The result of a STICKER that could not be opened (classifyBatchOpenError() Device), or of
    // one known only by its basic info.
    [[nodiscard]] static StickerBatchResult failed(Error error,
                                                   std::optional<std::uint32_t> serial = {},
                                                   std::string name = {},
                                                   std::string firmware = {});

    // Owner thread: offers `result` to the recorder (if any).
    void record(const StickerBatchResult& result) const;

private:
    explicit StickerBatchChange(Options options) : m_options(std::move(options)) {}

    Options m_options;
};

// The report of a run as CSV (RFC 4180, CRLF, as the Manager writes): the header
// serial,name,result,changed_settings,error,time and one row per result; `changed_settings`
// joined with ';', `error` the stable error id, `time` ISO 8601 UTC. Never a key or a value.
[[nodiscard]] std::string buildBatchReportCsv(std::span<const StickerBatchResult> results);

// "2.0.0".
[[nodiscard]] std::string stickerFirmwareText(const sticker::proto::BasicInfo& basic);

} // namespace hwio::device
