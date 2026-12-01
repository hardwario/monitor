#pragma once

// SessionKey - what a session of this process is bound to (ADR-0083, plan 0011 B2): a J-Link
// probe by serial number, a Bluetooth device by its id, or (plan 0041, ADR-0345) an NFC reader with
// the STICKER on it. One session per key; J-Link, BLE and NFC sessions share
// SessionRegistry::maxSessions.

#include "hwio/hw/ble/types.h"

#include <cstdint>
#include <string>
#include <variant>

namespace hwio::device {

struct ProbeKey {
    std::uint32_t sn = 0;
    friend bool operator==(const ProbeKey&, const ProbeKey&) = default;
};

struct BleKey {
    ble::BleDeviceId id;
    friend bool operator==(const BleKey&, const BleKey&) = default;
};

// An NFC session: the PC/SC reader (one session per reader: the card is opened exclusively) and
// the STICKER serial from get_basic_info (0 until known). The tag UID is logged, never an identity.
struct NfcKey {
    std::string reader;
    std::uint32_t serial = 0;
    friend bool operator==(const NfcKey&, const NfcKey&) = default;
};

using SessionKey = std::variant<ProbeKey, BleKey, NfcKey>;

} // namespace hwio::device
