#pragma once

// The pairing errors of the BLE transport (ADR-0084, ADR-0471; plan 0069 F1a). Kept free of
// QtBluetooth so that NusLink, QtBleApi and the fake backend build the same errors with the same
// texts.

#include "hwio/core/error.h"

#include <chrono>
#include <cstdint>
#include <string>

namespace hwio::ble::detail {

// Who asked the user for the passkey of a pairing.
enum class PairingAgent : std::uint8_t {
    System, // the desktop's agent (or the OS): the user may not have seen any dialog
    Own,    // the app's own agent (Linux, ADR-0471) asked and got an answer
};

// ble.pairing_failed. System on Linux: a text that names both causes (H1 rework: no agent, or a
// wrong passkey / stale bond); Own: "the passkey was wrong or the device rejected the pairing"
// (plan 0069 F1).
[[nodiscard]] Error pairingFailed(std::string detail, PairingAgent agent = PairingAgent::System);

// ble.pairing_failed, cause "Pairing was cancelled." (the passkey request was cancelled or not
// answered in time; ADR-0471: there is no ble.pairing_cancelled code).
[[nodiscard]] Error pairingCancelled(std::string detail);

// Plan 0069 F1a: the link of an unbonded device dropped while it paired (BlueZ drops the link when
// the pairing fails, Qt reports RemoteHostClosedError / UnknownError). With an own-agent passkey
// request seen: ble.pairing_failed (Own). Otherwise on Linux a drop within `noAgentWindow` of the
// start of the pairing is ble.no_pairing_agent (as detail::pairingFailure), a later one
// ble.pairing_failed (System).
[[nodiscard]] Error linkPairingFailure(std::string detail, std::chrono::milliseconds sincePairing,
                                       bool passkeyRequested,
                                       std::chrono::milliseconds noAgentWindow);

} // namespace hwio::ble::detail
