#pragma once

// LoRaWAN keys export (plan 0041 step 8, ADR-0350), a port of the Manager's lrw_keys_export.dart
// and lrw_keys.dart. Unlike every config export, these files exist to hand the LoRaWAN keys over
// (to a network server), so nothing of the lorawan group is stripped. They never contain the
// STICKER secret key or vendor token, which are not lorawan settings.

#include "hwio/sticker/proto/messages.h"

#include <QJsonObject>

#include <cstdint>
#include <map>
#include <span>
#include <string>

namespace hwio::sticker::formats {

struct LorawanEntry {
    std::uint32_t serial = 0;
    std::map<std::uint32_t, proto::FieldValue> lorawan; // the lorawan group by field number
};

// CSV: `serial` then `lorawan.<proto3 JSON name>` for every lorawan setting in field-number order
// ("lorawan.region", "lorawan.subBand", ...); enums by name, bytes as upper-case hex, an unset
// field blank. CRLF.
[[nodiscard]] std::string buildLorawanKeysCsv(std::span<const LorawanEntry> entries);
// JSON: one object per device keyed like the CSV columns (values are the CSV cell strings,
// "serial" a number); unset fields left out; a single object for one device, else an array.
[[nodiscard]] std::string buildLorawanKeysJson(std::span<const LorawanEntry> entries);

// {"SN": serial, "Activation": "OTAA", "DevEUI": ..., "JoinEUI", "AppKey", "NwkKey", "DevAddr",
// "NwkSKey", "AppSKey"} with the present, non-empty keys in upper-case hex (lorawanKeysMap).
[[nodiscard]] QJsonObject lorawanKeysMap(const LorawanEntry& entry);
// The same as "Name: VALUE" lines (no trailing line break), for a .txt export.
[[nodiscard]] std::string lorawanKeysText(const LorawanEntry& entry);

} // namespace hwio::sticker::formats
