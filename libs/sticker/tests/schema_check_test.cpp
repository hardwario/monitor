// ADR-0343: every field number of the hand codec and every setting of config_schema.cpp is
// checked against the vendored schema (libs/sticker/schema: app_config.proto and the reviewed JSON
// conversion of app_config.yml). A firmware schema bump fails here.

#include "hwio/sticker/config_schema.h"
#include "hwio/sticker/proto/messages.h"

#include <QFile>
#include <QIODevice>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>
#include <QString>
#include <QStringLiteral>

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <fstream>
#include <map>
#include <optional>
#include <qtypes.h>
#include <regex>
#include <string>
#include <utility>
#include <vector>

namespace hwio::sticker {
namespace {

std::string messagePath(const std::vector<std::string>& stack) {
    std::string p;
    for (const std::string& s : stack) {
        p += (p.empty() ? "" : ".") + s;
    }
    return p;
}

// The fields of a one-line message body ("message X { int32 a = 1; }").
void addInlineFields(const std::string& body, const std::string& path,
                     std::map<std::string, std::uint32_t>& fields) {
    const std::regex inlineField(R"((?:optional\s+|repeated\s+)?[\w.]+\s+(\w+)\s*=\s*(\d+)\s*;)");
    for (auto it = std::sregex_iterator(body.begin(), body.end(), inlineField);
         it != std::sregex_iterator(); ++it) {
        fields[path + "/" + (*it)[1].str()] =
            static_cast<std::uint32_t>(std::stoul((*it)[2].str()));
    }
}

// Test-only reader of app_config.proto: "<Message.Path>/<field>" -> number.
std::map<std::string, std::uint32_t> readProtoFields() {
    std::ifstream file(std::string(HWIO_STICKER_SCHEMA_DIR) + "/app_config.proto");
    std::map<std::string, std::uint32_t> fields;
    std::vector<std::string> stack;
    std::vector<bool> isMessage;
    const std::regex messageOpen(R"(^\s*message\s+(\w+)\s*\{)");
    const std::regex otherOpen(R"(^\s*(oneof|enum)\s+\w+\s*\{)");
    const std::regex oneLineMessage(R"(^\s*message\s+(\w+)\s*\{(.*)\}\s*$)");
    const std::regex field(R"(^\s*(?:optional\s+|repeated\s+)?[\w.]+\s+(\w+)\s*=\s*(\d+)\s*[;\[])");
    std::string line;
    while (std::getline(file, line)) {
        if (const auto comment = line.find("//"); comment != std::string::npos) {
            line.erase(comment);
        }
        std::smatch m;
        if (std::regex_match(line, m, oneLineMessage)) {
            stack.push_back(m[1]);
            addInlineFields(m[2], messagePath(stack), fields);
            stack.pop_back();
            continue;
        }
        if (std::regex_search(line, m, messageOpen)) {
            stack.push_back(m[1]);
            isMessage.push_back(true);
            continue;
        }
        if (std::regex_search(line, otherOpen)) {
            isMessage.push_back(false);
            continue;
        }
        if (line.find('}') != std::string::npos && !isMessage.empty()) {
            if (isMessage.back()) {
                stack.pop_back();
            }
            isMessage.pop_back();
            continue;
        }
        if (std::regex_search(line, m, field) && !isMessage.empty() && !stack.empty()) {
            // Enum values have no type before the name and do not match `field`.
            fields[messagePath(stack) + "/" + m[1].str()] =
                static_cast<std::uint32_t>(std::stoul(m[2].str()));
        }
    }
    return fields;
}

TEST(SchemaCheck, CodecFieldNumbersMatchTheVendoredProto) {
    const std::map<std::string, std::uint32_t> proto = readProtoFields();
    ASSERT_GT(proto.size(), 200U);
    for (const proto::CodecField& f : proto::codecFields()) {
        const std::string key = std::string(f.message) + "/" + std::string(f.field);
        const auto it = proto.find(key);
        ASSERT_NE(it, proto.end()) << key;
        EXPECT_EQ(it->second, f.number) << key;
    }
}

TEST(SchemaCheck, ScalarTablesMatchTheVendoredProto) {
    const std::map<std::string, std::uint32_t> proto = readProtoFields();
    for (const proto::ScalarField& f : proto::telemetryFields()) {
        EXPECT_EQ(proto.at("Telemetry/" + std::string(f.name)), f.number) << f.name;
    }
    for (const proto::ScalarField& f : proto::radioStateFields()) {
        EXPECT_EQ(proto.at("Response.RadioState/" + std::string(f.name)), f.number) << f.name;
    }
}

TEST(SchemaCheck, SettingsMatchTheVendoredProto) {
    const std::map<std::string, std::uint32_t> proto = readProtoFields();
    const std::map<std::string, std::string> messages{
        {"lorawan", "AppConfigMessage.Lorawan"},
        {"application", "AppConfigMessage.Application"},
        {"sensors", "AppConfigMessage.Sensors"},
        {"alarms", "AppConfigMessage.Alarms"},
        {"p2p", "AppConfigMessage.P2P"}};
    int onWire = 0;
    for (const Setting& setting : settings()) {
        if (!setting.onWire) {
            continue;
        }
        ++onWire;
        ASSERT_TRUE(setting.group);
        const std::string key =
            messages.at(
                std::string(proto::configGroupName(setting.group.value_or(proto::ConfigGroup{})))) +
            "/" + std::string(setting.protoName);
        const auto it = proto.find(key);
        ASSERT_NE(it, proto.end()) << key;
        EXPECT_EQ(it->second, setting.field) << key;
    }
    EXPECT_EQ(onWire, 70);
}

std::optional<std::int64_t> optionalInt(const QJsonObject& object, const char* key) {
    if (!object.contains(QString::fromLatin1(key))) {
        return std::nullopt;
    }
    return object.value(QString::fromLatin1(key)).toInteger();
}

bool contains(const QJsonObject& object, const char* key, const char* transport) {
    if (!object.contains(QString::fromLatin1(key))) {
        return true; // omitted = every transport (configen default)
    }
    return object.value(QString::fromLatin1(key))
        .toArray()
        .contains(QString::fromLatin1(transport));
}

TEST(SchemaCheck, SettingsMatchTheVendoredYaml) {
    QFile file(QStringLiteral(HWIO_STICKER_SCHEMA_DIR "/app_config.parameters.json"));
    ASSERT_TRUE(file.open(QIODevice::ReadOnly));
    const QJsonObject root = QJsonDocument::fromJson(file.readAll()).object();
    EXPECT_EQ(root.value(QStringLiteral("version")).toInt(), 4);
    const QJsonArray parameters = root.value(QStringLiteral("parameters")).toArray();
    ASSERT_EQ(static_cast<std::size_t>(parameters.size()), settings().size());
    const QJsonObject enums = root.value(QStringLiteral("enums")).toObject();
    for (qsizetype i = 0; i < parameters.size(); ++i) {
        const QJsonObject p = parameters.at(i).toObject();
        const Setting& s = settings()[static_cast<std::size_t>(i)];
        const std::string name = p.value(QStringLiteral("name")).toString().toStdString();
        SCOPED_TRACE(name);
        EXPECT_EQ(s.name, name);
        EXPECT_EQ(s.field, static_cast<std::uint32_t>(p.value(QStringLiteral("proto_id")).toInt()));
        EXPECT_EQ(s.yamlType, p.value(QStringLiteral("type")).toString().toStdString());
        const std::string group = p.value(QStringLiteral("proto_group")).toString().toStdString();
        EXPECT_EQ(s.group ? std::string(proto::configGroupName(*s.group)) : std::string("root"),
                  group);
        EXPECT_EQ(s.onWire, p.value(QStringLiteral("proto_field")).toBool(true));
        EXPECT_EQ(s.min, optionalInt(p, "min"));
        EXPECT_EQ(s.max, optionalInt(p, "max"));
        EXPECT_EQ(s.size, static_cast<std::uint32_t>(p.value(QStringLiteral("size")).toInt(0)));
        EXPECT_EQ(s.zeroAllowed, p.value(QStringLiteral("zero_allowed")).toBool(false));
        EXPECT_EQ(s.nfcReadable, contains(p, "readable", "nfc"));
        EXPECT_EQ(s.nfcWritable, contains(p, "writable", "nfc"));
        EXPECT_EQ(s.vendorWritable, contains(p, "writable", "vendor"));
        if (p.contains(QStringLiteral("enum"))) {
            const QJsonArray values =
                enums.value(p.value(QStringLiteral("enum")).toString()).toArray();
            ASSERT_EQ(static_cast<std::size_t>(values.size()), s.enumValues.size());
            for (qsizetype j = 0; j < values.size(); ++j) {
                const QJsonObject v = values.at(j).toObject();
                EXPECT_EQ(s.enumValues[static_cast<std::size_t>(j)].name,
                          v.value(QStringLiteral("name")).toString().toStdString());
                EXPECT_EQ(s.enumValues[static_cast<std::size_t>(j)].value,
                          static_cast<std::uint32_t>(v.value(QStringLiteral("value")).toInt()));
            }
        }
    }
}

} // namespace
} // namespace hwio::sticker
