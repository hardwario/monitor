#pragma once

// Typed C++ structs and the hand codec for the STICKER `Command` / `Response` protobuf messages of
// app_config.proto v2.0.0 (sticker-firmware df27e86, vendored in libs/sticker/schema; ADR-0343).
//
// Configuration groups (AppConfigMessage.Lorawan, .Application, .Sensors, .Alarms, .P2P) are held
// as ConfigValues keyed by field number; the type of every field comes from the settings schema
// (config_schema.h), so encoding and decoding follow the vendored schema exactly. Telemetry and
// RadioState, which are display-only, keep their scalar fields keyed by number with a name table.
//
// Decoding skips unknown fields; repeated fields are capped (maxRepeated). Both directions are
// implemented: the host encodes Commands and decodes Responses, the test fake does the reverse.

#include "hwio/core/result.h"
#include "hwio/sticker/proto/wire.h"

#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace hwio::sticker::proto {

// Bound of every repeated field after decoding.
inline constexpr std::size_t maxRepeated = 256;

// AppConfigMessage groups (the order is the firmware's group index - 1: fault_field = group*100).
enum class ConfigGroup : std::uint8_t {
    Lorawan,
    Application,
    Sensors,
    Alarms,
    P2p,
};
inline constexpr std::size_t configGroupCount = 5;

// "lorawan", "application", "sensors", "alarms", "p2p".
[[nodiscard]] std::string_view configGroupName(ConfigGroup group) noexcept;
[[nodiscard]] std::optional<ConfigGroup> configGroupFromName(std::string_view name) noexcept;
// Firmware group number of Error.fault_field (1 lorawan ... 5 p2p).
[[nodiscard]] std::uint32_t configGroupNumber(ConfigGroup group) noexcept;

// A field value: bool, an unsigned integer or enum value, or bytes.
using FieldValue = std::variant<bool, std::uint32_t, Bytes>;

struct ConfigValues {
    std::map<ConfigGroup, std::map<std::uint32_t, FieldValue>> groups;

    [[nodiscard]] bool empty() const noexcept;
    [[nodiscard]] std::size_t fieldCount() const noexcept;
    // Adds or replaces every field of `other`.
    void merge(const ConfigValues& other);
    [[nodiscard]] const FieldValue* find(ConfigGroup group, std::uint32_t field) const;
    void set(ConfigGroup group, std::uint32_t field, FieldValue value);

    friend bool operator==(const ConfigValues&, const ConfigValues&) = default;
};

// Encodes one group as its AppConfigMessage sub-message (fields with an unknown schema entry are
// skipped). Exposed for set_param splitting.
[[nodiscard]] Bytes encodeGroup(ConfigGroup group,
                                const std::map<std::uint32_t, FieldValue>& fields);

// ---- Command ----------------------------------------------------------------------------------

struct SetParam {
    ConfigValues config;
    std::optional<bool> save;
    std::optional<bool> alarmsReplace;
    friend bool operator==(const SetParam&, const SetParam&) = default;
};
struct GetParam {
    std::map<ConfigGroup, std::vector<std::uint32_t>> fields;
    std::optional<std::uint32_t> page;
    friend bool operator==(const GetParam&, const GetParam&) = default;
};
struct GetInfo {
    std::optional<std::uint32_t> page;
    friend bool operator==(const GetInfo&, const GetInfo&) = default;
};
struct GetConfig {
    std::optional<std::uint32_t> page;
    friend bool operator==(const GetConfig&, const GetConfig&) = default;
};
struct SettingsSave {
    friend bool operator==(const SettingsSave&, const SettingsSave&) = default;
};
struct Reboot {
    friend bool operator==(const Reboot&, const Reboot&) = default;
};
struct DeviceReset {
    friend bool operator==(const DeviceReset&, const DeviceReset&) = default;
};
struct ResetCounters {
    std::optional<bool> hallLeft;
    std::optional<bool> hallRight;
    std::optional<bool> inputA;
    std::optional<bool> inputB;
    friend bool operator==(const ResetCounters&, const ResetCounters&) = default;
};
struct ClockSync {
    std::optional<std::uint32_t> unixTime;
    friend bool operator==(const ClockSync&, const ClockSync&) = default;
};
struct ReqHistoryPage {
    std::optional<std::uint32_t> fromUnix;
    std::optional<std::uint32_t> toUnix;
    std::optional<std::uint32_t> startOrd;
    friend bool operator==(const ReqHistoryPage&, const ReqHistoryPage&) = default;
};
struct W1ScanCommand {
    std::optional<std::uint32_t> page;
    friend bool operator==(const W1ScanCommand&, const W1ScanCommand&) = default;
};
struct LrwReset {
    friend bool operator==(const LrwReset&, const LrwReset&) = default;
};
struct LrwJoin {
    friend bool operator==(const LrwJoin&, const LrwJoin&) = default;
};
struct EnterCalibration {
    friend bool operator==(const EnterCalibration&, const EnterCalibration&) = default;
};
struct Sample {
    friend bool operator==(const Sample&, const Sample&) = default;
};
struct FactoryReset {
    friend bool operator==(const FactoryReset&, const FactoryReset&) = default;
};
// The key bytes of set_secret_key / vendor_reset. Holds secret material: callers wipe it.
struct SetSecretKey {
    Bytes key;
    friend bool operator==(const SetSecretKey&, const SetSecretKey&) = default;
};
struct VendorReset {
    Bytes key;
    friend bool operator==(const VendorReset&, const VendorReset&) = default;
};
struct ClaimDone {
    friend bool operator==(const ClaimDone&, const ClaimDone&) = default;
};
struct ClaimActive {
    std::optional<Bytes> newClaimToken;
    friend bool operator==(const ClaimActive&, const ClaimActive&) = default;
};
struct BuzzerPlay {
    std::optional<std::uint32_t> kind;
    std::optional<std::uint32_t> repeatS;
    friend bool operator==(const BuzzerPlay&, const BuzzerPlay&) = default;
};
struct GetClaimInfo {
    friend bool operator==(const GetClaimInfo&, const GetClaimInfo&) = default;
};
struct GetBasicInfo {
    friend bool operator==(const GetBasicInfo&, const GetBasicInfo&) = default;
};
struct GetSettings {
    friend bool operator==(const GetSettings&, const GetSettings&) = default;
};
struct GetRadioState {
    std::optional<std::uint32_t> page;
    friend bool operator==(const GetRadioState&, const GetRadioState&) = default;
};

// The 25 NFC commands of app_config.yml (ids 9 force_send and 11 req_history are LoRaWAN only;
// 15, 19, 20, 22 are retired), in field-number order.
using CommandBody =
    std::variant<SetParam, GetParam, GetInfo, GetConfig, SettingsSave, Reboot, DeviceReset,
                 ResetCounters, ClockSync, ReqHistoryPage, W1ScanCommand, LrwReset, LrwJoin,
                 EnterCalibration, Sample, FactoryReset, SetSecretKey, ClaimDone, VendorReset,
                 ClaimActive, BuzzerPlay, GetClaimInfo, GetBasicInfo, GetSettings, GetRadioState>;

struct Command {
    std::uint32_t seq = 0;
    CommandBody body;
    friend bool operator==(const Command&, const Command&) = default;
};

// The `Command.body` field number of the alternative held by `body` (2 set_param ... 32).
[[nodiscard]] std::uint32_t commandId(const CommandBody& body) noexcept;
// "set_param", "get_info", ... (the firmware's command names).
[[nodiscard]] std::string_view commandName(const CommandBody& body) noexcept;

[[nodiscard]] Bytes encode(const Command& command);
// Errors: internal.unexpected (malformed, or no / an unknown body).
[[nodiscard]] Result<Command> decodeCommand(std::span<const std::byte> data);

// ---- Response -----------------------------------------------------------------------------------

struct Ack {
    friend bool operator==(const Ack&, const Ack&) = default;
};

struct BasicInfo {
    std::uint32_t serialNumber = 0;
    std::uint32_t nonceCounter = 0;
    std::uint32_t configVersion = 0;
    std::uint32_t fwMajor = 0;
    std::uint32_t fwMinor = 0;
    std::uint32_t fwPatch = 0;
    friend bool operator==(const BasicInfo&, const BasicInfo&) = default;
};

struct ClaimInfo {
    std::uint32_t serialNumber = 0;
    Bytes claimToken;
    friend bool operator==(const ClaimInfo&, const ClaimInfo&) = default;
};

struct AlarmStatus {
    std::uint32_t slot = 0;
    std::uint32_t type = 0;
    std::uint32_t channel = 0;
    std::optional<std::uint32_t> sensorType;
    friend bool operator==(const AlarmStatus&, const AlarmStatus&) = default;
};

// Response.Info. Every scalar is optional so the fields of a paged Info can be merged (a field is
// on exactly one page).
struct Info {
    std::optional<std::uint32_t> fwMajor;
    std::optional<std::uint32_t> fwMinor;
    std::optional<std::uint32_t> fwPatch;
    std::optional<std::uint32_t> buildType; // 0 main, 1 dev, 2 custom
    std::optional<std::uint32_t> serialNumber;
    std::optional<std::uint32_t> uptimeS;
    std::optional<std::uint32_t> unixTime;
    std::optional<bool> debug;
    std::optional<Bytes> claimToken;
    std::optional<std::uint32_t> battery; // mV
    std::optional<std::uint32_t> resetCause;
    std::optional<Bytes> devEui;
    std::optional<std::uint32_t> deviceStatus;
    std::vector<AlarmStatus> activeAlarms;
    std::vector<std::uint32_t> w1SlotState;
    std::optional<std::uint32_t> faultReason;
    std::optional<std::uint32_t> faultPc;
    std::optional<std::uint32_t> faultLr;

    // Takes every field `page` carries; appends its alarms and slot states.
    void merge(const Info& page);
    friend bool operator==(const Info&, const Info&) = default;
};

struct ConfigDump {
    std::uint32_t pageIndex = 0; // deprecated since FW #425, read for older firmware
    std::uint32_t pageCount = 0;
    ConfigValues config;
    std::vector<std::uint32_t> w1SlotType;
    friend bool operator==(const ConfigDump&, const ConfigDump&) = default;
};

struct HistoryFrame {
    std::uint32_t frameIndex = 0;
    std::uint32_t frameCount = 0;
    std::uint32_t t0Unix = 0;
    Bytes samples;
    std::uint32_t present = 0;
    std::uint32_t intervalS = 0;
    std::optional<bool> timeSynced;
    std::optional<std::uint32_t> nextOrd;
    std::optional<bool> hasMore;
    Bytes channels;
    Bytes w1Types;
    friend bool operator==(const HistoryFrame&, const HistoryFrame&) = default;
};

// Decoded with a cast from the 32-bit wire varint: a smaller base type would truncate unknown
// codes (deviceErrorCodeName() shows "UNKNOWN_<n>").
enum class DeviceErrorCode : std::uint32_t { // NOLINT(performance-enum-size): wire value, above
    Unknown = 0,
    BadRequest = 1,
    OutOfRange = 2,
    NotReady = 3,
    HistoryUnavailable = 4,
    UnsupportedField = 5,
    PersistFailed = 6,
    NotSupported = 7,
    NotWritable = 8,
    BudgetTooSmall = 9,
};
// "NOT_READY", ... ("UNKNOWN_<n>" for values outside the enum).
[[nodiscard]] std::string deviceErrorCodeName(DeviceErrorCode code);

struct DeviceError {
    DeviceErrorCode code = DeviceErrorCode::Unknown;
    std::uint32_t faultField = 0; // group * 100 + tag
    std::string detail;
    friend bool operator==(const DeviceError&, const DeviceError&) = default;
};

struct W1ScanResult {
    std::vector<Bytes> roms;
    friend bool operator==(const W1ScanResult&, const W1ScanResult&) = default;
};

struct SensorReading {
    std::uint32_t slot = 0;
    std::uint32_t type = 0;
    std::uint32_t valid = 0;
    std::vector<std::int32_t> values;
    friend bool operator==(const SensorReading&, const SensorReading&) = default;
};

// A scalar of Telemetry / RadioState: field number, name, signed (sint32) or not.
struct ScalarField {
    std::uint32_t number = 0;
    std::string_view name;
    bool isSigned = false;
};
[[nodiscard]] std::span<const ScalarField> telemetryFields() noexcept;
[[nodiscard]] std::span<const ScalarField> radioStateFields() noexcept;

struct Telemetry {
    std::map<std::uint32_t, std::int64_t> scalars; // by field number (telemetryFields)
    std::vector<SensorReading> w1Sensors;
    std::uint32_t pageIndex = 0;
    std::uint32_t pageCount = 0;
    friend bool operator==(const Telemetry&, const Telemetry&) = default;
};

struct RadioState {
    std::map<std::uint32_t, std::int64_t> fields; // by field number (radioStateFields)
    void merge(const RadioState& page);
    friend bool operator==(const RadioState&, const RadioState&) = default;
};

using ResponseBody = std::variant<std::monostate, Ack, Info, ConfigDump, HistoryFrame, DeviceError,
                                  W1ScanResult, Telemetry, ClaimInfo, BasicInfo, RadioState>;

struct Response {
    std::uint32_t seq = 0;
    ResponseBody body;
    std::uint32_t pageIndex = 0; // FW #425 envelope; 0 / 0 = one page
    std::uint32_t pageCount = 0;
    friend bool operator==(const Response&, const Response&) = default;
};

[[nodiscard]] Bytes encode(const Response& response);
// Errors: internal.unexpected (malformed).
[[nodiscard]] Result<Response> decodeResponse(std::span<const std::byte> data);

// Paging (Manager response_paging.dart, docs/mailbox.md §6.3): Response.page_count, else
// ConfigDump.page_count, else 1; the index from the same place.
[[nodiscard]] std::uint32_t responsePageCount(const Response& response) noexcept;
[[nodiscard]] std::uint32_t responsePageIndex(const Response& response) noexcept;

// The Response body that answers `command` besides ack / error (Manager responseAnswersCommand,
// firmware app_config.yml `response:`): nullopt when only ack / error answer it.
[[nodiscard]] bool responseAnswersCommand(const ResponseBody& response, const CommandBody& command);

// ---- the field numbers this codec uses, for the schema check test (ADR-0343) -------------------
struct CodecField {
    std::string_view message; // "Command", "Command.SetParam", "Response.Info", ...
    std::string_view field;   // proto field name
    std::uint32_t number;
};
[[nodiscard]] std::span<const CodecField> codecFields() noexcept;

} // namespace hwio::sticker::proto
