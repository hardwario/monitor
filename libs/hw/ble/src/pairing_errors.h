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

// Whether the host had a bond with the device when the pairing wait began (IBleApi::isPaired;
// unknown on macOS, where no rule applies).
enum class HostBond : std::uint8_t {
    None,
    Bonded,
};

// Plan 0073 B1 (ADR-0484): ble.pairing_failed for a stale bond - this computer still has a bond,
// the device no longer accepts it (for example after a firmware update).
[[nodiscard]] Error staleBond(std::string detail);

// Plan 0069 F1a: the link dropped while the device paired (BlueZ drops the link when the pairing
// fails, Qt reports RemoteHostClosedError / UnknownError). On a bonded device: the stale bond
// (plan 0073 B1, staleBond()). Otherwise with an own-agent passkey request seen:
// ble.pairing_failed (Own); on Linux a drop within `noAgentWindow` of the start of the pairing is
// ble.no_pairing_agent (as detail::pairingFailure), a later one ble.pairing_failed (System).
[[nodiscard]] Error linkPairingFailure(std::string detail, std::chrono::milliseconds sincePairing,
                                       HostBond bond, bool passkeyRequested,
                                       std::chrono::milliseconds noAgentWindow);

} // namespace hwio::ble::detail
