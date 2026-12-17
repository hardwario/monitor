#include "pairing_errors.h"

#include "hwio/core/error.h"
#include "hwio/core/localized_text.h"

#include <QtCore/qsystemdetection.h>
#include <QtTranslation>

#include <chrono>
#include <format>
#include <string>
#include <utility>

namespace hwio::ble::detail {

namespace {

// Plan 0069 F1 (User experience): the texts when the app's own agent asked for the passkey.
void setOwnAgentTexts(Error& error) {
    setText(error, ErrorText::Cause, "hwio::ble",
            QT_TRANSLATE_NOOP("hwio::ble",
                              "The passkey was wrong or the device rejected the pairing."));
    setText(error, ErrorText::Suggestion, "hwio::ble",
            QT_TRANSLATE_NOOP("hwio::ble",
                              "Check the passkey and try again with Pair. If the device was paired "
                              "with another computer before, remove it there or reset its bond."));
}

} // namespace

Error pairingFailed(std::string detail, PairingAgent agent) {
    Error error = makeError(ErrorCode::BlePairingFailed, std::move(detail));
    if (agent == PairingAgent::Own) {
        setOwnAgentTexts(error);
        return error;
    }
#ifdef Q_OS_LINUX
    // HIL H1 rework: with the host's bond removed and no agent, BlueZ connects first and fails
    // after ~24 s, so only the instant failure is known to be "no agent".
    setText(error, ErrorText::Cause, "hwio::ble",
            QT_TRANSLATE_NOOP("hwio::ble",
                              "No passkey dialog appeared (no pairing agent is running), or "
                              "the passkey was wrong, or one side still has an old bond."));
    setText(
        error, ErrorText::Suggestion, "hwio::ble",
        QT_TRANSLATE_NOOP(
            "hwio::ble",
            "Pair from the system Bluetooth settings, or with bluetoothctl (scan le, pair <id>). "
            "If a dialog appeared, check the passkey, remove the device in the system Bluetooth "
            "settings and pair again."));
#endif
    return error;
}

Error pairingCancelled(std::string detail) {
    Error error = makeError(ErrorCode::BlePairingFailed, std::move(detail));
    setOwnAgentTexts(error);
    setText(error, ErrorText::Cause, "hwio::ble",
            QT_TRANSLATE_NOOP("hwio::ble", "Pairing was cancelled."));
    return error;
}

Error staleBond(std::string detail) {
    Error error = makeError(ErrorCode::BlePairingFailed, std::move(detail));
    setText(error, ErrorText::Cause, "hwio::ble",
            QT_TRANSLATE_NOOP("hwio::ble",
                              "This computer still has an old pairing with the device, but the "
                              "device no longer accepts it (for example after a firmware "
                              "update)."));
    setText(error, ErrorText::Suggestion, "hwio::ble",
            QT_TRANSLATE_NOOP("hwio::ble",
                              "Remove the device in the system Bluetooth settings, then connect "
                              "again; the app will pair it."));
    return error;
}

Error linkPairingFailure(std::string detail, std::chrono::milliseconds sincePairing, HostBond bond,
                         bool passkeyRequested, std::chrono::milliseconds noAgentWindow) {
    if (bond == HostBond::Bonded) {
        return staleBond(std::format("link lost while pairing with a bond after {} ms: {}",
                                     sincePairing.count(), detail));
    }
    detail = std::format("link lost while pairing after {} ms: {}", sincePairing.count(), detail);
    if (passkeyRequested) {
        return pairingFailed(std::move(detail), PairingAgent::Own);
    }
#ifdef Q_OS_LINUX
    if (sincePairing < noAgentWindow) {
        return makeError(ErrorCode::BleNoPairingAgent, std::move(detail));
    }
#else
    static_cast<void>(noAgentWindow);
#endif
    return pairingFailed(std::move(detail), PairingAgent::System);
}

} // namespace hwio::ble::detail
