// Plan 0058 B2 / B3 (ADR-0409, ADR-0452, ADR-0453) on real DeviceSessions with the fake J-Link
// library's STM32WL model: the STICKER J-Link target (`sticker` profile, target `app`) and the
// generic STM32WL chip through the existing tools - flash and the firmware-only erase work with
// consent; every whole-chip erase, unlock and "erase all first" is refused with
// mcp.tool_not_allowed before any consent prompt and without touching the chip (its identity bytes
// read back unchanged). On the STICKER debug console no reply of any console tool or resource
// contains a secret, and commands that set secrets or destroy the identity are not sent.

#include "hwio/device/profile.h"
#include "hwio/mcp/consent.h"
#include "hwio/mcp/limits.h"
#include "session_provider.h"
#include "tools_test_support.h"

#include <QByteArray>
#include <QFile>
#include <QIODevice>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QString>
#include <QStringLiteral>

#include <gtest/gtest.h>

#include <chrono>
#include <filesystem>
#include <string>

namespace hwio::mcp::tools::test {
namespace {

using namespace std::chrono_literals;

constexpr const char* device = "jlink:801000001";
// The identity bytes in `storage` (no real key) and a secret key printed by `config show`.
constexpr const char* identityHex = "5354494b4552000102030405060708ff";
constexpr const char* secretKey = "00112233445566778899aabbccddeeff";

QByteArray stickerScenario(int rdp = 0) {
    return QStringLiteral(R"({"probes": [{"serialNumber": 801000001, "product": "Test Probe",
        "chip": {"family": "stm32wl", "rdp": %1,
                 "memory": [{"address": 134463488, "hex": "%2"}]},
        "rtt": {"responses": {
            "config show": "config serial-number 2159018247\nconfig secret-key %3\nconfig claim-token ffeeddccbbaa99887766554433221100\nconfig lrw-appskey 0102030405060708090a0b0c0d0e0f10\nTemperature: 21.5\n"}}}]})")
        .arg(rdp)
        .arg(QString::fromLatin1(identityHex), QString::fromLatin1(secretKey))
        .toUtf8();
}

class StickerTools : public ::testing::Test {
protected:
    void SetUp() override {
        provider().settings().profile = hwio::device::ProfileRegistry::find("sticker");
        provider().scenario(stickerScenario());
    }

    static void connectSticker(Harness& harness) {
        auto call =
            harness.call(QStringLiteral("connect"),
                         args({{"device", device}, {"profile", "sticker"}, {"target", "app"}}));
        ASSERT_FALSE(call.isError()) << call.errorCode() << " " << call.errorDetail();
        harness.consent.requests.clear();
    }

    static void connectGenericChip(Harness& harness) {
        auto call = harness.call(
            QStringLiteral("connect"),
            args({{"device", device}, {"profile", "stm32"}, {"target", "stm32wle5-256k"}}));
        ASSERT_FALSE(call.isError()) << call.errorCode() << " " << call.errorDetail();
        harness.consent.requests.clear();
    }

    [[nodiscard]] std::string file(const char* name, const QByteArray& bytes) {
        const auto path = provider().root() / name;
        QFile out(QString::fromStdString(path.string()));
        EXPECT_TRUE(out.open(QIODevice::WriteOnly));
        out.write(bytes);
        return path.string();
    }

    // The 16 identity bytes at 0x0803C000.
    static QString identity(Harness& harness) {
        auto read = harness.call(QStringLiteral("read_memory"),
                                 args({{"address", "0x0803C000"}, {"length", 16}}), 30s);
        EXPECT_FALSE(read.isError()) << read.errorCode() << " " << read.errorDetail();
        return read.structured().value(QStringLiteral("hex")).toString();
    }

    [[nodiscard]] SessionProvider& provider() { return m_provider; }

private:
    SessionProvider m_provider;
};

// Every JSON-RPC message of a call (progress, log notifications and the response) as text.
std::string allMessages(const PendingCall& call) {
    std::string text;
    for (const QJsonObject& message : call.reply->messages) {
        text += QJsonDocument(message).toJson(QJsonDocument::Compact).toStdString();
    }
    text += QJsonDocument(call.response()).toJson(QJsonDocument::Compact).toStdString();
    return text;
}

// ADR-0452: refused on the STICKER target before any consent prompt and without reaching the
// chip; ADR-0409: flashing and the firmware-only erase work as usual.
TEST_F(StickerTools, IdentityDestroyingCallsAreRefused) {
    Harness harness(provider(), hwio::mcp::Limits{});
    connectSticker(harness);
    ASSERT_EQ(identity(harness), QString::fromLatin1(identityHex));
    const std::string bin = file("fw.bin", QByteArray(1024, '\x5A'));
    struct Refused {
        const char* tool;
        QJsonObject arguments;
    };
    const Refused refused[] = {
        {"stm32_erase", {}},
        {"stm32_unlock", args({{"confirm", true}})},
        {"stm32_flash", args({{"path", QString::fromStdString(bin)}, {"erase_all", true}})},
        {"erase", args({{"scope", "all"}})},
    };
    for (const Refused& item : refused) {
        auto call = harness.call(QString::fromLatin1(item.tool), item.arguments, 30s);
        EXPECT_EQ(call.errorCode(), "mcp.tool_not_allowed") << item.tool;
        EXPECT_EQ(call.errorMessage(),
                  "Erasing a STICKER's identity is only possible in the app or the CLI.")
            << item.tool;
    }
    EXPECT_TRUE(harness.consent.requests.empty());
    EXPECT_EQ(identity(harness), QString::fromLatin1(identityHex));

    // Allowed: info, flash (flash consent) and the default erase (keeps the identity).
    auto info = harness.call(QStringLiteral("stm32_info"), {}, 30s);
    ASSERT_FALSE(info.isError()) << info.errorCode() << " " << info.errorDetail();
    EXPECT_EQ(info.structured().value(QStringLiteral("dev_id")).toInt(), 0x497);
    EXPECT_EQ(info.structured().value(QStringLiteral("chip")).toString(),
              QStringLiteral("stm32wle5-256k"));
    auto flashed = harness.call(QStringLiteral("stm32_flash"),
                                args({{"path", QString::fromStdString(bin)}}), 30s, true);
    ASSERT_FALSE(flashed.isError()) << flashed.errorCode() << " " << flashed.errorDetail();
    EXPECT_EQ(harness.consent.requests.back().categories,
              hwio::mcp::ConsentCategories(hwio::mcp::ConsentCategory::Flash));
    auto erased = harness.call(QStringLiteral("erase"), {}, 60s, true);
    ASSERT_FALSE(erased.isError()) << erased.errorCode() << " " << erased.errorDetail();
    EXPECT_EQ(erased.structured().value(QStringLiteral("scope")).toString(),
              QStringLiteral("code"));
    EXPECT_EQ(harness.consent.requests.back().categories,
              hwio::mcp::ConsentCategories(hwio::mcp::ConsentCategory::Erase));
    EXPECT_EQ(identity(harness), QString::fromLatin1(identityHex));
    // ADR-0407: an image with records in the identity range is refused before the consent.
    const std::size_t requests = harness.consent.requests.size();
    const std::string storage = file("storage.bin", QByteArray(16, '\x01'));
    auto overwrite = harness.call(
        QStringLiteral("stm32_flash"),
        args({{"path", QString::fromStdString(storage)}, {"address", "0x0803C000"}}), 30s);
    EXPECT_EQ(overwrite.errorCode(), "firmware.out_of_range");
    // write_flash (the second flash-write path) and write_memory to FLASH_OPTR are refused too.
    auto raw = harness.call(QStringLiteral("write_flash"),
                            args({{"address", "0x0803C000"}, {"data_hex", "00000000"}}), 30s);
    EXPECT_EQ(raw.errorCode(), "firmware.out_of_range");
    auto optr = harness.call(QStringLiteral("write_memory"),
                             args({{"address", "0x58004020"}, {"data_hex", "CCFFFF3F"}}), 30s);
    EXPECT_EQ(optr.errorCode(), "target.address_out_of_range");
    EXPECT_EQ(harness.consent.requests.size(), requests);
    EXPECT_EQ(identity(harness), QString::fromLatin1(identityHex));
}

// ADR-0452: the generic STM32WL chip (a STICKER connected as the STM32 chip device) is refused
// too - also the `erase` tool with scope "code", which is a whole-chip erase on such a chip.
TEST_F(StickerTools, GenericStm32wlChipRefusesWholeChipErases) {
    provider().settings().profile = hwio::device::ProfileRegistry::find("stm32");
    Harness harness(provider(), hwio::mcp::Limits{});
    connectGenericChip(harness);
    const std::string bin = file("fw.bin", QByteArray(256, '\x5A'));
    struct Refused {
        const char* tool;
        QJsonObject arguments;
    };
    const Refused refused[] = {
        {"stm32_erase", {}},
        {"stm32_unlock", args({{"confirm", true}})},
        {"stm32_flash", args({{"path", QString::fromStdString(bin)}, {"erase_all", true}})},
        {"erase", {}},
        {"erase", args({{"scope", "code"}})},
        {"erase", args({{"scope", "all"}})},
    };
    for (const Refused& item : refused) {
        auto call = harness.call(QString::fromLatin1(item.tool), item.arguments, 30s);
        EXPECT_EQ(call.errorCode(), "mcp.tool_not_allowed") << item.tool;
        EXPECT_EQ(call.errorMessage(),
                  "Erasing a whole STM32WL chip is only possible in the app or the CLI: on a "
                  "HARDWARIO STICKER it would destroy the serial number and keys.")
            << item.tool;
    }
    EXPECT_TRUE(harness.consent.requests.empty());
    EXPECT_EQ(identity(harness), QString::fromLatin1(identityHex));
    auto flashed = harness.call(QStringLiteral("stm32_flash"),
                                args({{"path", QString::fromStdString(bin)}}), 30s, true);
    EXPECT_FALSE(flashed.isError()) << flashed.errorCode() << " " << flashed.errorDetail();
}

// ADR-0453: `config show` on the debug console - no reply of a console tool or resource contains
// a secret value; the device's other output stays readable.
TEST_F(StickerTools, ConsoleSecretsNeverLeaveOverMcp) {
    Harness harness(provider(), hwio::mcp::Limits{});
    connectSticker(harness);
    auto waited = harness.call(QStringLiteral("wait_for_connection"), args({{"timeout", 20}}), 30s);
    ASSERT_TRUE(waited.structured().value(QStringLiteral("connected")).toBool())
        << allMessages(waited);
    auto shown = harness.call(QStringLiteral("send_command"),
                              args({{"command", "config show"}, {"timeout", 3}}), 30s, true);
    ASSERT_FALSE(shown.isError()) << shown.errorCode() << " " << shown.errorDetail();
    const std::string output = allMessages(shown);
    EXPECT_NE(output.find("config secret-key <redacted>"), std::string::npos) << output;
    EXPECT_NE(output.find("Temperature: 21.5"), std::string::npos) << output;
    EXPECT_NE(output.find("config serial-number 2159018247"), std::string::npos) << output;

    std::vector<PendingCall> replies;
    replies.push_back(shown);
    replies.push_back(harness.call(QStringLiteral("read_terminal"), args({{"lines", 100}})));
    replies.push_back(harness.call(QStringLiteral("read_log"), args({{"lines", 100}})));
    replies.push_back(harness.call(QStringLiteral("read_terminal"),
                                   args({{"lines", 100}, {"pattern", "config"}})));
    replies.push_back(harness.call(QStringLiteral("wait_for_state"),
                                   args({{"pattern", "secret"},
                                         {"source", "terminal"},
                                         {"command", "config show"},
                                         {"timeout", 3}}),
                                   30s));
    replies.push_back(harness.call(QStringLiteral("status")));
    for (const PendingCall& reply : replies) {
        const std::string text = allMessages(reply);
        EXPECT_EQ(text.find(secretKey), std::string::npos) << text;
        EXPECT_EQ(text.find("ffeeddccbbaa99887766554433221100"), std::string::npos) << text;
        EXPECT_EQ(text.find("0102030405060708090a0b0c0d0e0f10"), std::string::npos) << text;
    }
    for (const char* part : {"terminal", "log", "status"}) {
        const QJsonObject resource =
            harness.rpc(QStringLiteral("resources/read"),
                        {{QStringLiteral("uri"),
                          QStringLiteral("hwio://device/%1/%2")
                              .arg(QString::fromLatin1(device), QString::fromLatin1(part))}});
        const std::string text =
            QJsonDocument(resource).toJson(QJsonDocument::Compact).toStdString();
        EXPECT_EQ(text.find(secretKey), std::string::npos) << part << ": " << text;
        EXPECT_EQ(text.find("ffeeddccbbaa99887766554433221100"), std::string::npos) << part;
    }
}

// ADR-0453: commands that set a secret or destroy the identity are not sent; no consent prompt;
// the console shows an audit line; reading a key is sent (its output is redacted).
TEST_F(StickerTools, IdentityCommandsAreNotSent) {
    Harness harness(provider(), hwio::mcp::Limits{});
    connectSticker(harness);
    auto waited = harness.call(QStringLiteral("wait_for_connection"), args({{"timeout", 20}}), 30s);
    ASSERT_TRUE(waited.structured().value(QStringLiteral("connected")).toBool());
    const std::string setter = std::string("config secret-key ") + secretKey;
    for (const std::string& command :
         {setter, std::string("settings erase"), std::string("settings vendor-reset 00"),
          std::string("config serial-number 1"), std::string("nfc clear")}) {
        auto call = harness.call(QStringLiteral("send_command"),
                                 args({{"command", QString::fromStdString(command)}}), 30s);
        EXPECT_EQ(call.errorCode(), "mcp.tool_not_allowed") << command;
        EXPECT_EQ(call.errorMessage(), "This command changes the STICKER's identity or keys. It "
                                       "is only possible in the app or the CLI.")
            << command;
        EXPECT_EQ(allMessages(call).find(secretKey), std::string::npos);
    }
    auto polling = harness.call(QStringLiteral("wait_for_state"),
                                args({{"pattern", "x"}, {"command", "settings factory-reset"}}));
    EXPECT_EQ(polling.errorCode(), "mcp.tool_not_allowed");
    EXPECT_TRUE(harness.consent.requests.empty());
    auto terminal = harness.call(QStringLiteral("read_terminal"), args({{"lines", 200}}));
    const QJsonArray lines = terminal.structured().value(QStringLiteral("lines")).toArray();
    bool audit = false;
    for (const QJsonValue& value : lines) {
        const QJsonObject line = value.toObject();
        const QString text = line.value(QStringLiteral("text")).toString();
        EXPECT_NE(line.value(QStringLiteral("dir")).toString(), QStringLiteral("in"))
            << text.toStdString();
        audit = audit || text.contains(QStringLiteral("send_command failed"));
    }
    EXPECT_TRUE(audit) << QJsonDocument(lines).toJson().toStdString();
    // Reading a key is a normal command.
    auto read = harness.call(QStringLiteral("send_command"),
                             args({{"command", "config secret-key"}, {"timeout", 2}}), 30s);
    EXPECT_FALSE(read.isError()) << read.errorCode() << " " << read.errorDetail();
}

} // namespace
} // namespace hwio::mcp::tools::test
