// formats/ templates, history, LoRaWAN keys and saved-STICKER lists (plan 0041 step 8,
// ADR-0350): ports of the Manager's config_template_test.dart, template_share_codec_test.dart,
// config_template_store_test.dart, history_channels_test.dart, lrw_keys_export_test.dart and
// sticker_batch_transfer_test.dart, plus the sample files in tests/data/sticker.

#include "hwio/core/error.h"
#include "hwio/sticker/formats/config_json.h"
#include "hwio/sticker/formats/config_migration.h"
#include "hwio/sticker/formats/csv.h"
#include "hwio/sticker/formats/history.h"
#include "hwio/sticker/formats/lrw_keys.h"
#include "hwio/sticker/formats/saved_stickers.h"
#include "hwio/sticker/formats/template.h"
#include "hwio/sticker/key_store.h"
#include "hwio/sticker/proto/messages.h"
#include "hwio/sticker/proto/wire.h"
#include "test_util.h"

#include <QByteArray>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>

#include <gtest/gtest.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <ios>
#include <iterator>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace hwio::sticker::formats {
namespace {

using proto::Bytes;
using proto::ConfigGroup;
using proto::ConfigValues;
using test::hex;
using test::toHex;

const std::filesystem::path dataDir{HWIO_STICKER_TEST_DATA_DIR};

std::string readText(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

// A device config with every section populated (config_template_test.dart).
ConfigValues fullConfig() {
    ConfigValues c;
    c.set(ConfigGroup::Lorawan, 1, std::uint32_t{1}); // US915
    c.set(ConfigGroup::Lorawan, 2, std::uint32_t{2});
    c.set(ConfigGroup::Lorawan, 3, std::uint32_t{1}); // PRIVATE
    c.set(ConfigGroup::Lorawan, 5, std::uint32_t{1}); // ABP
    c.set(ConfigGroup::Lorawan, 6, hex("0102030405060708"));
    c.set(ConfigGroup::Lorawan, 9, Bytes(16, std::byte{0xBB}));
    c.set(ConfigGroup::Application, 1, true); // calibration: not a template field
    c.set(ConfigGroup::Application, 2, std::uint32_t{30});
    c.set(ConfigGroup::Application, 3, std::uint32_t{900});
    c.set(ConfigGroup::Application, 4, true);
    c.set(ConfigGroup::Sensors, 6, true);
    c.set(ConfigGroup::Sensors, 8, true);
    c.set(ConfigGroup::Sensors, 11, hex("2800000000000001")); // sensor1_rom: per device
    c.set(ConfigGroup::Sensors, 15, true);
    c.set(ConfigGroup::Alarms, 1, std::uint32_t{5});
    return c;
}

ConfigTemplate fieldKit() {
    ConfigValues c;
    c.set(ConfigGroup::Application, 2, std::uint32_t{30});
    c.set(ConfigGroup::Application, 3, std::uint32_t{900});
    c.set(ConfigGroup::Sensors, 8, true);
    return ConfigTemplate{
        .name = "Field kit",
        .config = curateTemplate(c, {TemplateSection::Interval, TemplateSection::Sensors}),
        .createdAtIso = "2026-06-26T00:00:00Z",
        .sourceSerial = 42,
        .migrationNotes = {}};
}

// ---- templates (config_template_test.dart) ----------------------------------------------------

TEST(Template, CapturesOnlySelectedSectionsAndAllowedFields) {
    const ConfigValues t = curateTemplate(fullConfig(), allTemplateSections());
    EXPECT_EQ(std::get<std::uint32_t>(*t.find(ConfigGroup::Lorawan, 1)), 1U);
    EXPECT_EQ(std::get<std::uint32_t>(*t.find(ConfigGroup::Lorawan, 2)), 2U);
    EXPECT_EQ(std::get<std::uint32_t>(*t.find(ConfigGroup::Lorawan, 3)), 1U);
    EXPECT_EQ(std::get<std::uint32_t>(*t.find(ConfigGroup::Lorawan, 5)), 1U);
    EXPECT_EQ(t.find(ConfigGroup::Lorawan, 6), nullptr);
    EXPECT_EQ(t.find(ConfigGroup::Lorawan, 9), nullptr);
    EXPECT_TRUE(std::get<bool>(*t.find(ConfigGroup::Sensors, 8)));
    EXPECT_TRUE(std::get<bool>(*t.find(ConfigGroup::Sensors, 15)));
    EXPECT_EQ(t.find(ConfigGroup::Sensors, 11), nullptr);
    EXPECT_EQ(std::get<std::uint32_t>(*t.find(ConfigGroup::Application, 2)), 30U);
    EXPECT_EQ(t.find(ConfigGroup::Application, 1), nullptr);
    EXPECT_EQ(std::get<std::uint32_t>(*t.find(ConfigGroup::Alarms, 1)), 5U);
}

TEST(Template, OmitsUnselectedSections) {
    const ConfigValues t = curateTemplate(fullConfig(), {TemplateSection::Sensors});
    EXPECT_TRUE(t.groups.contains(ConfigGroup::Sensors));
    EXPECT_FALSE(t.groups.contains(ConfigGroup::Lorawan));
    EXPECT_FALSE(t.groups.contains(ConfigGroup::Alarms));
}

TEST(Template, EnumDefaultsSurvive) {
    ConfigValues c;
    c.set(ConfigGroup::Lorawan, 1, std::uint32_t{0});
    c.set(ConfigGroup::Lorawan, 5, std::uint32_t{0});
    ConfigTemplate t{.name = "n",
                     .config = curateTemplate(c, {TemplateSection::LorawanBasics}),
                     .createdAtIso = "x",
                     .sourceSerial = {},
                     .migrationNotes = {}};
    auto back = templateFromJson(templateToJson(t));
    ASSERT_TRUE(back);
    EXPECT_EQ(back->config, t.config);
    EXPECT_EQ(back->config.fieldCount(), 2U);
}

TEST(Template, SectionWithoutFieldsIsOmittedAndIntervalHistoryMerge) {
    ConfigValues c;
    c.set(ConfigGroup::Application, 1, true);
    EXPECT_TRUE(curateTemplate(c, {TemplateSection::Interval}).empty());
    c.set(ConfigGroup::Application, 2, std::uint32_t{30});
    c.set(ConfigGroup::Application, 4, true);
    const ConfigValues t = curateTemplate(c, {TemplateSection::Interval, TemplateSection::History});
    EXPECT_EQ(t.fieldCount(), 2U);
    EXPECT_EQ(templateSections(t),
              (std::set<TemplateSection>{TemplateSection::Interval, TemplateSection::History}));
    EXPECT_EQ(templateSections(curateTemplate(c, {TemplateSection::History})),
              (std::set<TemplateSection>{TemplateSection::History}));
}

TEST(Template, JsonRoundTripAndSourceSerialOmitted) {
    const ConfigTemplate t = fieldKit();
    auto back = templateFromJson(templateToJson(t));
    ASSERT_TRUE(back) << back.error().message;
    EXPECT_EQ(*back, t);
    ConfigTemplate noSerial = t;
    noSerial.sourceSerial.reset();
    EXPECT_EQ(templateToJson(noSerial).find("source_serial"), std::string::npos);
}

TEST(Template, ReadsManagerRecordByteIdentically) {
    auto t = readTemplateFile(dataDir / "template-field-kit.json");
    ASSERT_TRUE(t) << t.error().message;
    EXPECT_EQ(t->name, "Field kit");
    EXPECT_EQ(t->sourceSerial, 42U);
    EXPECT_EQ(t->config, fieldKit().config);
    EXPECT_TRUE(t->migrationNotes.empty());
    // The payload Monitor writes is the Manager's (buildTemplatePayload) byte for byte.
    const QJsonObject written =
        QJsonDocument::fromJson(QByteArray::fromStdString(templateToJson(*t))).object();
    EXPECT_EQ(written.value("payload_b64").toString(), "MgUQHhiEBzoCQAE=");
    EXPECT_EQ(written.value("schema").toInt(), 2);
}

TEST(Template, SchemaOneRecordMigratesOnLoad) {
    auto t = readTemplateFile(dataDir / "template-v1.json");
    ASSERT_TRUE(t) << t.error().message;
    EXPECT_EQ(std::get<std::uint32_t>(*t->config.find(ConfigGroup::Sensors, 27)), 2U); // PIR
    EXPECT_TRUE(std::get<bool>(*t->config.find(ConfigGroup::Sensors, 1)));
    EXPECT_EQ(std::get<Bytes>(*t->config.find(ConfigGroup::Application, 9)),
              historyChannelsFromV1Mask(3).channels);
    EXPECT_NE(std::ranges::find(t->migrationNotes,
                                ConfigNote{.kind = ConfigNoteKind::GpioConverted, .field = {}}),
              t->migrationNotes.end());
    // The notes are kept in the record until seen.
    auto again = templateFromJson(templateToJson(*t));
    ASSERT_TRUE(again);
    EXPECT_EQ(again->migrationNotes, t->migrationNotes);
}

TEST(Template, RecordKeysAreNeverRead) {
    auto t = templateFromJson(R"({"name": "x", "payload_b64": "", "created_at": "c",
        "secret_key": "00112233445566778899aabbccddeeff", "vendor_key": "00"})");
    ASSERT_TRUE(t);
    EXPECT_EQ(templateToJson(*t).find("key"), std::string::npos);
    EXPECT_FALSE(templateFromJson(R"({"name": "", "payload_b64": ""})"));
    EXPECT_FALSE(templateFromJson("[]"));
}

// ---- share hex (template_share_codec_test.dart) ------------------------------------------------

TEST(TemplateHex, RoundTripsSectionsAndValues) {
    const ConfigTemplate original = fieldKit();
    const std::string code = templateToHex(original);
    EXPECT_EQ(code, "3205101E1884073A024001");
    auto restored = templateFromHex(code, "Imported", "x");
    ASSERT_TRUE(restored) << restored.error().message;
    EXPECT_EQ(restored->name, "Imported");
    EXPECT_EQ(templateSections(restored->config),
              (std::set<TemplateSection>{TemplateSection::Interval, TemplateSection::Sensors}));
    EXPECT_EQ(restored->config, original.config);
}

TEST(TemplateHex, ImportIsCaseInsensitive) {
    std::string code = templateToHex(fieldKit());
    std::ranges::transform(code, code.begin(), [](char c) {
        return (c >= 'A' && c <= 'F') ? static_cast<char>(c - 'A' + 'a') : c;
    });
    EXPECT_TRUE(templateFromHex(code, "n", "x"));
}

TEST(TemplateHex, InvalidHexAndNoTemplateFieldsAreRejected) {
    EXPECT_FALSE(templateFromHex("xyz", "n", "x"));
    EXPECT_FALSE(templateFromHex("187B", "n", "x")); // tag 3 (old serial_number), varint 123
    EXPECT_FALSE(templateFromHex(std::string(maxTemplateHexLength + 2, '0'), "n", "x"));
}

TEST(TemplateHex, SmuggledSecretKeyIsStripped) {
    const std::string secret = "deadbeefdeadbeefdeadbeefdeadbeef";
    proto::Writer app;
    app.varint(2, 15);
    proto::Writer dump;
    dump.string(2, secret); // tag 2 (secret_key), length-delimited
    dump.varint(3, 999);    // tag 3 (serial_number)
    dump.message(6, app);
    auto restored = templateFromHex(test::toHex(dump.data()), "n", "x");
    ASSERT_TRUE(restored) << restored.error().message;
    EXPECT_EQ(std::get<std::uint32_t>(*restored->config.find(ConfigGroup::Application, 2)), 15U);
    EXPECT_EQ(restored->config.fieldCount(), 1U);
    const std::string reencoded = test::toHex(encodeAppConfig(restored->config));
    EXPECT_EQ(reencoded.find(test::toHex(std::as_bytes(std::span(secret)))), std::string::npos);
}

// ---- TemplateStore (config_template_store_test.dart) -------------------------------------------

ConfigTemplate named(std::string name, std::uint32_t report = 900) {
    ConfigTemplate t = fieldKit();
    t.name = std::move(name);
    t.config.set(ConfigGroup::Application, 3, report);
    return t;
}

TEST(TemplateStore, SaveGetListSortedCaseInsensitively) {
    QTemporaryDir dir;
    TemplateStore store(std::filesystem::path(dir.path().toStdString()) / "templates");
    ASSERT_TRUE(store.save(named("Beta")));
    ASSERT_TRUE(store.save(named("alpha")));
    auto beta = store.load("Beta");
    ASSERT_TRUE(beta);
    const std::optional<ConfigTemplate> betaTemplate = *beta;
    ASSERT_TRUE(betaTemplate.has_value());
    EXPECT_EQ(betaTemplate.value_or(ConfigTemplate{}).name, "Beta");
    auto listing = store.list();
    ASSERT_TRUE(listing);
    ASSERT_EQ(listing->templates.size(), 2U);
    EXPECT_EQ(listing->templates[0].name, "alpha");
    EXPECT_EQ(listing->templates[1].name, "Beta");
}

TEST(TemplateStore, SaveUpsertsByName) {
    QTemporaryDir dir;
    TemplateStore store(std::filesystem::path(dir.path().toStdString()));
    ASSERT_TRUE(store.save(named("x", 900)));
    ASSERT_TRUE(store.save(named("x", 600)));
    auto listing = store.list();
    ASSERT_EQ(listing->templates.size(), 1U);
    EXPECT_EQ(
        std::get<std::uint32_t>(*listing->templates[0].config.find(ConfigGroup::Application, 3)),
        600U);
}

TEST(TemplateStore, DeleteAndAbsentAndClashingFileNames) {
    QTemporaryDir dir;
    TemplateStore store(std::filesystem::path(dir.path().toStdString()));
    EXPECT_FALSE(*store.load("nope"));
    ASSERT_TRUE(store.save(named("a/b")));
    ASSERT_TRUE(store.save(named("a:b")));
    EXPECT_EQ(store.list()->templates.size(), 2U);
    ASSERT_TRUE(store.remove("a/b"));
    EXPECT_FALSE(*store.load("a/b"));
    EXPECT_TRUE(*store.load("a:b"));
    ASSERT_TRUE(store.remove("a:b"));
    EXPECT_TRUE(store.list()->templates.empty());
}

TEST(TemplateStore, PersistsImportsExportsAndSkipsJunk) {
    QTemporaryDir dir;
    const std::filesystem::path folder(dir.path().toStdString());
    {
        TemplateStore store(folder);
        ASSERT_TRUE(store.save(named("Warehouse")));
    }
    TemplateStore store(folder);
    auto listing = store.list();
    ASSERT_EQ(listing->templates.size(), 1U);
    EXPECT_EQ(listing->templates[0].sourceSerial, 42U);

    auto imported = store.importFile(dataDir / "template-field-kit.json");
    ASSERT_TRUE(imported) << imported.error().message;
    const auto exported = folder / "exported.out";
    ASSERT_TRUE(store.exportFile("Field kit", exported));
    EXPECT_EQ(*readTemplateFile(exported), *imported);
    EXPECT_EQ(store.exportFile("nope", exported).error().code, ErrorCode::IoFileNotFound);

    {
        std::ofstream junk(folder / "junk.json");
        junk << "not a template";
    }
    listing = store.list();
    EXPECT_EQ(listing->templates.size(), 2U);
    EXPECT_EQ(listing->skipped.size(), 1U);
    EXPECT_FALSE(store.save(named("")));
    EXPECT_FALSE(store.save(named(std::string(maxTemplateNameLength + 1, 'n'))));
}

// ---- history (history_channels_test.dart, ttn.test.js vectors) ---------------------------------

Bytes le16(int v) {
    return {static_cast<std::byte>(v & 0xFF), static_cast<std::byte>((v >> 8) & 0xFF)};
}
Bytes le32(std::int64_t v) {
    return {static_cast<std::byte>(v & 0xFF), static_cast<std::byte>((v >> 8) & 0xFF),
            static_cast<std::byte>((v >> 16) & 0xFF), static_cast<std::byte>((v >> 24) & 0xFF)};
}
Bytes cat(std::initializer_list<Bytes> parts) {
    Bytes out;
    for (const Bytes& p : parts) {
        out.insert(out.end(), p.begin(), p.end());
    }
    return out;
}
Bytes bytesOf(std::initializer_list<int> values) {
    Bytes out;
    for (const int v : values) {
        out.push_back(static_cast<std::byte>(v));
    }
    return out;
}
proto::HistoryFrame frame(Bytes channels, Bytes samples, Bytes w1Types = {}) {
    proto::HistoryFrame f;
    f.channels = std::move(channels);
    f.samples = std::move(samples);
    f.w1Types = std::move(w1Types);
    f.t0Unix = 1780000000;
    f.intervalS = 60;
    return f;
}
std::vector<std::string> names(const DecodedHistoryFrame& d) {
    std::vector<std::string> out;
    out.reserve(d.columns.size());
    for (const auto& c : d.columns) {
        out.push_back(c.name);
    }
    return out;
}
std::vector<std::optional<double>> column(const DecodedHistoryFrame& d, std::size_t k) {
    std::vector<std::optional<double>> out;
    out.reserve(d.records.size());
    for (const auto& r : d.records) {
        out.push_back(r.values.at(k));
    }
    return out;
}

TEST(History, AnyRegistryChannel) {
    const Bytes rec0 =
        cat({le16(2150), bytesOf({90}), le16(-525), bytesOf({1}), le32(1234), le16(-123)});
    const Bytes rec1 = cat({le16(0x7FFF), bytesOf({0xFF}), le16(0x7FFF), bytesOf({0}),
                            le32(0xFFFFFFFF), le16(0x7FFF)});
    const auto d = decodeHistoryFrame(frame(bytesOf({0x00, 0x01, 0x20, 0x0F, 0x06, 0x15}),
                                            cat({rec0, rec1}), bytesOf({2, 0, 0, 0})));
    EXPECT_EQ(d.layout, HistoryLayout::Channels);
    ASSERT_EQ(d.records.size(), 2U);
    EXPECT_EQ(names(d), (std::vector<std::string>{"temperature", "humidity", "s1-temperature",
                                                  "pir-motion", "hall-left-count", "altitude"}));
    EXPECT_EQ(d.records[0].values,
              (std::vector<std::optional<double>>{21.5, 45, -5.25, 1, 1234, -123}));
    EXPECT_EQ(d.records[1].values,
              (std::vector<std::optional<double>>{std::nullopt, std::nullopt, std::nullopt, 0,
                                                  std::nullopt, std::nullopt}));
    EXPECT_EQ(d.columns[2].sensorType, 2U);
    EXPECT_EQ(d.records[1].time, 1780000060);
    EXPECT_TRUE(d.timeAbsolute);
}

TEST(History, InputVoltageChannels) {
    const auto d = decodeHistoryFrame(frame(bytesOf({0x0B, 0x0E}),
                                            cat({le16(1650), le16(24000), le16(0xFFFF), le16(0)}),
                                            bytesOf({0, 0, 0, 0})));
    EXPECT_EQ(names(d), (std::vector<std::string>{"input-a-voltage", "input-b-voltage"}));
    EXPECT_EQ(column(d, 0), (std::vector<std::optional<double>>{1.65, std::nullopt}));
    EXPECT_EQ(column(d, 1), (std::vector<std::optional<double>>{24, 0}));
}

TEST(History, UnknownColumnLeavesFrameUndecoded) {
    EXPECT_EQ(decodeHistoryFrame(
                  frame(bytesOf({0x00, 0x40}), bytesOf({1, 2, 3, 4}), bytesOf({2, 0, 0, 0})))
                  .layout,
              HistoryLayout::Unknown);
    EXPECT_EQ(decodeHistoryFrame(frame(bytesOf({0x20}), bytesOf({0, 0}))).layout,
              HistoryLayout::Unknown);
    EXPECT_EQ(decodeHistoryFrame(frame(bytesOf({0x16}), bytesOf({0, 0}))).layout,
              HistoryLayout::Unknown);
    EXPECT_EQ(decodeHistoryFrame(frame({}, bytesOf({0, 0}))).layout, HistoryLayout::Legacy);
}

TEST(History, ScalesAndSign) {
    const auto d = decodeHistoryFrame(
        frame(bytesOf({3, 2, 21, 5}), cat({le16(225), le16(10132), le16(-5), bytesOf({1})})));
    EXPECT_EQ(d.records.at(0).values, (std::vector<std::optional<double>>{450, 1013.2, -5, 1}));
}

TEST(History, TrailingPartialRecordAndMachineProbe) {
    const auto d =
        decodeHistoryFrame(frame(bytesOf({0, 1}), cat({le16(2000), bytesOf({80}), le16(2100)})));
    ASSERT_EQ(d.records.size(), 1U);
    EXPECT_EQ(d.records[0].values, (std::vector<std::optional<double>>{20.0, 40.0}));
    const auto probe =
        decodeHistoryFrame(frame(bytesOf({(4 << 5) | 4}), le16(-2047), bytesOf({0, 0, 0, 3})));
    EXPECT_EQ(names(probe), (std::vector<std::string>{"s4-magnetic-field"}));
    EXPECT_EQ(probe.records.at(0).values.at(0), -20.47);
}

TEST(History, V1MaskMigration) {
    const std::vector<std::pair<int, int>> expected{
        {0, 0}, {0, 1}, {1, 0},  {1, 1},  {2, 0},  {2, 1}, {3, 0}, {3, 1},  {4, 0}, {4, 1},
        {0, 6}, {0, 8}, {0, 10}, {0, 13}, {0, 16}, {0, 2}, {0, 3}, {0, 19}, {0, 18}};
    for (std::size_t bit = 0; bit < expected.size(); ++bit) {
        const auto m = historyChannelsFromV1Mask(1U << bit);
        EXPECT_EQ(m.droppedBits, 0U);
        EXPECT_EQ(std::to_integer<int>(m.channels[0]),
                  (expected[bit].first << 5) | expected[bit].second)
            << bit;
        EXPECT_EQ(std::to_integer<int>(m.channels[1]), 0xFF);
    }
    const auto all = historyChannelsFromV1Mask(0x7FFFF);
    EXPECT_EQ(all.droppedBits, 0U);
    EXPECT_EQ(std::to_integer<int>(all.channels[18]), (0 << 5) | 18);
    EXPECT_EQ(std::to_integer<int>(all.channels[19]), 0xFF);
    EXPECT_EQ(historyChannelsFromV1Mask(0).channels, Bytes(24, std::byte{0xFF}));
    const auto lossy = historyChannelsFromV1Mask(0xFFFFFFFF);
    EXPECT_EQ(lossy.droppedBits, 0xFFF80000U);
}

TEST(History, NormalizeHistoryChannels) {
    Bytes expected(24, std::byte{0xFF});
    expected[0] = std::byte{0x00};
    expected[1] = std::byte{0x01};
    expected[2] = std::byte{0x20};
    const auto normalized = normalizeHistoryChannels(bytesOf({0x00, 0xFF, 0x01, 0x00, 0xE0, 0x20}));
    ASSERT_TRUE(normalized.has_value());
    EXPECT_EQ(normalized.value_or(Bytes{}), expected);
    EXPECT_FALSE(normalizeHistoryChannels({}));
}

TEST(History, CsvHasTimeAndUnitColumnsEmptyCellForAbsent) {
    const auto d = decodeHistoryFrame(
        frame(bytesOf({0x00, 0x06}), cat({le16(2150), le32(7), le16(0x7FFF), le32(8)})));
    const std::vector<DecodedHistoryFrame> frames{d};
    auto rows = *decodeCsv(buildHistoryCsv(frames), 10);
    ASSERT_EQ(rows.size(), 3U);
    EXPECT_EQ(rows[0].fields,
              (std::vector<std::string>{"time", "temperature (°C)", "hall-left-count"}));
    EXPECT_EQ(rows[1].fields, (std::vector<std::string>{"2026-05-28T20:26:40Z", "21.5", "7"}));
    EXPECT_EQ(rows[2].fields, (std::vector<std::string>{"2026-05-28T20:27:40Z", "", "8"}));
    proto::HistoryFrame relative = frame(bytesOf({0x01}), bytesOf({90}));
    relative.t0Unix = 100;
    const std::vector<DecodedHistoryFrame> rel{decodeHistoryFrame(relative)};
    EXPECT_EQ(decodeCsv(buildHistoryCsv(rel), 10)->at(1).fields,
              (std::vector<std::string>{"100", "45"}));
}

// ---- LoRaWAN keys (lrw_keys_export_test.dart) -------------------------------------------------

LorawanEntry lrw(std::uint32_t serial) {
    LorawanEntry e{.serial = serial, .lorawan = {}};
    e.lorawan[1] = std::uint32_t{0}; // EU868
    e.lorawan[5] = std::uint32_t{0}; // OTAA
    e.lorawan[6] = hex("0080e11500123456");
    e.lorawan[7] = hex("0000000000000001");
    e.lorawan[9] = Bytes(16, std::byte{0xAB});
    return e;
}

TEST(LorawanKeys, CsvHeaderIncludesSecretsAndRowsAreTyped) {
    const std::vector<LorawanEntry> entries{lrw(42)};
    auto rows = *decodeCsv(buildLorawanKeysCsv(entries), 10);
    const auto& header = rows[0].fields;
    EXPECT_EQ(header[0], "serial");
    for (const char* name :
         {"lorawan.region", "lorawan.subBand", "lorawan.network", "lorawan.adr",
          "lorawan.activation", "lorawan.deveui", "lorawan.joineui", "lorawan.nwkkey",
          "lorawan.appkey", "lorawan.devaddr", "lorawan.nwkskey", "lorawan.appskey"}) {
        EXPECT_NE(std::ranges::find(header, name), header.end()) << name;
    }
    const auto cell = [&](std::string_view col) {
        return rows[1].fields[std::ranges::find(header, col) - header.begin()];
    };
    EXPECT_EQ(cell("serial"), "42");
    EXPECT_EQ(cell("lorawan.region"), "EU868");
    EXPECT_EQ(cell("lorawan.activation"), "OTAA");
    EXPECT_EQ(cell("lorawan.deveui"), "0080E11500123456");
    std::string appKey;
    for (int i = 0; i < 16; ++i) {
        appKey += "AB";
    }
    EXPECT_EQ(cell("lorawan.appkey"), appKey);
    EXPECT_EQ(cell("lorawan.devaddr"), "");
}

TEST(LorawanKeys, JsonSingleObjectAndArray) {
    const std::vector<LorawanEntry> one{lrw(42)};
    const QJsonObject o =
        QJsonDocument::fromJson(QByteArray::fromStdString(buildLorawanKeysJson(one))).object();
    EXPECT_EQ(o.value("serial").toInt(), 42);
    EXPECT_EQ(o.value("lorawan.region").toString(), "EU868");
    EXPECT_EQ(o.value("lorawan.deveui").toString(), "0080E11500123456");
    EXPECT_EQ(o.value("lorawan.appkey").toString().size(), 32);
    EXPECT_FALSE(o.contains("lorawan.devaddr"));
    const std::vector<LorawanEntry> two{lrw(100), lrw(101)};
    const QJsonArray a =
        QJsonDocument::fromJson(QByteArray::fromStdString(buildLorawanKeysJson(two))).array();
    ASSERT_EQ(a.size(), 2);
    EXPECT_EQ(a.at(1).toObject().value("serial").toInt(), 101);
}

TEST(LorawanKeys, MapAndText) {
    const LorawanEntry e = lrw(42);
    const QJsonObject map = lorawanKeysMap(e);
    EXPECT_EQ(map.value("SN").toInt(), 42);
    EXPECT_EQ(map.value("Activation").toString(), "OTAA");
    EXPECT_EQ(map.value("JoinEUI").toString(), "0000000000000001");
    EXPECT_FALSE(map.contains("DevAddr"));
    std::string appKey;
    for (int i = 0; i < 16; ++i) {
        appKey += "AB";
    }
    EXPECT_EQ(lorawanKeysText(e), "SN: 42\nActivation: OTAA\nDevEUI: 0080E11500123456\n"
                                  "JoinEUI: 0000000000000001\nAppKey: " +
                                      appKey);
}

// ---- saved STICKERs JSON (sticker_batch_transfer.dart) -----------------------------------------

TEST(SavedStickers, ReadsManagerExport) {
    auto list = parseSavedStickersJson(readText(dataDir / "saved-stickers.json"));
    ASSERT_TRUE(list) << list.error().message;
    ASSERT_EQ(list->stickers.size(), 3U);
    EXPECT_TRUE(list->warnings.empty());
    EXPECT_EQ(list->stickers[0].serial, 2162165139U);
    const auto& secret = list->stickers[0].secretKey;
    ASSERT_TRUE(secret.has_value());
    EXPECT_EQ(secret.has_value() ? secret->toHexForStorage() : std::string(),
              "00112233445566778899aabbccddeeff");
    const auto& vendor = list->stickers[1].vendorKey;
    ASSERT_TRUE(vendor.has_value());
    EXPECT_EQ(vendor.has_value() ? vendor->toHexForStorage() : std::string(),
              "fedcba9876543210fedcba9876543210");
    EXPECT_FALSE(list->stickers[2].secretKey);
}

TEST(SavedStickers, WarningsAndShapes) {
    auto list = parseSavedStickersJson(
        R"({"stickers": [{"sn": 5, "n": "A", "sk": "zz"}, {"serial": 5}, {"name": "no serial"},
            {"serial": "6", "secret_key": "00000000000000000000000000000000"}]})");
    ASSERT_TRUE(list);
    ASSERT_EQ(list->stickers.size(), 2U);
    EXPECT_EQ(list->stickers[0].name, "A");
    EXPECT_FALSE(list->stickers[0].secretKey);
    EXPECT_FALSE(list->stickers[1].secretKey);
    std::vector<KeyStoreWarningKind> kinds;
    for (const auto& w : list->warnings) {
        kinds.push_back(w.kind);
        EXPECT_EQ(w.reason.find("zz"), std::string::npos);
    }
    EXPECT_EQ(kinds, (std::vector<KeyStoreWarningKind>{KeyStoreWarningKind::SecretKeyMalformed,
                                                       KeyStoreWarningKind::DuplicateSerial,
                                                       KeyStoreWarningKind::InvalidSerial,
                                                       KeyStoreWarningKind::SecretKeyAllZero}));
    EXPECT_FALSE(parseSavedStickersJson("not json"));
    EXPECT_FALSE(parseSavedStickersJson(R"({"a": 1})"));
}

} // namespace
} // namespace hwio::sticker::formats
