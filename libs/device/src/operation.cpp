#include "hwio/device/operation.h"

#include "hwio/core/localized_text.h"
#include "hwio/device/profile.h"

#include <QCoreApplication>
#include <QString>
#include <QtTranslation>

#include <array>
#include <span>
#include <string_view>
#include <vector>

namespace hwio::device {

namespace {

using P = ProgramPhase;

// Same target as the console (or a session opened on the operation's target).
constexpr std::array flashPhases{P::Connecting, P::Erasing, P::Programming, P::Verifying,
                                 P::Resetting};
constexpr std::array erasePhases{P::Connecting, P::Erasing};
constexpr std::array recoverPhases{P::Connecting, P::Recovering, P::Resetting};
constexpr std::array recoverImagePhases{P::Connecting,  P::Recovering, P::Erasing,
                                        P::Programming, P::Verifying,  P::Resetting};
constexpr std::array modemPhases{P::Modem};
constexpr std::array bundlePhases{P::Modem,       P::Connecting, P::Erasing,
                                  P::Programming, P::Verifying,  P::Resetting};
constexpr std::array resetPhases{P::Connecting, P::Resetting};
constexpr std::array readPhases{P::Connecting};
constexpr std::array diagnosePhases{P::Connecting};
constexpr std::array unlockPhases{P::Connecting, P::Unlocking};

// Cross-target (ADR-0057): SwitchingTarget first, Restoring last.
constexpr std::array flashCross{P::SwitchingTarget, P::Connecting, P::Erasing,  P::Programming,
                                P::Verifying,       P::Resetting,  P::Restoring};
constexpr std::array eraseCross{P::SwitchingTarget, P::Connecting, P::Erasing, P::Restoring};
constexpr std::array recoverCross{P::SwitchingTarget, P::Connecting, P::Recovering, P::Resetting,
                                  P::Restoring};
constexpr std::array recoverImageCross{P::SwitchingTarget, P::Connecting,  P::Recovering,
                                       P::Erasing,         P::Programming, P::Verifying,
                                       P::Resetting,       P::Restoring};
constexpr std::array modemCross{P::SwitchingTarget, P::Modem, P::Restoring};
constexpr std::array bundleCross{P::SwitchingTarget, P::Modem,     P::Connecting, P::Erasing,
                                 P::Programming,     P::Verifying, P::Resetting,  P::Restoring};
constexpr std::array resetCross{P::SwitchingTarget, P::Connecting, P::Resetting, P::Restoring};
constexpr std::array readCross{P::SwitchingTarget, P::Connecting, P::Restoring};
constexpr std::array diagnoseCross{P::SwitchingTarget, P::Connecting, P::Restoring};
constexpr std::array unlockCross{P::SwitchingTarget, P::Connecting, P::Unlocking, P::Restoring};

// Plan 0058 (ADR-0410): a target with a wake window, same target only.
constexpr std::array flashWake{P::Connecting,  P::WaitingForWake, P::Erasing,
                               P::Programming, P::Verifying,      P::Resetting};
constexpr std::array eraseWake{P::Connecting, P::WaitingForWake, P::Erasing};
constexpr std::array resetWake{P::Connecting, P::WaitingForWake, P::Resetting};
constexpr std::array readWake{P::Connecting, P::WaitingForWake};
constexpr std::array unlockWake{P::Connecting, P::WaitingForWake, P::Unlocking};

// The cross-target or the same-target phases.
constexpr std::span<const P> pick(bool crossTarget, std::span<const P> cross,
                                  std::span<const P> same) noexcept {
    return crossTarget ? cross : same;
}

} // namespace

std::span<const ProgramPhase> plannedPhases(OperationKind kind, bool crossTarget,
                                            bool recoverImage) noexcept {
    switch (kind) {
    case OperationKind::Flash:
        return pick(crossTarget, flashCross, flashPhases);
    case OperationKind::EraseCode:
    case OperationKind::EraseAll:
        return pick(crossTarget, eraseCross, erasePhases);
    case OperationKind::Recover:
        if (recoverImage) {
            return pick(crossTarget, recoverImageCross, recoverImagePhases);
        }
        return pick(crossTarget, recoverCross, recoverPhases);
    case OperationKind::Modem:
        return pick(crossTarget, modemCross, modemPhases);
    case OperationKind::LteBundle:
        return pick(crossTarget, bundleCross, bundlePhases);
    case OperationKind::Reset:
        return pick(crossTarget, resetCross, resetPhases);
    case OperationKind::ReadMemory:
        return pick(crossTarget, readCross, readPhases);
    case OperationKind::Diagnose:
        return pick(crossTarget, diagnoseCross, diagnosePhases);
    case OperationKind::Unlock:
        return pick(crossTarget, unlockCross, unlockPhases);
    case OperationKind::Halt:
    case OperationKind::Go:
    case OperationKind::TargetStatus:
    case OperationKind::WriteMemory:
    case OperationKind::ReadRegisters:
    case OperationKind::MemoryZones:
        // M6: like a memory read (the work is one short step after Connecting).
        return pick(crossTarget, readCross, readPhases);
    case OperationKind::WriteFlash:
        return pick(crossTarget, flashCross, flashPhases);
    case OperationKind::Identify:
        return pick(crossTarget, readCross, readPhases);
    }
    return {};
}

std::span<const ProgramPhase> plannedPhasesWithWake(OperationKind kind, bool crossTarget) noexcept {
    if (crossTarget) {
        return plannedPhases(kind, crossTarget);
    }
    switch (kind) {
    case OperationKind::Flash:
    case OperationKind::WriteFlash:
        return flashWake;
    case OperationKind::EraseCode:
    case OperationKind::EraseAll:
        return eraseWake;
    case OperationKind::Reset:
        return resetWake;
    case OperationKind::Unlock:
        return unlockWake;
    case OperationKind::ReadMemory:
    case OperationKind::Halt:
    case OperationKind::Go:
    case OperationKind::TargetStatus:
    case OperationKind::WriteMemory:
    case OperationKind::ReadRegisters:
    case OperationKind::MemoryZones:
    case OperationKind::Identify:
        return readWake;
    case OperationKind::Recover:
    case OperationKind::Modem:
    case OperationKind::LteBundle:
    case OperationKind::Diagnose:
        break;
    }
    return plannedPhases(kind, crossTarget);
}

std::string_view operationHintId(OperationHint hint) noexcept {
    switch (hint) {
    case OperationHint::DisconnectProbe:
        return "disconnectProbe";
    }
    return "disconnectProbe";
}

LocalizedText operationHintText(OperationHint hint, const TargetProfile& target) {
    switch (hint) {
    case OperationHint::DisconnectProbe:
        break;
    }
    const LocalizedText name = targetDisplayNameText(target);
    const char* source =
        QT_TRANSLATE_NOOP("hwio::device", "Disconnect the J-Link and reinsert the battery: with "
                                          "the probe attached the %1 cannot sleep and drains "
                                          "its battery.");
    return LocalizedText{
        .translated = QCoreApplication::translate("hwio::device", source).arg(name.translated),
        .english = QString::fromUtf8(source).arg(name.english)};
}

bool isLightOperation(OperationKind kind) noexcept {
    switch (kind) {
    case OperationKind::Halt:
    case OperationKind::Go:
    case OperationKind::TargetStatus:
    case OperationKind::ReadMemory:
    case OperationKind::WriteMemory:
    case OperationKind::ReadRegisters:
    case OperationKind::MemoryZones:
    case OperationKind::Identify:
        return true;
    default:
        return false;
    }
}

std::vector<DiagnoseStepInfo> diagnoseSteps(const TargetProfile& target) {
    return {
        {.id = "probe",
         .title = QCoreApplication::translate("hwio::device", "J-Link probe").toStdString()},
        {.id = "power",
         .title = QCoreApplication::translate("hwio::device", "Device power").toStdString()},
        {.id = "connect",
         .title = QCoreApplication::translate("hwio::device", "Connection to the %1 MCU")
                      .arg(targetDisplayName(target))
                      .toStdString()},
        {.id = "identify",
         .title = QCoreApplication::translate("hwio::device", "MCU type").toStdString()},
        {.id = "rtt",
         .title =
             QCoreApplication::translate("hwio::device", "Device console (RTT)").toStdString()},
        {.id = "rtt-buffers",
         .title = QCoreApplication::translate("hwio::device", "Console channels").toStdString()},
    };
}

std::string_view operationKindId(OperationKind kind) noexcept {
    switch (kind) {
    case OperationKind::Flash:
        return "flash";
    case OperationKind::EraseCode:
        return "eraseCode";
    case OperationKind::EraseAll:
        return "eraseAll";
    case OperationKind::Recover:
        return "recover";
    case OperationKind::Modem:
        return "modem";
    case OperationKind::LteBundle:
        return "lteBundle";
    case OperationKind::Reset:
        return "reset";
    case OperationKind::ReadMemory:
        return "readMemory";
    case OperationKind::Diagnose:
        return "diagnose";
    case OperationKind::Halt:
        return "halt";
    case OperationKind::Go:
        return "go";
    case OperationKind::TargetStatus:
        return "targetStatus";
    case OperationKind::WriteMemory:
        return "writeMemory";
    case OperationKind::ReadRegisters:
        return "readRegisters";
    case OperationKind::MemoryZones:
        return "memoryZones";
    case OperationKind::WriteFlash:
        return "writeFlash";
    case OperationKind::Identify:
        return "identify";
    case OperationKind::Unlock:
        return "unlock";
    }
    return "flash";
}

} // namespace hwio::device
