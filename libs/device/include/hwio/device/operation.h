#pragma once

// Session operations (plan/features/0003-m2-flashing.md, ADR-0057, ADR-0062): flash, LTE bundle,
// erase, recover, modem update, reset and memory read run as one command on the session worker
// and report progress and one result. M6 (plan/features/0013, ADR-0099): halt, go, target status,
// memory read / write with an access width, registers, memory zones and raw flash writes.

#include "hwio/core/error.h"
#include "hwio/core/localized_text.h"
#include "hwio/core/result.h"
#include "hwio/diag/check.h"
#include "hwio/firmware/program_progress.h"
#include "hwio/hw/jlink/programmer.h"

#include <QMetaType>

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace hwio::device {

struct TargetProfile;

using firmware::ProgramPhase;
using jlink::AccessWidth; // M6: Bits8 / Bits16 / Bits32 (defined with jlink::IProgrammer)
using jlink::ChipInfo;
using jlink::DownloadReport; // plan 0050: {affectedBytes, unchanged} of a flash download
using jlink::MemoryZone;     // M6: {name, description, virtualAddress}
using jlink::RegisterValue;  // M6: {name, value}
using jlink::ResetMode;

// Unique per session (counts from 1).
using OperationId = std::uint64_t;

enum class OperationKind : std::uint8_t {
    Flash,
    EraseCode,
    EraseAll,
    Recover,
    Modem,
    LteBundle,
    Reset,
    ReadMemory,
    Diagnose, // M4 (plan/features/0007, ADR-0069)
    // M6 (plan/features/0013, ADR-0099)
    Halt,
    Go,
    TargetStatus,
    WriteMemory,
    ReadRegisters,
    MemoryZones,
    WriteFlash,
    // Plan 0033 (ADR-0233, ADR-0234): which MCU of the profile answers through the probe.
    Identify,
    // Plan 0039 (ADR-0276): STM32 read-out protection level 1 -> 0 (erases the chip).
    Unlock,
};

// Plan 0033: what Identify found. `foundTargetId` is the target of the session's profile whose
// chip family answered (FICR part, or a Nordic CTRL-AP at that family's AP index when FICR cannot
// be read); "" when no MCU answered (no cable, no power, unknown part).
struct ChipFamilyMatch {
    std::string expectedTargetId; // the operation's target
    std::string foundTargetId;
    bool protectedChip = false; // APPROTECT: FICR unreadable, only the CTRL-AP answered
    [[nodiscard]] bool matches() const noexcept {
        return !foundTargetId.empty() && foundTargetId == expectedTargetId;
    }
};

// M6: what targetStatus() found (Halt / Go set only `halted`).
struct TargetStatus {
    bool halted = false;
    // JLINKARM_GetId; nullopt when the library lacks the function (review S6: the status is
    // still reported) and for Halt / Go.
    std::optional<std::uint32_t> coreId;
    std::string deviceName; // the J-Link device name the probe is connected with
};

// One step of a Diagnose operation (ADR-0069): "probe", "power", "connect", "identify", "rtt",
// "rtt-buffers". Reuses the check status of libs/diag (hwio::diag_types).
struct DiagnoseStep {
    std::string id;
    diag::CheckStatus status = diag::CheckStatus::Pending;
    std::string result;               // short translated result text
    std::optional<hwio::Error> error; // Warning / Failed only
};

// The step ids of Diagnose in order, and its bounds (ADR-0069, plan/features/0007 § Bounds).
inline constexpr std::array<std::string_view, 6> diagnoseStepIds{
    "probe", "power", "connect", "identify", "rtt", "rtt-buffers"};
inline constexpr std::size_t maxDiagnoseSteps = 16;
inline constexpr std::chrono::milliseconds diagnoseBudget{15000};
// The RTT search budget of the `rtt` step.
inline constexpr std::chrono::milliseconds diagnoseRttBudget{3000};

struct DiagnoseStepInfo {
    std::string id;
    std::string title; // translated, e.g. "Connection to the application MCU"
};

// The Diagnose steps of `target` with their translated titles (CLI, check lists).
[[nodiscard]] std::vector<DiagnoseStepInfo> diagnoseSteps(const TargetProfile& target);

struct OperationProgress {
    OperationKind kind = OperationKind::Flash;
    // Static per kind + target (+ cross-target), for steppers (plannedPhases()).
    std::span<const ProgramPhase> plannedPhases;
    ProgramPhase phase = ProgramPhase::Connecting;
    int step = 1; // LteBundle: 1/2 modem, 2/2 application
    int steps = 1;
    std::uint64_t done = 0;
    std::uint64_t total = 0; // 0 = indeterminate
    std::chrono::milliseconds elapsed{};
};

// Plan 0058 (ADR-0410): what the user should do after a successful operation.
enum class OperationHint : std::uint8_t {
    // The target cannot sleep while the J-Link is attached (a STICKER drains its battery):
    // disconnect the probe and reinsert the battery. Set after a flash of a target with a wake
    // window (TargetProfile::wakeRetry).
    DisconnectProbe,
};

// "disconnectProbe" (JSON).
[[nodiscard]] std::string_view operationHintId(OperationHint hint) noexcept;
// The hint's sentence for `target`, translated and English (ADR-0374).
[[nodiscard]] LocalizedText operationHintText(OperationHint hint, const TargetProfile& target);

struct OperationResult {
    OperationKind kind = OperationKind::Flash;
    Status status; // error incl. code/wizard; cancel -> `cancelled`
    std::chrono::milliseconds duration{};
    std::optional<ChipInfo> chip; // the identified part
    std::vector<std::byte> data;  // ReadMemory only (<= maxReadMemoryBytes)
    // Diagnose only (<= maxDiagnoseSteps): every step in order. A Diagnose whose steps ran is a
    // success (`status` ok) even when a step failed; `status` is an error only when the operation
    // itself could not run (busy, cancelled, internal).
    std::vector<DiagnoseStep> checks;
    // M6 (plan/features/0013): TargetStatus (Halt / Go: `halted` only), ReadRegisters
    // (<= maxRegisters), MemoryZones (<= maxMemoryZones). ReadMemory keeps `data`.
    std::optional<TargetStatus> targetStatus;
    std::vector<RegisterValue> registers;
    std::vector<MemoryZone> zones;
    // Plan 0033: Identify only.
    std::optional<ChipFamilyMatch> familyMatch = std::nullopt;
    // Plan 0050 (ADR-0376): what the flash loader reported for the download of Flash, WriteFlash,
    // LteBundle (the application step) and EraseCode; nullopt for other kinds. Its fields are
    // empty when the library's wording was not recognised.
    std::optional<DownloadReport> download = std::nullopt;
    // Plan 0058 (ADR-0410): set on success when the user should do something afterwards.
    std::optional<OperationHint> hint = std::nullopt;
};

struct FlashOptions {
    bool halt = false; // leave the CPU halted after programming
    // ADR-0036: program the image's UICR records (the PIB is kept). STM32 targets (plan 0039):
    // program the image's data EEPROM records.
    bool allowUicr = false;
    // STM32 (plan 0039): erase the whole chip (flash and data EEPROM) before programming.
    bool eraseAll = false;
    // ADR-0383: started by the guided LTE update (LteUpdateProcedure; the application MCU is
    // erased): a failure keeps its own error, the reset reason of the target is only logged (no
    // target.reset_during_update).
    bool guided = false;
};

// Largest readMemory() (64 KiB).
inline constexpr std::size_t maxReadMemoryBytes = jlink::maxReadMemoryBytes;
// M6 bounds (plan/features/0013): writeMemory() 64 KiB, writeFlash() 1 MiB, registers 128,
// memory zones 32.
inline constexpr std::size_t maxWriteMemoryBytes = jlink::maxWriteMemoryBytes;
inline constexpr std::size_t maxWriteFlashBytes = 1024ULL * 1024;
inline constexpr std::size_t maxRegisters = jlink::maxRegisters;
inline constexpr std::size_t maxMemoryZones = jlink::maxMemoryZones;

// M6 (ADR-0157): halt, go, targetStatus, readMemory, writeMemory, readRegisters, memoryZones and
// (plan 0033) identify are "light" operations: on the session's console target they run with RTT
// attached (no pause, no re-attach; a halted core keeps the console Connected).
[[nodiscard]] bool isLightOperation(OperationKind kind) noexcept;

// The phases an operation of `kind` goes through, in order. `crossTarget`: the operation's target
// differs from the session's console target (ADR-0057: SwitchingTarget first, Restoring last).
// `recoverImage`: a Recover that programs the nRF91 disable-AP-protect image (ADR-0039).
[[nodiscard]] std::span<const ProgramPhase> plannedPhases(OperationKind kind, bool crossTarget,
                                                          bool recoverImage = false) noexcept;
// Plan 0058 (ADR-0410): the phases of an operation on a target with a wake window
// (TargetProfile::wakeRetry): plannedPhases() with WaitingForWake after Connecting (the phase is
// skipped when the target answers at once). Cross-target operations keep plannedPhases().
[[nodiscard]] std::span<const ProgramPhase> plannedPhasesWithWake(OperationKind kind,
                                                                  bool crossTarget) noexcept;

// Stable lowercase ids used in JSON: "flash", "eraseCode", "eraseAll", "recover", "modem",
// "lteBundle", "reset", "readMemory", "diagnose"; M6: "halt", "go", "targetStatus",
// "writeMemory", "readRegisters", "memoryZones", "writeFlash"; plan 0033: "identify"; plan 0039:
// "unlock".
[[nodiscard]] std::string_view operationKindId(OperationKind kind) noexcept;

} // namespace hwio::device

Q_DECLARE_METATYPE(hwio::device::OperationProgress)
Q_DECLARE_METATYPE(hwio::device::OperationResult)
Q_DECLARE_METATYPE(hwio::device::DiagnoseStep)
