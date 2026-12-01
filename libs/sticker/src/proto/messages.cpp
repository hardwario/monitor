#include "hwio/sticker/proto/messages.h"

#include "hwio/core/error.h"
#include "hwio/core/result.h"
#include "hwio/sticker/config_schema.h"
#include "hwio/sticker/proto/wire.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <format>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

namespace hwio::sticker::proto {

namespace {

template <class... Ts> struct Overloaded : Ts... {
    using Ts::operator()...;
};

std::unexpected<Error> malformed(std::string_view what) {
    return std::unexpected(
        makeError(ErrorCode::InternalUnexpected, std::format("protobuf: {}", what)));
}

// Field numbers of the groups inside the messages that carry them (app_config.proto).
struct GroupNumbers {
    std::uint32_t setParam;
    std::uint32_t configDump;
    std::uint32_t getParam; // GetParam.<group>_field (repeated uint32)
};
constexpr std::array<GroupNumbers, configGroupCount> groupNumbers{
    GroupNumbers{.setParam = 1, .configDump = 3, .getParam = 1}, // lorawan
    GroupNumbers{.setParam = 2, .configDump = 4, .getParam = 2}, // application
    GroupNumbers{.setParam = 4, .configDump = 5, .getParam = 3}, // sensors
    GroupNumbers{.setParam = 5, .configDump = 6, .getParam = 4}, // alarms
    GroupNumbers{.setParam = 7, .configDump = 8, .getParam = 6}, // p2p
};
constexpr std::array<std::string_view, configGroupCount> groupNames{"lorawan", "application",
                                                                    "sensors", "alarms", "p2p"};

const GroupNumbers& numbersOf(ConfigGroup group) {
    return groupNumbers.at(static_cast<std::size_t>(group));
}

std::optional<ConfigGroup> groupWith(std::uint32_t number, std::uint32_t GroupNumbers::* member) {
    for (std::size_t i = 0; i < groupNumbers.size(); ++i) {
        if (groupNumbers.at(i).*member == number) {
            return static_cast<ConfigGroup>(i);
        }
    }
    return std::nullopt;
}

Result<std::map<std::uint32_t, FieldValue>> decodeGroup(ConfigGroup group,
                                                        std::span<const std::byte> data) {
    std::map<std::uint32_t, FieldValue> fields;
    Reader reader(data);
    while (true) {
        auto next = reader.next();
        if (!next) {
            return std::unexpected(std::move(next).error());
        }
        if (!*next) {
            return fields;
        }
        const Field& f = **next;
        const Setting* setting = findSetting(group, f.number);
        if (setting == nullptr) {
            continue; // unknown field: skipped (ADR-0343)
        }
        switch (setting->type) {
        case SettingType::Bool:
            if (f.type == WireType::Varint) {
                fields[f.number] = f.boolean();
            }
            break;
        case SettingType::Uint:
        case SettingType::Enum:
            if (f.type == WireType::Varint) {
                fields[f.number] = f.u32();
            }
            break;
        case SettingType::Bytes:
            if (f.type == WireType::LengthDelimited) {
                fields[f.number] = f.copy();
            }
            break;
        }
    }
}

template <class T> void optVarint(Writer& w, std::uint32_t field, const std::optional<T>& value) {
    if (value) {
        if constexpr (std::is_same_v<T, bool>) {
            w.boolean(field, *value);
        } else {
            w.varint(field, *value);
        }
    }
}

void optBytes(Writer& w, std::uint32_t field, const std::optional<Bytes>& value) {
    if (value) {
        w.bytes(field, *value);
    }
}

// Iterates the fields of `data`, calling `fn(field)`; returns the first error.
template <class Fn> Status forEachField(std::span<const std::byte> data, Fn fn) {
    Reader reader(data);
    while (true) {
        auto next = reader.next();
        if (!next) {
            return std::unexpected(std::move(next).error());
        }
        if (!*next) {
            return {};
        }
        if (auto handled = fn(**next); !handled) {
            return handled;
        }
    }
}

Status ok() { return {}; }

// The page field (number 1) of GetInfo / GetConfig / W1Scan / GetRadioState.
Result<std::optional<std::uint32_t>> decodePage(std::span<const std::byte> data) {
    std::optional<std::uint32_t> page;
    auto status = forEachField(data, [&page](const Field& f) {
        if (f.number == 1 && f.type == WireType::Varint) {
            page = f.u32();
        }
        return ok();
    });
    if (!status) {
        return std::unexpected(std::move(status).error());
    }
    return page;
}

Bytes encodePage(const std::optional<std::uint32_t>& page) {
    Writer w;
    optVarint(w, 1, page);
    return w.take();
}

// ---- scalar tables --------------------------------------------------------------------------

constexpr std::array telemetryTable{
    ScalarField{.number = 1, .name = "voltage", .isSigned = false},
    ScalarField{.number = 2, .name = "system_flags", .isSigned = false},
    ScalarField{.number = 3, .name = "temperature", .isSigned = true},
    ScalarField{.number = 4, .name = "humidity", .isSigned = false},
    ScalarField{.number = 5, .name = "pressure", .isSigned = false},
    ScalarField{.number = 6, .name = "altitude", .isSigned = true},
    ScalarField{.number = 7, .name = "illuminance", .isSigned = false},
    ScalarField{.number = 8, .name = "orientation", .isSigned = false},
    ScalarField{.number = 9, .name = "motion_count", .isSigned = false},
    ScalarField{.number = 18, .name = "hall_left_count", .isSigned = false},
    ScalarField{.number = 19, .name = "hall_left_flags", .isSigned = false},
    ScalarField{.number = 20, .name = "hall_right_count", .isSigned = false},
    ScalarField{.number = 21, .name = "hall_right_flags", .isSigned = false},
    ScalarField{.number = 22, .name = "input_a_count", .isSigned = false},
    ScalarField{.number = 23, .name = "input_a_flags", .isSigned = false},
    ScalarField{.number = 24, .name = "input_b_count", .isSigned = false},
    ScalarField{.number = 25, .name = "input_b_flags", .isSigned = false},
    ScalarField{.number = 26, .name = "accel_motion_count", .isSigned = false},
    ScalarField{.number = 30, .name = "input_a_voltage", .isSigned = false},
    ScalarField{.number = 31, .name = "input_b_voltage", .isSigned = false},
};

constexpr std::array radioStateTable{
    ScalarField{.number = 1, .name = "state", .isSigned = false},
    ScalarField{.number = 2, .name = "sf", .isSigned = false},
    ScalarField{.number = 3, .name = "datarate", .isSigned = false},
    ScalarField{.number = 4, .name = "tx_power_dbm", .isSigned = true},
    ScalarField{.number = 5, .name = "dl_rssi", .isSigned = true},
    ScalarField{.number = 6, .name = "dl_snr", .isSigned = true},
    ScalarField{.number = 7, .name = "dl_age_s", .isSigned = false},
    ScalarField{.number = 8, .name = "dl_unix_time", .isSigned = false},
    ScalarField{.number = 9, .name = "ul_rssi", .isSigned = true},
    ScalarField{.number = 10, .name = "ul_snr", .isSigned = true},
    ScalarField{.number = 11, .name = "ul_margin", .isSigned = false},
    ScalarField{.number = 12, .name = "ul_gw_count", .isSigned = false},
    ScalarField{.number = 13, .name = "dev_addr", .isSigned = false},
    ScalarField{.number = 14, .name = "fcnt_up", .isSigned = false},
    ScalarField{.number = 15, .name = "fail_streak", .isSigned = false},
    ScalarField{.number = 16, .name = "join_attempts", .isSigned = false},
    ScalarField{.number = 17, .name = "duty_blocked_s", .isSigned = false},
    ScalarField{.number = 18, .name = "airtime_hour_ms", .isSigned = false},
    ScalarField{.number = 19, .name = "uptime_s", .isSigned = false},
    ScalarField{.number = 20, .name = "tx_count", .isSigned = false},
    ScalarField{.number = 21, .name = "rx_count", .isSigned = false},
    ScalarField{.number = 22, .name = "retry_count", .isSigned = false},
    ScalarField{.number = 23, .name = "fail_count", .isSigned = false},
    ScalarField{.number = 24, .name = "tx_err_count", .isSigned = false},
    ScalarField{.number = 25, .name = "join_count", .isSigned = false},
};

const ScalarField* scalarIn(std::span<const ScalarField> table, std::uint32_t number) {
    for (const ScalarField& f : table) {
        if (f.number == number) {
            return &f;
        }
    }
    return nullptr;
}

void encodeScalars(Writer& w, std::span<const ScalarField> table,
                   const std::map<std::uint32_t, std::int64_t>& values) {
    for (const auto& [number, value] : values) {
        const ScalarField* f = scalarIn(table, number);
        if (f == nullptr) {
            continue;
        }
        if (f->isSigned) {
            w.sint32(number, static_cast<std::int32_t>(value));
        } else {
            w.varint(number, static_cast<std::uint32_t>(value));
        }
    }
}

void decodeScalar(std::span<const ScalarField> table, const Field& f,
                  std::map<std::uint32_t, std::int64_t>& values) {
    const ScalarField* sf = scalarIn(table, f.number);
    if (sf != nullptr && f.type == WireType::Varint) {
        values[f.number] = sf->isSigned ? std::int64_t{f.s32()} : std::int64_t{f.u32()};
    }
}

// ---- Command bodies ------------------------------------------------------------------------

Bytes encodeBody(const SetParam& m) {
    Writer w;
    for (const auto& [group, fields] : m.config.groups) {
        if (!fields.empty()) {
            w.bytes(numbersOf(group).setParam, encodeGroup(group, fields));
        }
    }
    optVarint(w, 3, m.save);
    optVarint(w, 6, m.alarmsReplace);
    return w.take();
}

Bytes encodeBody(const GetParam& m) {
    Writer w;
    for (const auto& [group, fields] : m.fields) {
        w.packedVarints(numbersOf(group).getParam, fields);
    }
    optVarint(w, 5, m.page);
    return w.take();
}

Bytes encodeBody(const GetInfo& m) { return encodePage(m.page); }
Bytes encodeBody(const GetConfig& m) { return encodePage(m.page); }
Bytes encodeBody(const W1ScanCommand& m) { return encodePage(m.page); }
Bytes encodeBody(const GetRadioState& m) { return encodePage(m.page); }

Bytes encodeBody(const ResetCounters& m) {
    Writer w;
    optVarint(w, 1, m.hallLeft);
    optVarint(w, 2, m.hallRight);
    optVarint(w, 3, m.inputA);
    optVarint(w, 4, m.inputB);
    return w.take();
}

Bytes encodeBody(const ClockSync& m) {
    Writer w;
    optVarint(w, 1, m.unixTime);
    return w.take();
}

Bytes encodeBody(const ReqHistoryPage& m) {
    Writer w;
    optVarint(w, 1, m.fromUnix);
    optVarint(w, 2, m.toUnix);
    optVarint(w, 3, m.startOrd);
    return w.take();
}

Bytes encodeBody(const SetSecretKey& m) {
    Writer w;
    w.bytes(1, m.key);
    return w.take();
}

Bytes encodeBody(const VendorReset& m) {
    Writer w;
    w.bytes(1, m.key);
    return w.take();
}

Bytes encodeBody(const ClaimActive& m) {
    Writer w;
    optBytes(w, 1, m.newClaimToken);
    return w.take();
}

Bytes encodeBody(const BuzzerPlay& m) {
    Writer w;
    optVarint(w, 1, m.kind);
    optVarint(w, 2, m.repeatS);
    return w.take();
}

template <class T> Bytes encodeBody(const T& /*empty*/) { return {}; }

// The field number of each CommandBody alternative, in variant order.
constexpr std::array<std::uint32_t, std::variant_size_v<CommandBody>> commandIds{
    2, 3, 4, 5, 6, 7, 8, 10, 12, 13, 14, 16, 17, 18, 21, 23, 24, 25, 26, 27, 28, 29, 30, 31, 32};
constexpr std::array<std::string_view, std::variant_size_v<CommandBody>> commandNames{
    "set_param",     "get_param",      "get_info",       "get_config",        "settings_save",
    "reboot",        "device_reset",   "reset_counters", "clock_sync",        "req_history_page",
    "w1_scan",       "lrw_reset",      "lrw_join",       "enter_calibration", "sample",
    "factory_reset", "set_secret_key", "claim_done",     "vendor_reset",      "claim_active",
    "buzzer_play",   "get_claim_info", "get_basic_info", "get_settings",      "get_radio_state"};

Result<SetParam> decodeSetParam(std::span<const std::byte> data) {
    SetParam m;
    auto status = forEachField(data, [&m](const Field& f) -> Status {
        if (f.number == 3 && f.type == WireType::Varint) {
            m.save = f.boolean();
        } else if (f.number == 6 && f.type == WireType::Varint) {
            m.alarmsReplace = f.boolean();
        } else if (f.type == WireType::LengthDelimited) {
            if (const auto group = groupWith(f.number, &GroupNumbers::setParam)) {
                auto fields = decodeGroup(*group, f.bytes);
                if (!fields) {
                    return std::unexpected(std::move(fields).error());
                }
                for (auto& [number, value] : *fields) {
                    m.config.set(*group, number, std::move(value));
                }
            }
        }
        return {};
    });
    if (!status) {
        return std::unexpected(std::move(status).error());
    }
    return m;
}

Result<GetParam> decodeGetParam(std::span<const std::byte> data) {
    GetParam m;
    auto status = forEachField(data, [&m](const Field& f) -> Status {
        if (f.number == 5 && f.type == WireType::Varint) {
            m.page = f.u32();
            return {};
        }
        if (const auto group = groupWith(f.number, &GroupNumbers::getParam)) {
            auto values = packedVarints(f);
            if (!values) {
                return std::unexpected(std::move(values).error());
            }
            auto& list = m.fields[*group];
            list.insert(list.end(), values->begin(), values->end());
            if (list.size() > maxRepeated) {
                return malformed("too many get_param fields");
            }
        }
        return {};
    });
    if (!status) {
        return std::unexpected(std::move(status).error());
    }
    return m;
}

template <class T> Result<CommandBody> asBody(Result<T> m) {
    if (!m) {
        return std::unexpected(std::move(m).error());
    }
    return CommandBody(std::move(*m));
}

// GetInfo / GetConfig / W1Scan / GetRadioState: the page field only.
template <class T> Result<CommandBody> pagedBody(std::span<const std::byte> data) {
    auto page = decodePage(data);
    if (!page) {
        return std::unexpected(std::move(page).error());
    }
    return CommandBody(T{.page = *page});
}

// SetSecretKey / VendorReset: the key in field 1.
template <class T> Result<CommandBody> keyBody(std::span<const std::byte> data) {
    Bytes key;
    auto status = forEachField(data, [&key](const Field& f) {
        if (f.number == 1 && f.type == WireType::LengthDelimited) {
            key = f.copy();
        }
        return ok();
    });
    if (!status) {
        return std::unexpected(std::move(status).error());
    }
    return CommandBody(T{.key = std::move(key)});
}

Result<ResetCounters> decodeResetCounters(std::span<const std::byte> data) {
    ResetCounters m;
    auto status = forEachField(data, [&m](const Field& f) {
        if (f.type == WireType::Varint) {
            switch (f.number) {
            case 1:
                m.hallLeft = f.boolean();
                break;
            case 2:
                m.hallRight = f.boolean();
                break;
            case 3:
                m.inputA = f.boolean();
                break;
            case 4:
                m.inputB = f.boolean();
                break;
            default:
                break;
            }
        }
        return ok();
    });
    if (!status) {
        return std::unexpected(std::move(status).error());
    }
    return m;
}

Result<ClockSync> decodeClockSync(std::span<const std::byte> data) {
    ClockSync m;
    auto page = decodePage(data); // field 1 = unix_time
    if (!page) {
        return std::unexpected(std::move(page).error());
    }
    m.unixTime = *page;
    return m;
}

Result<ReqHistoryPage> decodeReqHistoryPage(std::span<const std::byte> data) {
    ReqHistoryPage m;
    auto status = forEachField(data, [&m](const Field& f) {
        if (f.type == WireType::Varint) {
            if (f.number == 1) {
                m.fromUnix = f.u32();
            } else if (f.number == 2) {
                m.toUnix = f.u32();
            } else if (f.number == 3) {
                m.startOrd = f.u32();
            }
        }
        return ok();
    });
    if (!status) {
        return std::unexpected(std::move(status).error());
    }
    return m;
}

Result<ClaimActive> decodeClaimActive(std::span<const std::byte> data) {
    ClaimActive m;
    auto status = forEachField(data, [&m](const Field& f) {
        if (f.number == 1 && f.type == WireType::LengthDelimited) {
            m.newClaimToken = f.copy();
        }
        return ok();
    });
    if (!status) {
        return std::unexpected(std::move(status).error());
    }
    return m;
}

Result<BuzzerPlay> decodeBuzzerPlay(std::span<const std::byte> data) {
    BuzzerPlay m;
    auto status = forEachField(data, [&m](const Field& f) {
        if (f.type == WireType::Varint) {
            if (f.number == 1) {
                m.kind = f.u32();
            } else if (f.number == 2) {
                m.repeatS = f.u32();
            }
        }
        return ok();
    });
    if (!status) {
        return std::unexpected(std::move(status).error());
    }
    return m;
}

Result<CommandBody> decodeBody(std::uint32_t id, std::span<const std::byte> data) {
    switch (id) {
    case 2:
        return asBody(decodeSetParam(data));
    case 3:
        return asBody(decodeGetParam(data));
    case 4:
        return pagedBody<GetInfo>(data);
    case 5:
        return pagedBody<GetConfig>(data);
    case 6:
        return CommandBody(SettingsSave{});
    case 7:
        return CommandBody(Reboot{});
    case 8:
        return CommandBody(DeviceReset{});
    case 10:
        return asBody(decodeResetCounters(data));
    case 12:
        return asBody(decodeClockSync(data));
    case 13:
        return asBody(decodeReqHistoryPage(data));
    case 14:
        return pagedBody<W1ScanCommand>(data);
    case 16:
        return CommandBody(LrwReset{});
    case 17:
        return CommandBody(LrwJoin{});
    case 18:
        return CommandBody(EnterCalibration{});
    case 21:
        return CommandBody(Sample{});
    case 23:
        return CommandBody(FactoryReset{});
    case 24:
        return keyBody<SetSecretKey>(data);
    case 25:
        return CommandBody(ClaimDone{});
    case 26:
        return keyBody<VendorReset>(data);
    case 27:
        return asBody(decodeClaimActive(data));
    case 28:
        return asBody(decodeBuzzerPlay(data));
    case 29:
        return CommandBody(GetClaimInfo{});
    case 30:
        return CommandBody(GetBasicInfo{});
    case 31:
        return CommandBody(GetSettings{});
    case 32:
        return pagedBody<GetRadioState>(data);
    default:
        return malformed(std::format("unknown command {}", id));
    }
}

// ---- Response bodies --------------------------------------------------------------------------

Bytes encodeBody(const BasicInfo& m) {
    Writer w;
    if (m.serialNumber != 0) {
        w.varint(1, m.serialNumber);
    }
    if (m.nonceCounter != 0) {
        w.varint(2, m.nonceCounter);
    }
    if (m.configVersion != 0) {
        w.varint(3, m.configVersion);
    }
    if (m.fwMajor != 0) {
        w.varint(4, m.fwMajor);
    }
    if (m.fwMinor != 0) {
        w.varint(5, m.fwMinor);
    }
    if (m.fwPatch != 0) {
        w.varint(6, m.fwPatch);
    }
    return w.take();
}

Bytes encodeBody(const ClaimInfo& m) {
    Writer w;
    if (m.serialNumber != 0) {
        w.varint(1, m.serialNumber);
    }
    if (!m.claimToken.empty()) {
        w.bytes(2, m.claimToken);
    }
    return w.take();
}

Bytes encodeAlarm(const AlarmStatus& a) {
    Writer w;
    if (a.slot != 0) {
        w.varint(1, a.slot);
    }
    if (a.type != 0) {
        w.varint(3, a.type);
    }
    if (a.channel != 0) {
        w.varint(4, a.channel);
    }
    optVarint(w, 5, a.sensorType);
    return w.take();
}

Bytes encodeBody(const Info& m) {
    Writer w;
    optVarint(w, 1, m.fwMajor);
    optVarint(w, 2, m.fwMinor);
    optVarint(w, 3, m.fwPatch);
    optVarint(w, 4, m.buildType);
    optVarint(w, 5, m.serialNumber);
    optVarint(w, 6, m.uptimeS);
    optVarint(w, 7, m.unixTime);
    optVarint(w, 8, m.debug);
    optBytes(w, 9, m.claimToken);
    optVarint(w, 10, m.battery);
    optVarint(w, 11, m.resetCause);
    optBytes(w, 13, m.devEui);
    optVarint(w, 14, m.deviceStatus);
    for (const AlarmStatus& a : m.activeAlarms) {
        w.bytes(15, encodeAlarm(a));
    }
    w.packedVarints(19, m.w1SlotState);
    optVarint(w, 20, m.faultReason);
    optVarint(w, 21, m.faultPc);
    optVarint(w, 22, m.faultLr);
    return w.take();
}

Bytes encodeBody(const ConfigDump& m) {
    Writer w;
    if (m.pageIndex != 0) {
        w.varint(1, m.pageIndex);
    }
    if (m.pageCount != 0) {
        w.varint(2, m.pageCount);
    }
    for (const auto& [group, fields] : m.config.groups) {
        if (!fields.empty()) {
            w.bytes(numbersOf(group).configDump, encodeGroup(group, fields));
        }
    }
    w.packedVarints(7, m.w1SlotType);
    return w.take();
}

Bytes encodeBody(const HistoryFrame& m) {
    Writer w;
    if (m.frameIndex != 0) {
        w.varint(1, m.frameIndex);
    }
    if (m.frameCount != 0) {
        w.varint(2, m.frameCount);
    }
    if (m.t0Unix != 0) {
        w.varint(3, m.t0Unix);
    }
    if (!m.samples.empty()) {
        w.bytes(4, m.samples);
    }
    if (m.present != 0) {
        w.varint(5, m.present);
    }
    if (m.intervalS != 0) {
        w.varint(6, m.intervalS);
    }
    optVarint(w, 7, m.timeSynced);
    optVarint(w, 8, m.nextOrd);
    optVarint(w, 9, m.hasMore);
    if (!m.channels.empty()) {
        w.bytes(10, m.channels);
    }
    if (!m.w1Types.empty()) {
        w.bytes(11, m.w1Types);
    }
    return w.take();
}

Bytes encodeBody(const DeviceError& m) {
    Writer w;
    if (m.code != DeviceErrorCode::Unknown) {
        w.varint(1, static_cast<std::uint32_t>(m.code));
    }
    if (m.faultField != 0) {
        w.varint(2, m.faultField);
    }
    if (!m.detail.empty()) {
        w.string(3, m.detail);
    }
    return w.take();
}

Bytes encodeBody(const W1ScanResult& m) {
    Writer w;
    for (const Bytes& rom : m.roms) {
        w.bytes(1, rom);
    }
    return w.take();
}

Bytes encodeBody(const Telemetry& m) {
    Writer w;
    encodeScalars(w, telemetryTable, m.scalars);
    for (const SensorReading& r : m.w1Sensors) {
        Writer s;
        if (r.slot != 0) {
            s.varint(1, r.slot);
        }
        if (r.type != 0) {
            s.varint(2, r.type);
        }
        if (r.valid != 0) {
            s.varint(11, r.valid);
        }
        s.packedSint32(12, r.values);
        w.message(27, s);
    }
    if (m.pageIndex != 0) {
        w.varint(28, m.pageIndex);
    }
    if (m.pageCount != 0) {
        w.varint(29, m.pageCount);
    }
    return w.take();
}

Bytes encodeBody(const RadioState& m) {
    Writer w;
    encodeScalars(w, radioStateTable, m.fields);
    return w.take();
}

Result<BasicInfo> decodeBasicInfo(std::span<const std::byte> data) {
    BasicInfo m;
    auto status = forEachField(data, [&m](const Field& f) {
        if (f.type == WireType::Varint) {
            switch (f.number) {
            case 1:
                m.serialNumber = f.u32();
                break;
            case 2:
                m.nonceCounter = f.u32();
                break;
            case 3:
                m.configVersion = f.u32();
                break;
            case 4:
                m.fwMajor = f.u32();
                break;
            case 5:
                m.fwMinor = f.u32();
                break;
            case 6:
                m.fwPatch = f.u32();
                break;
            default:
                break;
            }
        }
        return ok();
    });
    if (!status) {
        return std::unexpected(std::move(status).error());
    }
    return m;
}

Result<AlarmStatus> decodeAlarm(std::span<const std::byte> data) {
    AlarmStatus a;
    auto status = forEachField(data, [&a](const Field& f) {
        if (f.type == WireType::Varint) {
            if (f.number == 1) {
                a.slot = f.u32();
            } else if (f.number == 3) {
                a.type = f.u32();
            } else if (f.number == 4) {
                a.channel = f.u32();
            } else if (f.number == 5) {
                a.sensorType = f.u32();
            }
        }
        return ok();
    });
    if (!status) {
        return std::unexpected(std::move(status).error());
    }
    return a;
}

// The length-delimited fields of Info; nullopt = not one of them.
std::optional<Status> decodeInfoBytes(Info& m, const Field& f) {
    switch (f.number) {
    case 9:
        m.claimToken = f.copy();
        return Status{};
    case 13:
        m.devEui = f.copy();
        return Status{};
    case 15: {
        auto alarm = decodeAlarm(f.bytes);
        if (!alarm) {
            return Status(std::unexpected(std::move(alarm).error()));
        }
        if (m.activeAlarms.size() < maxRepeated) {
            m.activeAlarms.push_back(*alarm);
        }
        return Status{};
    }
    default:
        return std::nullopt;
    }
}

// Info field 19: the packed 1-Wire slot states.
Status decodeInfoSlotStates(Info& m, const Field& f) {
    auto values = packedVarints(f);
    if (!values) {
        return std::unexpected(std::move(values).error());
    }
    for (const std::uint32_t v : *values) {
        if (m.w1SlotState.size() < maxRepeated) {
            m.w1SlotState.push_back(v);
        }
    }
    return {};
}

void decodeInfoVarint(Info& m, const Field& f) {
    switch (f.number) {
    case 1:
        m.fwMajor = f.u32();
        break;
    case 2:
        m.fwMinor = f.u32();
        break;
    case 3:
        m.fwPatch = f.u32();
        break;
    case 4:
        m.buildType = f.u32();
        break;
    case 5:
        m.serialNumber = f.u32();
        break;
    case 6:
        m.uptimeS = f.u32();
        break;
    case 7:
        m.unixTime = f.u32();
        break;
    case 8:
        m.debug = f.boolean();
        break;
    case 10:
        m.battery = f.u32();
        break;
    case 11:
        m.resetCause = f.u32();
        break;
    case 14:
        m.deviceStatus = f.u32();
        break;
    case 20:
        m.faultReason = f.u32();
        break;
    case 21:
        m.faultPc = f.u32();
        break;
    case 22:
        m.faultLr = f.u32();
        break;
    default:
        break;
    }
}

Result<Info> decodeInfo(std::span<const std::byte> data) {
    Info m;
    auto status = forEachField(data, [&m](const Field& f) -> Status {
        if (f.type == WireType::LengthDelimited) {
            if (auto handled = decodeInfoBytes(m, f)) {
                return *std::move(handled);
            }
        }
        if (f.number == 19) {
            return decodeInfoSlotStates(m, f);
        }
        if (f.type == WireType::Varint) {
            decodeInfoVarint(m, f);
        }
        return {};
    });
    if (!status) {
        return std::unexpected(std::move(status).error());
    }
    return m;
}

Result<ConfigDump> decodeConfigDump(std::span<const std::byte> data) {
    ConfigDump m;
    auto status = forEachField(data, [&m](const Field& f) -> Status {
        if (f.number == 1 && f.type == WireType::Varint) {
            m.pageIndex = f.u32();
        } else if (f.number == 2 && f.type == WireType::Varint) {
            m.pageCount = f.u32();
        } else if (f.number == 7) {
            auto values = packedVarints(f);
            if (!values) {
                return std::unexpected(std::move(values).error());
            }
            m.w1SlotType.insert(m.w1SlotType.end(), values->begin(), values->end());
        } else if (f.type == WireType::LengthDelimited) {
            if (const auto group = groupWith(f.number, &GroupNumbers::configDump)) {
                auto fields = decodeGroup(*group, f.bytes);
                if (!fields) {
                    return std::unexpected(std::move(fields).error());
                }
                for (auto& [number, value] : *fields) {
                    m.config.set(*group, number, std::move(value));
                }
            }
        }
        return {};
    });
    if (!status) {
        return std::unexpected(std::move(status).error());
    }
    return m;
}

Result<HistoryFrame> decodeHistoryFrame(std::span<const std::byte> data) {
    HistoryFrame m;
    auto status = forEachField(data, [&m](const Field& f) {
        if (f.type == WireType::LengthDelimited) {
            if (f.number == 4) {
                m.samples = f.copy();
            } else if (f.number == 10) {
                m.channels = f.copy();
            } else if (f.number == 11) {
                m.w1Types = f.copy();
            }
            return ok();
        }
        if (f.type != WireType::Varint) {
            return ok();
        }
        switch (f.number) {
        case 1:
            m.frameIndex = f.u32();
            break;
        case 2:
            m.frameCount = f.u32();
            break;
        case 3:
            m.t0Unix = f.u32();
            break;
        case 5:
            m.present = f.u32();
            break;
        case 6:
            m.intervalS = f.u32();
            break;
        case 7:
            m.timeSynced = f.boolean();
            break;
        case 8:
            m.nextOrd = f.u32();
            break;
        case 9:
            m.hasMore = f.boolean();
            break;
        default:
            break;
        }
        return ok();
    });
    if (!status) {
        return std::unexpected(std::move(status).error());
    }
    return m;
}

Result<DeviceError> decodeDeviceError(std::span<const std::byte> data) {
    DeviceError m;
    auto status = forEachField(data, [&m](const Field& f) {
        if (f.number == 1 && f.type == WireType::Varint) {
            m.code = static_cast<DeviceErrorCode>(f.u32());
        } else if (f.number == 2 && f.type == WireType::Varint) {
            m.faultField = f.u32();
        } else if (f.number == 3 && f.type == WireType::LengthDelimited) {
            const auto chars = f.bytes.first(std::min<std::size_t>(f.bytes.size(), 256));
            m.detail.reserve(chars.size());
            for (const std::byte c : chars) {
                m.detail.push_back(static_cast<char>(c));
            }
        }
        return ok();
    });
    if (!status) {
        return std::unexpected(std::move(status).error());
    }
    return m;
}

Result<SensorReading> decodeSensorReading(std::span<const std::byte> data) {
    SensorReading r;
    auto status = forEachField(data, [&r](const Field& f) -> Status {
        if (f.type == WireType::Varint) {
            if (f.number == 1) {
                r.slot = f.u32();
            } else if (f.number == 2) {
                r.type = f.u32();
            } else if (f.number == 11) {
                r.valid = f.u32();
            } else if (f.number == 12) {
                r.values.push_back(f.s32());
            }
        } else if (f.number == 12) {
            auto values = packedVarints(f);
            if (!values) {
                return std::unexpected(std::move(values).error());
            }
            for (const std::uint32_t v : *values) {
                if (r.values.size() < maxRepeated) {
                    r.values.push_back(unzigzag(v));
                }
            }
        }
        return {};
    });
    if (!status) {
        return std::unexpected(std::move(status).error());
    }
    return r;
}

Result<Telemetry> decodeTelemetry(std::span<const std::byte> data) {
    Telemetry m;
    auto status = forEachField(data, [&m](const Field& f) -> Status {
        if (f.number == 27 && f.type == WireType::LengthDelimited) {
            auto reading = decodeSensorReading(f.bytes);
            if (!reading) {
                return std::unexpected(std::move(reading).error());
            }
            if (m.w1Sensors.size() < maxRepeated) {
                m.w1Sensors.push_back(std::move(*reading));
            }
        } else if (f.number == 28 && f.type == WireType::Varint) {
            m.pageIndex = f.u32();
        } else if (f.number == 29 && f.type == WireType::Varint) {
            m.pageCount = f.u32();
        } else {
            decodeScalar(telemetryTable, f, m.scalars);
        }
        return {};
    });
    if (!status) {
        return std::unexpected(std::move(status).error());
    }
    return m;
}

Result<RadioState> decodeRadioState(std::span<const std::byte> data) {
    RadioState m;
    auto status = forEachField(data, [&m](const Field& f) {
        decodeScalar(radioStateTable, f, m.fields);
        return ok();
    });
    if (!status) {
        return std::unexpected(std::move(status).error());
    }
    return m;
}

template <class T> Result<ResponseBody> wrap(Result<T> value) {
    if (!value) {
        return std::unexpected(std::move(value).error());
    }
    return ResponseBody(std::move(*value));
}

Result<ResponseBody> decodeResponseBody(std::uint32_t number, std::span<const std::byte> data) {
    switch (number) {
    case 2:
        return ResponseBody(Ack{});
    case 3:
        return wrap(decodeInfo(data));
    case 4:
        return wrap(decodeConfigDump(data));
    case 5:
        return wrap(decodeHistoryFrame(data));
    case 6:
        return wrap(decodeDeviceError(data));
    case 7: {
        W1ScanResult m;
        auto status = forEachField(data, [&m](const Field& f) {
            if (f.number == 1 && f.type == WireType::LengthDelimited &&
                m.roms.size() < maxRepeated) {
                m.roms.push_back(f.copy());
            }
            return ok();
        });
        if (!status) {
            return std::unexpected(std::move(status).error());
        }
        return ResponseBody(std::move(m));
    }
    case 8:
        return wrap(decodeTelemetry(data));
    case 9: {
        ClaimInfo m;
        auto status = forEachField(data, [&m](const Field& f) {
            if (f.number == 1 && f.type == WireType::Varint) {
                m.serialNumber = f.u32();
            } else if (f.number == 2 && f.type == WireType::LengthDelimited) {
                m.claimToken = f.copy();
            }
            return ok();
        });
        if (!status) {
            return std::unexpected(std::move(status).error());
        }
        return ResponseBody(std::move(m));
    }
    case 10:
        return wrap(decodeBasicInfo(data));
    case 14:
        return wrap(decodeRadioState(data));
    default:
        return ResponseBody(std::monostate{});
    }
}

// The Response.body field number of each ResponseBody alternative (0 = none).
constexpr std::array<std::uint32_t, std::variant_size_v<ResponseBody>> responseIds{
    0, 2, 3, 4, 5, 6, 7, 8, 9, 10, 14};

} // namespace

// ---- groups -----------------------------------------------------------------------------------

std::string_view configGroupName(ConfigGroup group) noexcept {
    return groupNames.at(static_cast<std::size_t>(group));
}

std::optional<ConfigGroup> configGroupFromName(std::string_view name) noexcept {
    for (std::size_t i = 0; i < groupNames.size(); ++i) {
        if (groupNames.at(i) == name) {
            return static_cast<ConfigGroup>(i);
        }
    }
    return std::nullopt;
}

std::uint32_t configGroupNumber(ConfigGroup group) noexcept {
    return static_cast<std::uint32_t>(group) + 1;
}

bool ConfigValues::empty() const noexcept { return fieldCount() == 0; }

std::size_t ConfigValues::fieldCount() const noexcept {
    std::size_t count = 0;
    for (const auto& [group, fields] : groups) {
        count += fields.size();
    }
    return count;
}

void ConfigValues::merge(const ConfigValues& other) {
    for (const auto& [group, fields] : other.groups) {
        for (const auto& [number, value] : fields) {
            groups[group][number] = value;
        }
    }
}

const FieldValue* ConfigValues::find(ConfigGroup group, std::uint32_t field) const {
    const auto g = groups.find(group);
    if (g == groups.end()) {
        return nullptr;
    }
    const auto f = g->second.find(field);
    return f == g->second.end() ? nullptr : &f->second;
}

void ConfigValues::set(ConfigGroup group, std::uint32_t field, FieldValue value) {
    groups[group][field] = std::move(value);
}

Bytes encodeGroup(ConfigGroup group, const std::map<std::uint32_t, FieldValue>& fields) {
    Writer w;
    for (const auto& [number, value] : fields) {
        const Setting* setting = findSetting(group, number);
        if (setting == nullptr) {
            continue;
        }
        std::visit(Overloaded{[&](bool b) { w.boolean(number, b); },
                              [&](std::uint32_t n) { w.varint(number, n); },
                              [&](const Bytes& bytes) { w.bytes(number, bytes); }},
                   value);
    }
    return w.take();
}

// ---- Command ------------------------------------------------------------------------------------

std::uint32_t commandId(const CommandBody& body) noexcept { return commandIds.at(body.index()); }

std::string_view commandName(const CommandBody& body) noexcept {
    return commandNames.at(body.index());
}

Bytes encode(const Command& command) {
    Writer w;
    if (command.seq != 0) {
        w.varint(1, command.seq);
    }
    const Bytes body = std::visit([](const auto& b) { return encodeBody(b); }, command.body);
    w.bytes(commandId(command.body), body);
    return w.take();
}

Result<Command> decodeCommand(std::span<const std::byte> data) {
    Command command;
    std::optional<CommandBody> body;
    auto status = forEachField(data, [&](const Field& f) -> Status {
        if (f.number == 1 && f.type == WireType::Varint) {
            command.seq = f.u32();
        } else if (f.type == WireType::LengthDelimited && f.number >= 2) {
            auto decoded = decodeBody(f.number, f.bytes);
            if (!decoded) {
                return std::unexpected(std::move(decoded).error());
            }
            body = std::move(*decoded);
        }
        return {};
    });
    if (!status) {
        return std::unexpected(std::move(status).error());
    }
    if (!body) {
        return malformed("command without a body");
    }
    command.body = std::move(*body);
    return command;
}

// ---- Response -----------------------------------------------------------------------------------

void Info::merge(const Info& page) {
    const auto take = [](auto& mine, const auto& theirs) {
        if (theirs) {
            mine = theirs;
        }
    };
    take(fwMajor, page.fwMajor);
    take(fwMinor, page.fwMinor);
    take(fwPatch, page.fwPatch);
    take(buildType, page.buildType);
    take(serialNumber, page.serialNumber);
    take(uptimeS, page.uptimeS);
    take(unixTime, page.unixTime);
    take(debug, page.debug);
    take(claimToken, page.claimToken);
    take(battery, page.battery);
    take(resetCause, page.resetCause);
    take(devEui, page.devEui);
    take(deviceStatus, page.deviceStatus);
    take(faultReason, page.faultReason);
    take(faultPc, page.faultPc);
    take(faultLr, page.faultLr);
    for (const AlarmStatus& alarm : page.activeAlarms) {
        if (activeAlarms.size() < maxRepeated) {
            activeAlarms.push_back(alarm);
        }
    }
    for (const std::uint32_t state : page.w1SlotState) {
        if (w1SlotState.size() < maxRepeated) {
            w1SlotState.push_back(state);
        }
    }
}

void RadioState::merge(const RadioState& page) {
    for (const auto& [number, value] : page.fields) {
        fields[number] = value;
    }
}

std::span<const ScalarField> telemetryFields() noexcept { return telemetryTable; }
std::span<const ScalarField> radioStateFields() noexcept { return radioStateTable; }

std::string deviceErrorCodeName(DeviceErrorCode code) {
    switch (code) {
    case DeviceErrorCode::Unknown:
        return "UNKNOWN";
    case DeviceErrorCode::BadRequest:
        return "BAD_REQUEST";
    case DeviceErrorCode::OutOfRange:
        return "OUT_OF_RANGE";
    case DeviceErrorCode::NotReady:
        return "NOT_READY";
    case DeviceErrorCode::HistoryUnavailable:
        return "HISTORY_UNAVAILABLE";
    case DeviceErrorCode::UnsupportedField:
        return "UNSUPPORTED_FIELD";
    case DeviceErrorCode::PersistFailed:
        return "PERSIST_FAILED";
    case DeviceErrorCode::NotSupported:
        return "NOT_SUPPORTED";
    case DeviceErrorCode::NotWritable:
        return "NOT_WRITABLE";
    case DeviceErrorCode::BudgetTooSmall:
        return "BUDGET_TOO_SMALL";
    }
    return std::format("UNKNOWN_{}", static_cast<std::uint32_t>(code));
}

Bytes encode(const Response& response) {
    Writer w;
    if (response.seq != 0) {
        w.varint(1, response.seq);
    }
    std::visit(Overloaded{[](const std::monostate&) {},
                          [&](const auto& body) {
                              w.bytes(responseIds.at(response.body.index()), encodeBody(body));
                          }},
               response.body);
    if (response.pageIndex != 0) {
        w.varint(12, response.pageIndex);
    }
    if (response.pageCount != 0) {
        w.varint(13, response.pageCount);
    }
    return w.take();
}

Result<Response> decodeResponse(std::span<const std::byte> data) {
    if (data.size() > maxMessageSize) {
        return malformed("response too large");
    }
    Response response;
    auto status = forEachField(data, [&response](const Field& f) -> Status {
        if (f.type == WireType::Varint) {
            if (f.number == 1) {
                response.seq = f.u32();
            } else if (f.number == 12) {
                response.pageIndex = f.u32();
            } else if (f.number == 13) {
                response.pageCount = f.u32();
            }
            return {};
        }
        if (f.type == WireType::LengthDelimited) {
            auto body = decodeResponseBody(f.number, f.bytes);
            if (!body) {
                return std::unexpected(std::move(body).error());
            }
            if (!std::holds_alternative<std::monostate>(*body)) {
                response.body = std::move(*body);
            }
        }
        return {};
    });
    if (!status) {
        return std::unexpected(std::move(status).error());
    }
    return response;
}

std::uint32_t responsePageCount(const Response& response) noexcept {
    if (response.pageCount != 0) {
        return response.pageCount;
    }
    if (const auto* dump = std::get_if<ConfigDump>(&response.body);
        dump != nullptr && dump->pageCount != 0) {
        return dump->pageCount;
    }
    return 1;
}

std::uint32_t responsePageIndex(const Response& response) noexcept {
    if (response.pageCount != 0) {
        return response.pageIndex;
    }
    if (const auto* dump = std::get_if<ConfigDump>(&response.body); dump != nullptr) {
        return dump->pageIndex;
    }
    return 0;
}

bool responseAnswersCommand(const ResponseBody& response, const CommandBody& command) {
    if (std::holds_alternative<std::monostate>(response) || std::holds_alternative<Ack>(response) ||
        std::holds_alternative<DeviceError>(response)) {
        return true;
    }
    return std::visit(
        Overloaded{
            [&](const GetInfo&) { return std::holds_alternative<Info>(response); },
            [&](const ClockSync&) { return std::holds_alternative<Info>(response); },
            [&](const GetConfig&) { return std::holds_alternative<ConfigDump>(response); },
            [&](const GetParam&) { return std::holds_alternative<ConfigDump>(response); },
            [&](const GetSettings&) { return std::holds_alternative<ConfigDump>(response); },
            [&](const ReqHistoryPage&) { return std::holds_alternative<HistoryFrame>(response); },
            [&](const W1ScanCommand&) { return std::holds_alternative<W1ScanResult>(response); },
            [&](const Sample&) { return std::holds_alternative<Telemetry>(response); },
            [&](const GetClaimInfo&) { return std::holds_alternative<ClaimInfo>(response); },
            // Firmware v2.0.0 answers claim_active with claim_info (app_cmd.c).
            [&](const ClaimActive&) { return std::holds_alternative<ClaimInfo>(response); },
            [&](const GetBasicInfo&) { return std::holds_alternative<BasicInfo>(response); },
            [&](const GetRadioState&) { return std::holds_alternative<RadioState>(response); },
            [](const auto&) { return false; }},
        command);
}

// ---- schema check table -------------------------------------------------------------------------

namespace {

constexpr std::array codecFieldTable{
    CodecField{.message = "Command", .field = "seq", .number = 1},
    CodecField{.message = "Command", .field = "set_param", .number = 2},
    CodecField{.message = "Command", .field = "get_param", .number = 3},
    CodecField{.message = "Command", .field = "get_info", .number = 4},
    CodecField{.message = "Command", .field = "get_config", .number = 5},
    CodecField{.message = "Command", .field = "settings_save", .number = 6},
    CodecField{.message = "Command", .field = "reboot", .number = 7},
    CodecField{.message = "Command", .field = "device_reset", .number = 8},
    CodecField{.message = "Command", .field = "reset_counters", .number = 10},
    CodecField{.message = "Command", .field = "clock_sync", .number = 12},
    CodecField{.message = "Command", .field = "req_history_page", .number = 13},
    CodecField{.message = "Command", .field = "w1_scan", .number = 14},
    CodecField{.message = "Command", .field = "lrw_reset", .number = 16},
    CodecField{.message = "Command", .field = "lrw_join", .number = 17},
    CodecField{.message = "Command", .field = "enter_calibration", .number = 18},
    CodecField{.message = "Command", .field = "sample", .number = 21},
    CodecField{.message = "Command", .field = "factory_reset", .number = 23},
    CodecField{.message = "Command", .field = "set_secret_key", .number = 24},
    CodecField{.message = "Command", .field = "claim_done", .number = 25},
    CodecField{.message = "Command", .field = "vendor_reset", .number = 26},
    CodecField{.message = "Command", .field = "claim_active", .number = 27},
    CodecField{.message = "Command", .field = "buzzer_play", .number = 28},
    CodecField{.message = "Command", .field = "get_claim_info", .number = 29},
    CodecField{.message = "Command", .field = "get_basic_info", .number = 30},
    CodecField{.message = "Command", .field = "get_settings", .number = 31},
    CodecField{.message = "Command", .field = "get_radio_state", .number = 32},
    CodecField{.message = "Command.SetParam", .field = "lorawan", .number = 1},
    CodecField{.message = "Command.SetParam", .field = "application", .number = 2},
    CodecField{.message = "Command.SetParam", .field = "save", .number = 3},
    CodecField{.message = "Command.SetParam", .field = "sensors", .number = 4},
    CodecField{.message = "Command.SetParam", .field = "alarms", .number = 5},
    CodecField{.message = "Command.SetParam", .field = "alarms_replace", .number = 6},
    CodecField{.message = "Command.SetParam", .field = "p2p", .number = 7},
    CodecField{.message = "Command.GetParam", .field = "lorawan_field", .number = 1},
    CodecField{.message = "Command.GetParam", .field = "application_field", .number = 2},
    CodecField{.message = "Command.GetParam", .field = "sensors_field", .number = 3},
    CodecField{.message = "Command.GetParam", .field = "alarms_field", .number = 4},
    CodecField{.message = "Command.GetParam", .field = "page", .number = 5},
    CodecField{.message = "Command.GetParam", .field = "p2p_field", .number = 6},
    CodecField{.message = "Command.GetInfo", .field = "page", .number = 1},
    CodecField{.message = "Command.GetConfig", .field = "page", .number = 1},
    CodecField{.message = "Command.ResetCounters", .field = "hall_left", .number = 1},
    CodecField{.message = "Command.ResetCounters", .field = "hall_right", .number = 2},
    CodecField{.message = "Command.ResetCounters", .field = "input_a", .number = 3},
    CodecField{.message = "Command.ResetCounters", .field = "input_b", .number = 4},
    CodecField{.message = "Command.ReqHistoryPage", .field = "from_unix", .number = 1},
    CodecField{.message = "Command.ReqHistoryPage", .field = "to_unix", .number = 2},
    CodecField{.message = "Command.ReqHistoryPage", .field = "start_ord", .number = 3},
    CodecField{.message = "Command.ClockSync", .field = "unix_time", .number = 1},
    CodecField{.message = "Command.W1Scan", .field = "page", .number = 1},
    CodecField{.message = "Command.SetSecretKey", .field = "key", .number = 1},
    CodecField{.message = "Command.ClaimActive", .field = "new_claim_token", .number = 1},
    CodecField{.message = "Command.BuzzerPlay", .field = "kind", .number = 1},
    CodecField{.message = "Command.BuzzerPlay", .field = "repeat_s", .number = 2},
    CodecField{.message = "Command.GetRadioState", .field = "page", .number = 1},
    CodecField{.message = "Response", .field = "seq", .number = 1},
    CodecField{.message = "Response", .field = "ack", .number = 2},
    CodecField{.message = "Response", .field = "info", .number = 3},
    CodecField{.message = "Response", .field = "config_dump", .number = 4},
    CodecField{.message = "Response", .field = "history_frame", .number = 5},
    CodecField{.message = "Response", .field = "error", .number = 6},
    CodecField{.message = "Response", .field = "w1_scan", .number = 7},
    CodecField{.message = "Response", .field = "sample", .number = 8},
    CodecField{.message = "Response", .field = "claim_info", .number = 9},
    CodecField{.message = "Response", .field = "basic_info", .number = 10},
    CodecField{.message = "Response", .field = "page_index", .number = 12},
    CodecField{.message = "Response", .field = "page_count", .number = 13},
    CodecField{.message = "Response", .field = "radio_state", .number = 14},
    CodecField{.message = "Response.BasicInfo", .field = "serial_number", .number = 1},
    CodecField{.message = "Response.BasicInfo", .field = "nonce_counter", .number = 2},
    CodecField{.message = "Response.BasicInfo", .field = "config_version", .number = 3},
    CodecField{.message = "Response.BasicInfo", .field = "fw_major", .number = 4},
    CodecField{.message = "Response.BasicInfo", .field = "fw_minor", .number = 5},
    CodecField{.message = "Response.BasicInfo", .field = "fw_patch", .number = 6},
    CodecField{.message = "Response.Info", .field = "fw_major", .number = 1},
    CodecField{.message = "Response.Info", .field = "fw_minor", .number = 2},
    CodecField{.message = "Response.Info", .field = "fw_patch", .number = 3},
    CodecField{.message = "Response.Info", .field = "build_type", .number = 4},
    CodecField{.message = "Response.Info", .field = "serial_number", .number = 5},
    CodecField{.message = "Response.Info", .field = "uptime_s", .number = 6},
    CodecField{.message = "Response.Info", .field = "unix_time", .number = 7},
    CodecField{.message = "Response.Info", .field = "debug", .number = 8},
    CodecField{.message = "Response.Info", .field = "claim_token", .number = 9},
    CodecField{.message = "Response.Info", .field = "battery", .number = 10},
    CodecField{.message = "Response.Info", .field = "reset_cause", .number = 11},
    CodecField{.message = "Response.Info", .field = "dev_eui", .number = 13},
    CodecField{.message = "Response.Info", .field = "device_status", .number = 14},
    CodecField{.message = "Response.Info", .field = "active_alarms", .number = 15},
    CodecField{.message = "Response.Info", .field = "w1_slot_state", .number = 19},
    CodecField{.message = "Response.Info", .field = "fault_reason", .number = 20},
    CodecField{.message = "Response.Info", .field = "fault_pc", .number = 21},
    CodecField{.message = "Response.Info", .field = "fault_lr", .number = 22},
    CodecField{.message = "Response.AlarmStatus", .field = "slot", .number = 1},
    CodecField{.message = "Response.AlarmStatus", .field = "type", .number = 3},
    CodecField{.message = "Response.AlarmStatus", .field = "channel", .number = 4},
    CodecField{.message = "Response.AlarmStatus", .field = "sensor_type", .number = 5},
    CodecField{.message = "Response.ConfigDump", .field = "page_index", .number = 1},
    CodecField{.message = "Response.ConfigDump", .field = "page_count", .number = 2},
    CodecField{.message = "Response.ConfigDump", .field = "lorawan", .number = 3},
    CodecField{.message = "Response.ConfigDump", .field = "application", .number = 4},
    CodecField{.message = "Response.ConfigDump", .field = "sensors", .number = 5},
    CodecField{.message = "Response.ConfigDump", .field = "alarms", .number = 6},
    CodecField{.message = "Response.ConfigDump", .field = "w1_slot_type", .number = 7},
    CodecField{.message = "Response.ConfigDump", .field = "p2p", .number = 8},
    CodecField{.message = "Response.HistoryFrame", .field = "frame_index", .number = 1},
    CodecField{.message = "Response.HistoryFrame", .field = "frame_count", .number = 2},
    CodecField{.message = "Response.HistoryFrame", .field = "t0_unix", .number = 3},
    CodecField{.message = "Response.HistoryFrame", .field = "samples", .number = 4},
    CodecField{.message = "Response.HistoryFrame", .field = "present", .number = 5},
    CodecField{.message = "Response.HistoryFrame", .field = "interval_s", .number = 6},
    CodecField{.message = "Response.HistoryFrame", .field = "time_synced", .number = 7},
    CodecField{.message = "Response.HistoryFrame", .field = "next_ord", .number = 8},
    CodecField{.message = "Response.HistoryFrame", .field = "has_more", .number = 9},
    CodecField{.message = "Response.HistoryFrame", .field = "channels", .number = 10},
    CodecField{.message = "Response.HistoryFrame", .field = "w1_types", .number = 11},
    CodecField{.message = "Response.Error", .field = "code", .number = 1},
    CodecField{.message = "Response.Error", .field = "fault_field", .number = 2},
    CodecField{.message = "Response.Error", .field = "detail", .number = 3},
    CodecField{.message = "Response.W1Scan", .field = "rom", .number = 1},
    CodecField{.message = "Response.RadioState", .field = "state", .number = 1},
    CodecField{.message = "Response.RadioState", .field = "join_count", .number = 25},
    CodecField{.message = "ClaimInfo", .field = "serial_number", .number = 1},
    CodecField{.message = "ClaimInfo", .field = "claim_token", .number = 2},
    CodecField{.message = "Telemetry", .field = "voltage", .number = 1},
    CodecField{.message = "Telemetry", .field = "temperature", .number = 3},
    CodecField{.message = "Telemetry", .field = "w1_sensors", .number = 27},
    CodecField{.message = "Telemetry", .field = "page_index", .number = 28},
    CodecField{.message = "Telemetry", .field = "page_count", .number = 29},
    CodecField{.message = "Telemetry", .field = "input_b_voltage", .number = 31},
    CodecField{.message = "SensorReading", .field = "slot", .number = 1},
    CodecField{.message = "SensorReading", .field = "type", .number = 2},
    CodecField{.message = "SensorReading", .field = "valid", .number = 11},
    CodecField{.message = "SensorReading", .field = "value", .number = 12},
    CodecField{.message = "AppConfigMessage", .field = "lorawan", .number = 5},
    CodecField{.message = "AppConfigMessage", .field = "application", .number = 6},
    CodecField{.message = "AppConfigMessage", .field = "sensors", .number = 7},
    CodecField{.message = "AppConfigMessage", .field = "alarms", .number = 8},
    CodecField{.message = "AppConfigMessage", .field = "p2p", .number = 11},
};

} // namespace

std::span<const CodecField> codecFields() noexcept { return codecFieldTable; }

} // namespace hwio::sticker::proto
