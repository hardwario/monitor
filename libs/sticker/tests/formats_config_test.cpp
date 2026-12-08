// formats/ config files (plan 0041 step 8, ADR-0350): the proto3 JSON name mapping, the config
// export / import (Manager config_export_test.dart, config_csv_test.dart), the firmware v2.0.0
// migration (config_v2_migration_test.dart) and the sample files in tests/data/sticker.

#include "hwio/core/error.h"
#include "hwio/sticker/config_schema.h"
#include "hwio/sticker/formats/config_file.h"
#include "hwio/sticker/formats/config_json.h"
#include "hwio/sticker/formats/config_migration.h"
#include "hwio/sticker/formats/csv.h"
#include "hwio/sticker/formats/history.h"
#include "hwio/sticker/proto/messages.h"
#include "hwio/sticker/proto/wire.h"
#include "test_util.h"

#include <QByteArray>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <initializer_list>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <variant>
#include <vector>

namespace hwio::sticker::formats {
namespace {

using proto::Bytes;
using proto::ConfigGroup;
using proto::ConfigValues;
using test::hex;

const std::filesystem::path dataDir{HWIO_STICKER_TEST_DATA_DIR};

Bytes filled(std::size_t n, std::uint8_t value) { return Bytes(n, std::byte{value}); }

const Setting& setting(std::string_view key) {
    const Setting* s = findSetting(key);
    EXPECT_NE(s, nullptr) << key;
    return *s;
}

// The configuration of the Manager's config_export_test.dart.
ConfigValues managerConfig() {
    ConfigValues c;
    c.set(ConfigGroup::Lorawan, 1, std::uint32_t{1}); // region US915
    c.set(ConfigGroup::Lorawan, 2, std::uint32_t{2}); // sub_band
    c.set(ConfigGroup::Lorawan, 6, hex("0102030405060708"));
    c.set(ConfigGroup::Lorawan, 8, filled(16, 0xAA)); // nwkkey
    c.set(ConfigGroup::Lorawan, 9, filled(16, 0xBB)); // appkey
    c.set(ConfigGroup::Lorawan, 11, filled(16, 0xCC));
    c.set(ConfigGroup::Lorawan, 12, filled(16, 0xDD));
    c.set(ConfigGroup::Application, 2, std::uint32_t{30});
    c.set(ConfigGroup::Application, 3, std::uint32_t{900});
    c.set(ConfigGroup::Sensors, 8, true); // cap_w1_sensors
    return c;
}

DeviceConfig managerDevice() {
    return DeviceConfig{.serial = 12345,
                        .name = std::nullopt,
                        .firmware = "1.4.0",
                        .build = "custom",
                        .configVersion = 4,
                        .config = managerConfig()};
}

QJsonValue parse(const std::string& text) {
    const QJsonDocument d = QJsonDocument::fromJson(QByteArray::fromStdString(text));
    return d.isArray() ? QJsonValue(d.array()) : QJsonValue(d.object());
}

std::vector<std::vector<std::string>> rowsOf(const std::string& csv) {
    std::vector<std::vector<std::string>> out;
    for (auto& r : *decodeCsv(csv, 100)) {
        out.push_back(r.fields);
    }
    return out;
}

std::ptrdiff_t indexOf(const std::vector<std::string>& header, std::string_view name) {
    const auto it = std::ranges::find(header, name);
    return it == header.end() ? -1 : it - header.begin();
}

// ---- name mapping ----------------------------------------------------------------------------

TEST(ConfigJsonNames, ManagerJsonNamesMapToSettings) {
    const std::vector<std::tuple<ConfigGroup, std::string_view, std::string_view>> table{
        {ConfigGroup::Lorawan, "region", "lorawan.lrw_region"},
        {ConfigGroup::Lorawan, "subBand", "lorawan.lrw_sub_band"},
        {ConfigGroup::Lorawan, "sub_band", "lorawan.lrw_sub_band"},
        {ConfigGroup::Lorawan, "radioLinkCheckFailRejoin", "lorawan.radio_link_check_fail_rejoin"},
        {ConfigGroup::Lorawan, "appkey", "lorawan.radio_appkey"},
        {ConfigGroup::Application, "intervalReport", "application.interval_report"},
        {ConfigGroup::Application, "historyChannels", "application.history_channels"},
        {ConfigGroup::Sensors, "sensor1Rom", "sensors.sensor1_rom"},
        {ConfigGroup::Sensors, "capGpioInputA", "sensors.cap_gpio_input_a"},
        {ConfigGroup::Alarms, "alarm0", "alarms.alarm_0"},
        {ConfigGroup::Alarms, "alarm_15", "alarms.alarm_15"},
        {ConfigGroup::P2p, "spreadingFactor", "p2p.p2p_spreading_factor"},
    };
    for (const auto& [group, json, key] : table) {
        const Setting* s = findSettingByJsonName(group, json);
        ASSERT_NE(s, nullptr) << json;
        EXPECT_EQ(settingKey(*s), key) << json;
    }
    EXPECT_EQ(settingJsonName(setting("lorawan.lrw_sub_band")), "subBand");
    EXPECT_EQ(settingJsonName(setting("alarms.alarm_10")), "alarm10");
    EXPECT_EQ(findSettingByJsonName(ConfigGroup::Lorawan, "intervalReport"), nullptr);
    // Every on-wire setting has a unique JSON name in its group.
    for (const ConfigGroup group : {ConfigGroup::Lorawan, ConfigGroup::Application,
                                    ConfigGroup::Sensors, ConfigGroup::Alarms, ConfigGroup::P2p}) {
        for (const Setting* s : groupSettings(group)) {
            EXPECT_EQ(findSettingByJsonName(group, settingJsonName(*s)), s) << s->name;
        }
    }
}

TEST(ConfigJsonNames, CodecRoundTripsEveryType) {
    ConfigValues c = managerConfig();
    c.set(ConfigGroup::Lorawan, 4, false);
    c.set(ConfigGroup::Lorawan, 5, std::uint32_t{0}); // OTAA, explicit presence
    std::vector<ConfigNote> notes;
    auto back = configFromProto3Json(configToProto3Json(c, {.withoutSecrets = false}), notes);
    ASSERT_TRUE(back) << back.error().message;
    EXPECT_EQ(*back, c);
    EXPECT_TRUE(notes.empty());
    auto binary = decodeAppConfig(encodeAppConfig(c), notes);
    ASSERT_TRUE(binary);
    EXPECT_EQ(*binary, c);
}

TEST(ConfigJsonNames, InvalidValuesAreErrorsUnknownFieldsNotes) {
    std::vector<ConfigNote> notes;
    QJsonObject lorawan{{"subBand", 99}};
    auto bad = configFromProto3Json(QJsonObject{{"lorawan", lorawan}}, notes);
    ASSERT_FALSE(bad);
    EXPECT_EQ(bad.error().code, ErrorCode::UsageInvalidArgument);
    EXPECT_NE(bad.error().message.find("lorawan.lrw_sub_band"), std::string::npos);

    auto ok = configFromProto3Json(
        QJsonObject{{"lorawan", QJsonObject{{"region", "AS923"}, {"foo", 1}}}, {"secretKey", "x"}},
        notes);
    ASSERT_TRUE(ok);
    EXPECT_EQ(std::get<std::uint32_t>(*ok->find(ConfigGroup::Lorawan, 1)), 3U);
    EXPECT_EQ(notes, (std::vector<ConfigNote>{
                         {.kind = ConfigNoteKind::UnknownFieldIgnored, .field = "lorawan.foo"},
                         {.kind = ConfigNoteKind::UnknownFieldIgnored, .field = "secretKey"},
                     }));
}

// ---- export JSON (config_export_test.dart) ----------------------------------------------------

TEST(ConfigExportJson, NeverExportsSecrets) {
    const std::vector<DeviceConfig> devices{managerDevice()};
    const QJsonObject root =
        parse(buildConfigExportJson(devices, "2026-07-01T10:00:00.000Z")).toObject();
    EXPECT_EQ(root.value("format").toString(), "com.hardwario.sticker.config-export");
    EXPECT_EQ(root.value("schema").toInt(), 1);
    const QJsonObject device = root.value("devices").toArray().at(0).toObject();
    EXPECT_EQ(device.value("serial").toInt(), 12345);
    EXPECT_EQ(device.value("firmware").toString(), "1.4.0");
    const QJsonObject config = device.value("config").toObject();
    EXPECT_FALSE(config.contains("secretKey"));
    const QJsonObject lorawan = config.value("lorawan").toObject();
    for (const char* key : {"nwkkey", "appkey", "nwkskey", "appskey"}) {
        EXPECT_FALSE(lorawan.contains(key)) << key;
    }
    EXPECT_TRUE(lorawan.contains("deveui"));
    EXPECT_EQ(lorawan.value("region").toString(), "US915");
    EXPECT_EQ(config.value("application").toObject().value("intervalSample").toInt(), 30);
}

TEST(ConfigExportJson, LorawanOnlyUsesFlatKeysShape) {
    const std::vector<DeviceConfig> devices{managerDevice()};
    const QJsonObject json =
        parse(buildConfigExportJson(devices, "x", {ExportSection::Lorawan})).toObject();
    EXPECT_EQ(json.value("SN").toInt(), 12345);
    EXPECT_EQ(json.value("DevEUI").toString(), "0102030405060708");
    EXPECT_FALSE(json.contains("devices"));
    EXPECT_FALSE(json.contains("format"));
    EXPECT_EQ(json.value("AppKey").toString().toStdString(), std::string(32, 'B'));
    EXPECT_EQ(json.value("NwkKey").toString().toStdString(), std::string(32, 'A'));
}

TEST(ConfigExportJson, LorawanOnlyOfSeveralDevicesIsArray) {
    DeviceConfig second = managerDevice();
    second.serial = 999;
    const std::vector<DeviceConfig> devices{managerDevice(), second};
    const QJsonArray list =
        parse(buildConfigExportJson(devices, "x", {ExportSection::Lorawan})).toArray();
    ASSERT_EQ(list.size(), 2);
    EXPECT_EQ(list.at(0).toObject().value("SN").toInt(), 12345);
    EXPECT_EQ(list.at(1).toObject().value("SN").toInt(), 999);
}

TEST(ConfigExportJson, NonSecretExportRoundTrips) {
    const std::vector<DeviceConfig> devices{managerDevice()};
    auto file = parseConfigJson(buildConfigExportJson(devices, "2026-07-01T10:00:00.000Z"));
    ASSERT_TRUE(file) << file.error().message;
    ASSERT_EQ(file->devices.size(), 1U);
    const ConfigValues& c = file->devices[0].config;
    EXPECT_EQ(file->devices[0].serial, 12345U);
    EXPECT_EQ(std::get<std::uint32_t>(*c.find(ConfigGroup::Lorawan, 1)), 1U);
    EXPECT_EQ(std::get<std::uint32_t>(*c.find(ConfigGroup::Lorawan, 2)), 2U);
    EXPECT_EQ(std::get<std::uint32_t>(*c.find(ConfigGroup::Application, 2)), 30U);
    EXPECT_EQ(std::get<std::uint32_t>(*c.find(ConfigGroup::Application, 3)), 900U);
    EXPECT_TRUE(std::get<bool>(*c.find(ConfigGroup::Sensors, 8)));
    EXPECT_EQ(c.find(ConfigGroup::Lorawan, 9), nullptr);
}

TEST(ConfigExportJson, WritesManagerKeyOrderWithTwoSpaceIndent) {
    const std::vector<DeviceConfig> devices{managerDevice()};
    const std::string text = buildConfigExportJson(devices, "t");
    EXPECT_TRUE(text.starts_with("{\n  \"format\": \"com.hardwario.sticker.config-export\",\n  "
                                 "\"schema\": 1,\n  \"exported_at\": \"t\",\n  \"devices\": [\n"))
        << text;
    EXPECT_LT(text.find("\"lorawan\""), text.find("\"application\""));
    EXPECT_LT(text.find("\"region\""), text.find("\"subBand\""));
}

TEST(ConfigExportJson, FilenameUsesSerialOrCount) {
    using namespace std::chrono;
    const std::vector<DeviceConfig> one{managerDevice()};
    const auto t1 = sys_days{year{2026} / 7 / 1} + hours{9} + minutes{5};
    EXPECT_EQ(configExportFilename(one, t1), "sticker-12345-20260701-0905.json");
    const std::vector<DeviceConfig> two{managerDevice(), managerDevice()};
    const auto t2 = sys_days{year{2026} / 12 / 31} + hours{23} + minutes{59};
    EXPECT_EQ(configExportFilename(two, t2), "stickers-2-20261231-2359.json");
}

// ---- export CSV (config_csv_test.dart) --------------------------------------------------------

DeviceConfig dev(std::uint32_t serial, std::optional<std::string> name = {},
                 ConfigValues config = {}) {
    return DeviceConfig{.serial = serial,
                        .name = std::move(name),
                        .firmware = std::nullopt,
                        .build = std::nullopt,
                        .configVersion = std::nullopt,
                        .config = std::move(config)};
}

TEST(ConfigExportCsv, IdentityColumnsPlusSelectedSectionTypedValues) {
    ConfigValues c;
    c.set(ConfigGroup::Lorawan, 1, std::uint32_t{1});
    c.set(ConfigGroup::Lorawan, 4, true);
    c.set(ConfigGroup::Lorawan, 6, hex("0080e11500123456"));
    const std::vector<DeviceConfig> devices{dev(111, "A", c)};
    const auto rows = rowsOf(buildConfigExportCsv(devices, {ExportSection::Lorawan}));
    const auto& header = rows[0];
    EXPECT_EQ(std::vector<std::string>(header.begin(), header.begin() + 5),
              (std::vector<std::string>{"serial", "name", "firmware", "build", "config_version"}));
    EXPECT_GE(indexOf(header, "lorawan.region"), 0);
    EXPECT_LT(indexOf(header, "lorawan.appkey"), 0);
    const auto& row = rows[1];
    EXPECT_EQ(row[0], "111");
    EXPECT_EQ(row[1], "A");
    EXPECT_EQ(row[indexOf(header, "lorawan.region")], "US915");
    EXPECT_EQ(row[indexOf(header, "lorawan.adr")], "true");
    EXPECT_EQ(row[indexOf(header, "lorawan.deveui")], "0080E11500123456");
}

TEST(ConfigExportCsv, NeverEmitsKeyColumns) {
    ConfigValues c;
    c.set(ConfigGroup::Lorawan, 9, filled(16, 0xAB));
    const std::vector<DeviceConfig> devices{dev(7, {}, c)};
    const auto header = rowsOf(buildConfigExportCsv(devices, {ExportSection::Lorawan}))[0];
    for (const char* name :
         {"secret_key", "lorawan.appkey", "lorawan.nwkkey", "lorawan.nwkskey", "lorawan.appskey"}) {
        EXPECT_LT(indexOf(header, name), 0) << name;
    }
    EXPECT_GE(indexOf(header, "lorawan.deveui"), 0);
}

TEST(ConfigExportCsv, OnlyChosenSectionsContributeColumns) {
    const std::vector<DeviceConfig> devices{dev(1)};
    const auto header = rowsOf(buildConfigExportCsv(devices, {ExportSection::Application}))[0];
    const auto starts = [&](std::string_view p) {
        return std::ranges::any_of(header, [&](const std::string& h) { return h.starts_with(p); });
    };
    EXPECT_TRUE(starts("application."));
    EXPECT_FALSE(starts("lorawan."));
    EXPECT_FALSE(starts("sensors."));
    EXPECT_LT(indexOf(header, "alarms"), 0);
}

TEST(ConfigExportCsv, AlarmsRideInOneJsonColumn) {
    ConfigValues c;
    c.set(ConfigGroup::Alarms, 1, std::uint32_t{5});
    const std::vector<DeviceConfig> devices{dev(1, {}, c)};
    const auto rows = rowsOf(buildConfigExportCsv(devices, {ExportSection::Alarms}));
    const auto col = indexOf(rows[0], "alarms");
    ASSERT_GE(col, 0);
    EXPECT_TRUE(rows[1][col].starts_with("{"));
}

TEST(ConfigExportCsv, RectangularUnreportedFieldBlank) {
    ConfigValues c;
    c.set(ConfigGroup::Lorawan, 2, std::uint32_t{3});
    const std::vector<DeviceConfig> devices{dev(1, {}, c), dev(2)};
    const auto rows = rowsOf(buildConfigExportCsv(devices, {ExportSection::Lorawan}));
    const auto col = indexOf(rows[0], "lorawan.subBand");
    EXPECT_EQ(rows[1][col], "3");
    EXPECT_EQ(rows[2][col], "");
    for (const auto& r : rows) {
        EXPECT_EQ(r.size(), rows[0].size());
    }
}

TEST(ConfigExportCsv, ExportImportRoundTrip) {
    ConfigValues c = managerConfig();
    c.set(ConfigGroup::Alarms, 3, filled(18, 1));
    c.set(ConfigGroup::Alarms, 20, std::uint32_t{2});
    const std::vector<DeviceConfig> devices{dev(1, "One", c), dev(2)};
    auto file = parseConfigCsv(buildConfigExportCsv(devices, allExportSections()));
    // Device 2 has no settings at all.
    ASSERT_FALSE(file);
    const std::vector<DeviceConfig> one{dev(1, "One", c)};
    file = parseConfigCsv(buildConfigExportCsv(one, allExportSections()));
    ASSERT_TRUE(file) << file.error().message;
    ConfigValues expected = c;
    for (const std::uint32_t secret : {8U, 9U, 11U, 12U}) {
        expected.groups[ConfigGroup::Lorawan].erase(secret);
    }
    EXPECT_EQ(file->devices[0].config, expected);
    EXPECT_EQ(file->devices[0].name, "One");
    EXPECT_EQ(file->devices[0].serial, 1U);
}

// ---- ADR-0470: the export with the LoRaWAN keys, the hidden-key marker ----------------------

TEST(ConfigExportKeys, WithKeysRoundTripsInJsonAndCsv) {
    const std::vector<DeviceConfig> one{dev(1, "One", managerConfig())};
    auto json = parseConfigJson(
        buildConfigExportJson(one, "2026-12-07T10:00:00Z", allExportSections(), ExportKeys::With));
    ASSERT_TRUE(json) << json.error().message;
    EXPECT_EQ(json->devices[0].config, managerConfig());
    const std::string csvText = buildConfigExportCsv(one, allExportSections(), ExportKeys::With);
    EXPECT_NE(csvText.find("AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA"), std::string::npos);
    auto csv = parseConfigCsv(csvText);
    ASSERT_TRUE(csv) << csv.error().message;
    EXPECT_EQ(csv->devices[0].config, managerConfig());
}

TEST(ConfigExportKeys, HiddenKeyMarkerIsShownAndNeverAKey) {
    const Setting& nwkKey = setting("lorawan.lrw_nwkkey");
    const proto::FieldValue key = filled(16, 0xAA);
    EXPECT_EQ(shownSettingValue(nwkKey, key, false), hiddenKeyMarker);
    EXPECT_EQ(shownSettingValue(nwkKey, key, true), std::string(32, 'a'));
    EXPECT_EQ(shownSettingValue(setting("application.interval_report"), std::uint32_t{900}, false),
              "900");
    // Refused as a key value: KEY=VALUE, proto3 JSON and the CSV.
    const auto hidden = [](const auto& result) {
        return !result && result.error().message.find("hidden LoRaWAN key") != std::string::npos;
    };
    EXPECT_TRUE(hidden(parseSettingValue(nwkKey, " <redacted> ")));
    std::vector<ConfigNote> notes;
    EXPECT_TRUE(hidden(configFromProto3Json(
        QJsonObject{{"lorawan", QJsonObject{{"appkey", "<redacted>"}}}}, notes)));
    EXPECT_TRUE(hidden(parseConfigCsv("serial,lorawan.nwkskey\r\n1,<redacted>\r\n")));
    // Only a key: the marker is no special value of another setting.
    EXPECT_TRUE(refuseHiddenKey(setting("lorawan.radio_deveui"), hiddenKeyMarker));
}

// ---- sample files ----------------------------------------------------------------------------

TEST(ConfigFiles, ReadsManagerExportEnvelope) {
    auto file = readConfigFile(dataDir / "config-export.json");
    ASSERT_TRUE(file) << file.error().message;
    EXPECT_TRUE(file->batch);
    ASSERT_EQ(file->devices.size(), 2U);
    const ImportedConfig& d = file->devices[0];
    EXPECT_EQ(d.serial, 12345U);
    EXPECT_EQ(d.name, "Kitchen");
    EXPECT_TRUE(d.notes.empty());
    EXPECT_EQ(std::get<std::uint32_t>(*d.config.find(ConfigGroup::Lorawan, 1)), 1U);
    EXPECT_EQ(std::get<Bytes>(*d.config.find(ConfigGroup::Lorawan, 6)), hex("0080e11500123456"));
    Bytes channels = filled(24, 0xFF);
    channels[0] = std::byte{0};
    channels[1] = std::byte{1};
    EXPECT_EQ(std::get<Bytes>(*d.config.find(ConfigGroup::Application, 9)), channels);
    EXPECT_EQ(std::get<std::uint32_t>(*d.config.find(ConfigGroup::Sensors, 28)), 3U); // PULSE
    EXPECT_EQ(std::get<std::uint32_t>(*d.config.find(ConfigGroup::Alarms, 20)), 2U);  // SLOW
    EXPECT_EQ(std::get<std::uint32_t>(*file->devices[1].config.find(ConfigGroup::Application, 3)),
              600U);
}

TEST(ConfigFiles, ReadsManagerConfigCsv) {
    auto file = readConfigFile(dataDir / "config-export.csv");
    ASSERT_TRUE(file) << file.error().message;
    ASSERT_EQ(file->devices.size(), 2U);
    const ConfigValues& c = file->devices[0].config;
    EXPECT_EQ(std::get<std::uint32_t>(*c.find(ConfigGroup::Lorawan, 1)), 1U);
    EXPECT_EQ(std::get<Bytes>(*c.find(ConfigGroup::Lorawan, 6)), hex("0080e11500123456"));
    EXPECT_TRUE(std::get<bool>(*c.find(ConfigGroup::Sensors, 8)));
    EXPECT_EQ(std::get<std::uint32_t>(*c.find(ConfigGroup::Alarms, 1)), 5U);
    EXPECT_EQ(std::get<std::uint32_t>(*c.find(ConfigGroup::Alarms, 20)), 4U); // FAST
    EXPECT_EQ(file->devices[1].serial, 222U);
    EXPECT_EQ(file->devices[1].config.fieldCount(), 1U);
}

TEST(ConfigFiles, MigratesOldManagerConfigWithNotes) {
    auto file = readConfigFile(dataDir / "config-v1.json");
    ASSERT_TRUE(file) << file.error().message;
    ASSERT_EQ(file->devices.size(), 1U);
    const ImportedConfig& d = file->devices[0];
    const ConfigValues& c = d.config;
    EXPECT_EQ(std::get<std::uint32_t>(*c.find(ConfigGroup::Lorawan, 15)), 1U); // radio_mode
    EXPECT_EQ(std::get<std::uint32_t>(*c.find(ConfigGroup::Lorawan, 13)), 3U);
    EXPECT_EQ(std::get<std::uint32_t>(*c.find(ConfigGroup::Sensors, 27)), 2U); // PIR
    EXPECT_EQ(std::get<std::uint32_t>(*c.find(ConfigGroup::Sensors, 28)), 1U); // DIGITAL
    EXPECT_EQ(std::get<std::uint32_t>(*c.find(ConfigGroup::Sensors, 29)), 0U); // DISABLED
    EXPECT_EQ(std::get<Bytes>(*c.find(ConfigGroup::Application, 9)),
              historyChannelsFromV1Mask(3).channels);
    EXPECT_EQ(c.find(ConfigGroup::Alarms, 3), nullptr);
    EXPECT_EQ(std::get<std::uint32_t>(*c.find(ConfigGroup::Alarms, 1)), 2400U);
    std::set<ConfigNoteKind> kinds;
    for (const ConfigNote& n : d.notes) {
        kinds.insert(n.kind);
        EXPECT_FALSE(configNoteText(n).empty());
    }
    EXPECT_EQ(kinds,
              (std::set<ConfigNoteKind>{
                  ConfigNoteKind::GpioConverted, ConfigNoteKind::GpioBuzzerDroppedForPir,
                  ConfigNoteKind::GpioInputsInactive, ConfigNoteKind::HistorySensorsConverted,
                  ConfigNoteKind::AlarmRulesDropped, ConfigNoteKind::UnknownFieldIgnored}));
}

TEST(ConfigFiles, RefusesLogsSavedListsAndNonJson) {
    EXPECT_FALSE(parseConfigJson(R"({"serial": 1, "entries": []})"));
    EXPECT_FALSE(parseConfigJson(R"([{"serial": 1, "name": "x"}])"));
    EXPECT_FALSE(parseConfigJson("[]"));
    EXPECT_FALSE(parseConfigJson("not json"));
    EXPECT_FALSE(parseConfigJson(R"({"SN": 1})"));
    EXPECT_EQ(readConfigFile(dataDir / "missing.json").error().code, ErrorCode::IoFileNotFound);
    auto single = parseConfigJson(R"({"serial": 5, "config": {"p2p": {"frequency": 868100000}}})");
    ASSERT_TRUE(single) << single.error().message;
    EXPECT_FALSE(single->batch);
    EXPECT_EQ(single->devices[0].serial, 5U);
}

// ---- migration (config_v2_migration_test.dart) ------------------------------------------------

Bytes varintField(std::uint32_t tag, std::uint64_t value) {
    proto::Writer w;
    w.varint(tag, value);
    return w.take();
}
Bytes lenField(std::uint32_t tag, const Bytes& bytes) {
    proto::Writer w;
    w.bytes(tag, bytes);
    return w.take();
}
Bytes cat(std::initializer_list<Bytes> parts) {
    Bytes out;
    for (const Bytes& p : parts) {
        out.insert(out.end(), p.begin(), p.end());
    }
    return out;
}
Bytes payload(std::optional<Bytes> application, std::optional<Bytes> sensors,
              std::optional<Bytes> alarms) {
    Bytes out;
    if (application) {
        out = cat({out, lenField(6, *application)});
    }
    if (sensors) {
        out = cat({out, lenField(7, *sensors)});
    }
    if (alarms) {
        out = cat({out, lenField(8, *alarms)});
    }
    return out;
}
// tag -> varint value or bytes of one sub-message of a payload.
std::map<std::uint32_t, std::variant<std::uint64_t, Bytes>> sub(const Bytes& p, std::uint32_t tag) {
    std::map<std::uint32_t, std::variant<std::uint64_t, Bytes>> out;
    proto::Reader root(p);
    while (auto f = root.next()) {
        if (!*f) {
            break;
        }
        if ((*f)->number != tag) {
            continue;
        }
        proto::Reader inner((*f)->bytes);
        while (auto g = inner.next()) {
            if (!*g) {
                break;
            }
            if ((*g)->type == proto::WireType::Varint) {
                out[(*g)->number] = (*g)->varint;
            } else {
                out[(*g)->number] = (*g)->copy();
            }
        }
    }
    return out;
}
using SubMap = std::map<std::uint32_t, std::variant<std::uint64_t, Bytes>>;

TEST(ConfigMigration, GpioCapabilityMappingBinary) {
    using K = ConfigNoteKind;
    struct Case {
        std::array<bool, 4> old; // input_a, input_b, pir, buzzer
        std::uint64_t mode, a, b;
        std::set<K> notes;
    };
    const std::vector<Case> cases{
        {{false, false, false, false}, 0, 0, 0, {}},
        {{true, false, false, false}, 1, 1, 0, {}},
        {{false, true, false, false}, 1, 0, 1, {}},
        {{true, true, false, false}, 1, 1, 1, {}},
        {{false, false, true, false}, 2, 0, 0, {}},
        {{false, false, false, true}, 3, 0, 0, {}},
        {{false, false, true, true}, 2, 0, 0, {K::GpioBuzzerDroppedForPir}},
        {{true, false, true, false}, 2, 1, 0, {K::GpioInputsInactive}},
        {{false, true, false, true}, 3, 0, 1, {K::GpioInputsInactive}},
        {{true, true, true, true}, 2, 1, 1, {K::GpioBuzzerDroppedForPir, K::GpioInputsInactive}},
    };
    for (const Case& c : cases) {
        std::vector<ConfigNote> notes;
        const Bytes out = migrateConfigPayload(
            payload(std::nullopt,
                    cat({varintField(1, 1), varintField(3, c.old[0] ? 1 : 0),
                         varintField(4, c.old[1] ? 1 : 0), varintField(7, c.old[2] ? 1 : 0),
                         varintField(19, c.old[3] ? 1 : 0)}),
                    std::nullopt),
            notes);
        EXPECT_EQ(sub(out, 7), (SubMap{{1, 1U}, {27, c.mode}, {28, c.a}, {29, c.b}}));
        std::set<K> kinds;
        for (const auto& n : notes) {
            kinds.insert(n.kind);
        }
        std::set<K> expected = c.notes;
        expected.insert(K::GpioConverted);
        EXPECT_EQ(kinds, expected);
    }
}

TEST(ConfigMigration, GpioPartialAndCurrentRecords) {
    std::vector<ConfigNote> notes;
    EXPECT_TRUE(migrateConfigPayload(payload(std::nullopt, varintField(19, 0), std::nullopt), notes)
                    .empty());
    EXPECT_NE(
        std::ranges::find(notes, ConfigNote{.kind = ConfigNoteKind::GpioOwnerUnknown, .field = {}}),
        notes.end());
    EXPECT_EQ(
        sub(migrateConfigPayload(payload(std::nullopt, varintField(3, 1), std::nullopt), notes), 7),
        (SubMap{{27, 1U}, {28, 1U}}));
    EXPECT_EQ(
        sub(migrateConfigPayload(
                payload(std::nullopt, cat({varintField(7, 1), varintField(27, 3)}), std::nullopt),
                notes),
            7),
        (SubMap{{27, 3U}}));
}

TEST(ConfigMigration, V2PayloadAndMalformedBytesUnchanged) {
    const Bytes v2 = payload(cat({varintField(4, 1), lenField(9, filled(24, 0xFF))}),
                             cat({varintField(27, 1), varintField(28, 3)}),
                             cat({lenField(3, filled(18, 1)), varintField(20, 2)}));
    std::vector<ConfigNote> notes;
    EXPECT_EQ(migrateConfigPayload(v2, notes), v2);
    EXPECT_TRUE(notes.empty());
    const Bytes junk{std::byte{0}};
    EXPECT_EQ(migrateConfigPayload(junk, notes), junk);
    EXPECT_TRUE(notes.empty());
}

TEST(ConfigMigration, RemovedV1BlobsBinary) {
    std::vector<ConfigNote> notes;
    Bytes channels = filled(24, 0xFF);
    channels[0] = std::byte{0};
    channels[1] = std::byte{1};
    EXPECT_EQ(historyChannelsFromV1Mask(3).channels, channels);
    EXPECT_EQ(sub(migrateConfigPayload(
                      payload(cat({varintField(2, 60), varintField(4, 1), varintField(5, 3)}),
                              std::nullopt, std::nullopt),
                      notes),
                  6),
              (SubMap{{2, 60U}, {4, 1U}, {9, channels}}));
    EXPECT_EQ(notes, (std::vector<ConfigNote>{
                         {.kind = ConfigNoteKind::HistorySensorsConverted, .field = {}}}));

    notes.clear();
    EXPECT_EQ(sub(migrateConfigPayload(
                      payload(varintField(5, 1U | (1U << 20U)), std::nullopt, std::nullopt), notes),
                  6),
              (SubMap{{9, historyChannelsFromV1Mask(1).channels}}));
    EXPECT_EQ(notes[0].kind, ConfigNoteKind::HistorySensorsPartlyConverted);

    notes.clear();
    EXPECT_EQ(
        sub(migrateConfigPayload(payload(varintField(5, 0), std::nullopt, std::nullopt), notes), 6),
        (SubMap{{9, filled(24, 0xFF)}}));

    notes.clear();
    Bytes kept = filled(24, 0xFF);
    kept[0] = std::byte{2};
    EXPECT_EQ(sub(migrateConfigPayload(payload(cat({varintField(5, 3), lenField(9, kept)}),
                                               std::nullopt, std::nullopt),
                                       notes),
                  6),
              (SubMap{{9, kept}}));
    EXPECT_TRUE(notes.empty());

    EXPECT_EQ(
        sub(migrateConfigPayload(payload(std::nullopt, std::nullopt,
                                         cat({varintField(1, 2400), lenField(3, filled(17, 1)),
                                              lenField(18, filled(17, 2)), varintField(20, 1)})),
                                 notes),
            8),
        (SubMap{{1, 2400U}, {20, 1U}}));
    EXPECT_EQ(notes,
              (std::vector<ConfigNote>{{.kind = ConfigNoteKind::AlarmRulesDropped, .field = {}}}));
    EXPECT_TRUE(
        migrateConfigPayload(payload(std::nullopt, std::nullopt, lenField(4, filled(17, 1))), notes)
            .empty());
}

TEST(ConfigMigration, Proto3JsonGpioCamelAndSnake) {
    for (const auto& keys :
         {std::array<const char*, 4>{"capInputA", "capInputB", "capPirDetector", "capBuzzer"},
          std::array<const char*, 4>{"cap_input_a", "cap_input_b", "cap_pir_detector",
                                     "cap_buzzer"}}) {
        std::vector<ConfigNote> notes;
        const QJsonObject m =
            migrateConfigJson(QJsonObject{{"sensors", QJsonObject{{keys[0], true},
                                                                  {keys[1], false},
                                                                  {keys[2], true},
                                                                  {keys[3], true},
                                                                  {"capHallLeft", true}}}},
                              notes);
        EXPECT_EQ(m, (QJsonObject{{"sensors", QJsonObject{{"capHallLeft", true},
                                                          {"capGpioMode", "PIR"},
                                                          {"capGpioInputA", "DIGITAL"},
                                                          {"capGpioInputB", "DISABLED"}}}}));
        EXPECT_EQ(notes.size(), 3U);
    }
}

TEST(ConfigMigration, Proto3JsonHistoryAlarmsRenames) {
    const QString v1Rule = QByteArray(17, 1).toBase64();
    const QString v2Rule = QByteArray(18, 1).toBase64();
    std::vector<ConfigNote> notes;
    const QJsonObject m = migrateConfigJson(
        QJsonObject{
            {"application", QJsonObject{{"historyEnable", true}, {"historySensors", 3}}},
            {"alarms", QJsonObject{{"alarm0", v1Rule}, {"alarm_1", v1Rule}, {"alarm2", v2Rule}}}},
        notes);
    const Bytes channels = historyChannelsFromV1Mask(3).channels;
    QByteArray raw;
    for (const std::byte b : channels) {
        raw.append(static_cast<char>(b));
    }
    EXPECT_EQ(
        m, (QJsonObject{{"application", QJsonObject{{"historyEnable", true},
                                                    {"historyChannels", QString(raw.toBase64())}}},
                        {"alarms", QJsonObject{{"alarm2", v2Rule}}}}));
    EXPECT_EQ(notes.size(), 2U);

    notes.clear();
    EXPECT_EQ(migrateConfigJson(QJsonObject{{"lorawan", QJsonObject{{"linkCheckInterval", 3},
                                                                    {"linkCheckFailRejoin", 4}}}},
                                notes),
              (QJsonObject{{"lorawan", QJsonObject{{"radioLinkCheckInterval", 3},
                                                   {"radioLinkCheckFailRejoin", 4}}}}));
    const QJsonObject v2{
        {"sensors", QJsonObject{{"capGpioMode", "INPUTS"}, {"capGpioInputA", "PULSE"}}},
        {"application",
         QJsonObject{{"historyChannels", QString(QByteArray("\x00\x01", 2).toBase64())}}}};
    EXPECT_EQ(migrateConfigJson(v2, notes), v2);
    EXPECT_TRUE(notes.empty());
}

TEST(ConfigMigration, NoteIdsAreTheManagerNames) {
    EXPECT_EQ(configNoteId(ConfigNoteKind::GpioConverted), "gpioConverted");
    EXPECT_EQ(configNoteId(ConfigNoteKind::HistorySensorsPartlyConverted),
              "historySensorsPartlyConverted");
    EXPECT_EQ(configNoteFromId("alarmRulesDropped"), ConfigNoteKind::AlarmRulesDropped);
    EXPECT_FALSE(configNoteFromId("nope"));
}

} // namespace
} // namespace hwio::sticker::formats
