// Plan 0058 B2 / B3 (ADR-0409, ADR-0452, ADR-0453) on real DeviceSessions with the fake J-Link
// library's STM32WL model: the STICKER J-Link target (`sticker` profile, target `app`) and the
// generic STM32WL chip through the existing tools - flash and the firmware-only erase work with
// consent; every whole-chip erase, unlock and "erase all first" is refused with
// mcp.tool_not_allowed before any consent prompt and without touching the chip (its identity bytes
// read back unchanged). On the STICKER debug console no reply of any console tool or resource
// contains a secret, and commands that set secrets or destroy the identity are not sent.

#include "http_fixture.h"
#include "hwio/device/profile.h"
#include "hwio/firmware/firmware_cache.h"
#include "hwio/firmware/firmware_catalog.h"
#include "hwio/mcp/consent.h"
#include "hwio/mcp/limits.h"
#include "session_provider.h"
#include "tools_test_support.h"

#include <QByteArray>
#include <QCryptographicHash>
#include <QFile>
#include <QIODevice>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QString>
#include <QStringLiteral>
#include <QUrl>
#include <QtContainerFwd>
#include <QtEnvironmentVariables>

#include <gtest/gtest.h>

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace hwio::mcp::tools::test {
namespace {

using namespace std::chrono_literals;

constexpr const char* device = "jlink:801000001";
// The identity bytes in `storage` (no real key), the start of the code, and a secret key printed
// by `config show`.
constexpr const char* identityHex = "5354494b4552000102030405060708ff";
constexpr const char* codeHex = "0102030405060708";
constexpr const char* secretKey = "00112233445566778899aabbccddeeff";

// `readLog`: the fake J-Link's log of memory reads (ADR-0458 tests: nothing was read).
QByteArray stickerScenario(const QString& readLog, int rdp = 0) {
    return QStringLiteral(R"({"readLog": "%4", "probes": [{"serialNumber": 801000001,
        "product": "Test Probe", "chip": {"family": "stm32wl", "rdp": %1,
                 "memory": [{"address": 134463488, "hex": "%2"},
                            {"address": 134217728, "hex": "%5"}]},
        "rtt": {"responses": {
            "config show": "config serial-number 2159018247\nconfig secret-key %3\nconfig claim-token ffeeddccbbaa99887766554433221100\nconfig lrw-appskey 0102030405060708090a0b0c0d0e0f10\nTemperature: 21.5\n"}}}]})")
        .arg(rdp)
        .arg(QString::fromLatin1(identityHex), QString::fromLatin1(secretKey), readLog,
             QString::fromLatin1(codeHex))
        .toUtf8();
}

class StickerTools : public ::testing::Test {
protected:
    void SetUp() override {
        provider().settings().profile = hwio::device::ProfileRegistry::find("sticker");
        provider().scenario(stickerScenario(readLogPath()));
    }

    // generic_string: the path goes into JSON, where a Windows backslash would be an escape.
    [[nodiscard]] QString readLogPath() {
        return QString::fromStdString((provider().root() / "reads.txt").generic_string());
    }

    // The memory reads the fake J-Link saw that overlap [start, end).
    [[nodiscard]] std::vector<std::string> readsOverlapping(std::uint64_t start,
                                                            std::uint64_t end) {
        std::vector<std::string> found;
        QFile log(readLogPath());
        if (!log.open(QIODevice::ReadOnly)) {
            return found;
        }
        for (const QByteArray& line : log.readAll().split('\n')) {
            const QList<QByteArray> parts = line.split(' ');
            if (parts.size() != 3) {
                continue;
            }
            bool ok = false;
            const std::uint64_t address = parts.at(1).mid(2).toULongLong(&ok, 16);
            const std::uint64_t count = parts.at(2).toULongLong();
            const std::uint64_t bytes = parts.at(0) == "ReadMemU32" ? count * 4 : count;
            if (ok && address < end && address + bytes > start) {
                found.push_back(line.toStdString());
            }
        }
        return found;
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

    // The first 8 bytes of the code (an erase would change them; `storage` is not readable over
    // MCP, ADR-0458 - libs/device/tests/sticker_jlink_test.cpp checks that it is kept).
    static QString code(Harness& harness) {
        auto read = harness.call(QStringLiteral("read_memory"),
                                 args({{"address", "0x08000000"}, {"length", 8}}), 30s);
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
    ASSERT_EQ(code(harness), QString::fromLatin1(codeHex));
    const std::string bin = file("fw.bin", QByteArray(1024, '\x5A'));
    struct Refused {
        const char* tool;
        QJsonObject arguments;
    };
    const std::array refused{
        Refused{.tool = "stm32_erase", .arguments = {}},
        Refused{.tool = "stm32_unlock", .arguments = args({{"confirm", true}})},
        Refused{.tool = "stm32_flash",
                .arguments = args({{"path", QString::fromStdString(bin)}, {"erase_all", true}})},
        Refused{.tool = "erase", .arguments = args({{"scope", "all"}})},
    };
    for (const Refused& item : refused) {
        auto call = harness.call(QString::fromLatin1(item.tool), item.arguments, 30s);
        EXPECT_EQ(call.errorCode(), "mcp.tool_not_allowed") << item.tool;
        EXPECT_EQ(call.errorMessage(),
                  "Erasing a STICKER's identity is only possible in the app or the CLI.")
            << item.tool;
    }
    EXPECT_TRUE(harness.consent.requests.empty());
    EXPECT_EQ(code(harness), QString::fromLatin1(codeHex));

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
    const std::array refused{
        Refused{.tool = "stm32_erase", .arguments = {}},
        Refused{.tool = "stm32_unlock", .arguments = args({{"confirm", true}})},
        Refused{.tool = "stm32_flash",
                .arguments = args({{"path", QString::fromStdString(bin)}, {"erase_all", true}})},
        Refused{.tool = "erase", .arguments = {}},
        Refused{.tool = "erase", .arguments = args({{"scope", "code"}})},
        Refused{.tool = "erase", .arguments = args({{"scope", "all"}})},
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
    EXPECT_EQ(code(harness), QString::fromLatin1(codeHex));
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
    for (const auto& value : lines) {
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

// ADR-0458: no MCP tool reads or saves the STICKER's `storage` (its keys) - on the STICKER target
// and on the generic STM32WLE5 chip, inline and to a file, fully or partly overlapping, also
// through the flash's boot alias at 0x00000000; the chip is not read at all. Next to it is fine.
TEST_F(StickerTools, StorageIsNeverReadOverMcp) {
    constexpr std::uint64_t storageStart = 0x0803C000;
    constexpr std::uint64_t storageEnd = 0x08040000;
    constexpr std::uint64_t aliasStart = 0x0003C000;
    constexpr std::uint64_t aliasEnd = 0x00040000;
    for (const char* profile : {"sticker", "stm32"}) {
        provider().settings().profile = hwio::device::ProfileRegistry::find(profile);
        Harness harness(provider(), hwio::mcp::Limits{});
        if (std::string_view(profile) == "sticker") {
            connectSticker(harness);
        } else {
            connectGenericChip(harness);
        }
        const std::array refused{
            args({{"address", "0x0803C000"}, {"length", 16}}),
            args({{"address", "0x0803BFF0"}, {"length", 32}}),
            args({{"address", "0x0803FFFC"}, {"length", 4}, {"width", 32}}),
            args({{"address", "0x0003C000"}, {"length", 16}}),
            args({{"address", "0x0803C000"}, {"length", 4096}, {"to_file", "storage.bin"}}),
            args({{"address", "0x08000000"}, {"length", 0x40000}, {"to_file", "flash.bin"}}),
        };
        for (const QJsonObject& arguments : refused) {
            auto read = harness.call(QStringLiteral("read_memory"), arguments, 30s);
            EXPECT_EQ(read.errorCode(), "mcp.tool_not_allowed")
                << profile << " " << QJsonDocument(arguments).toJson().toStdString();
            EXPECT_EQ(read.errorMessage(), "This memory area of a HARDWARIO STICKER holds its "
                                           "keys. It can only be read in the app or the CLI.");
            EXPECT_EQ(allMessages(read).find(identityHex), std::string::npos);
        }
        EXPECT_TRUE(harness.consent.requests.empty());
        EXPECT_TRUE(readsOverlapping(storageStart, storageEnd).empty()) << profile;
        EXPECT_TRUE(readsOverlapping(aliasStart, aliasEnd).empty()) << profile;
        // Adjacent but outside: readable.
        auto before = harness.call(QStringLiteral("read_memory"),
                                   args({{"address", "0x0803BFF0"}, {"length", 16}}), 30s);
        EXPECT_FALSE(before.isError()) << profile << " " << before.errorCode();
        auto pib = harness.call(QStringLiteral("read_uicr"), {}, 30s); // address 0 on STM32
        EXPECT_NE(pib.errorCode(), "mcp.tool_not_allowed") << profile;
        EXPECT_TRUE(readsOverlapping(storageStart, storageEnd).empty()) << profile;
        auto disconnected = harness.call(QStringLiteral("disconnect"), args({{"device", device}}));
        EXPECT_FALSE(disconnected.isError()) << disconnected.errorCode();
    }
}

// ADR-0458: an STM32L0 chip keeps its reads (no mcpUnreadable ranges).
TEST_F(StickerTools, Stm32l0ReadsAreUnchanged) {
    provider().settings().profile = hwio::device::ProfileRegistry::find("stm32");
    provider().scenario(R"({"probes": [{"serialNumber": 801000001, "product": "Test Probe",
        "chip": {"family": "stm32l0", "devId": 1095, "flashKib": 192, "eepromBytes": 6144}}]})");
    Harness harness(provider(), hwio::mcp::Limits{});
    auto call = harness.call(
        QStringLiteral("connect"),
        args({{"device", device}, {"profile", "stm32"}, {"target", "stm32l0-cat5-192k"}}));
    ASSERT_FALSE(call.isError()) << call.errorCode() << " " << call.errorDetail();
    auto read = harness.call(QStringLiteral("read_memory"),
                             args({{"address", "0x0802FFF0"}, {"length", 16}}), 30s);
    EXPECT_FALSE(read.isError()) << read.errorCode() << " " << read.errorDetail();
    EXPECT_TRUE(hwio::device::findTarget(*hwio::device::ProfileRegistry::find("chester"), "app")
                    ->mcpUnreadable.empty());
}

// ADR-0409: `flash` without a source flashes the target's prepared firmware (STICKER 2.0.0),
// downloaded through the designated download and cache (here from a local HTTP fixture, the
// test-only HWIO_DESIGNATED_URL / _SHA256), with the flash consent naming it.
TEST_F(StickerTools, FlashWithoutASourceUsesThePreparedFirmware) {
    hwio::firmware::test::HttpFixture http;
    ASSERT_TRUE(http.listening());
    const QByteArray hex = QByteArrayLiteral(":020000040800F2\n:0400000001020304F2\n:00000001FF\n");
    http.set(QStringLiteral("/chester/sticker.hex"),
             hwio::firmware::test::HttpFixture::Response::ok(hex));
    qputenv("HWIO_DESIGNATED_URL", (http.baseUrl() + QStringLiteral("/sticker.hex")).toUtf8());
    qputenv("HWIO_DESIGNATED_SHA256",
            QCryptographicHash::hash(hex, QCryptographicHash::Sha256).toHex());
    hwio::firmware::FirmwareCache cache(provider().root() / "cache");
    hwio::firmware::FirmwareCatalog catalog(
        hwio::firmware::CatalogOptions{
            .baseUrl = QUrl(http.baseUrl()), .transferTimeout = 5s, .maxBodyBytes = 1024ULL * 1024},
        &cache);
    {
        Harness harness(provider(), hwio::mcp::Limits{}, &catalog);
        connectSticker(harness);
        auto flash = harness.call(QStringLiteral("flash"), {}, 60s, true);
        ASSERT_FALSE(flash.isError()) << flash.errorCode() << " " << flash.errorDetail();
        EXPECT_EQ(flash.structured().value(QStringLiteral("prepared")).toString(),
                  QStringLiteral("STICKER 2.0.0"));
        EXPECT_EQ(flash.structured().value(QStringLiteral("hint")).toString(),
                  QStringLiteral("disconnectProbe"));
        ASSERT_EQ(harness.consent.requests.size(), 1U);
        EXPECT_EQ(harness.consent.requests[0].categories,
                  hwio::mcp::ConsentCategories(hwio::mcp::ConsentCategory::Flash));
        EXPECT_EQ(
            harness.consent.requests[0].details.value(QStringLiteral("firmware_name")).toString(),
            QStringLiteral("STICKER"));
        EXPECT_EQ(code(harness), QStringLiteral("01020304") + QString::fromLatin1(codeHex).mid(8));
        // Cached: the second flash does not download again.
        auto again = harness.call(QStringLiteral("flash"), {}, 60s, true);
        EXPECT_FALSE(again.isError()) << again.errorCode() << " " << again.errorDetail();
        EXPECT_EQ(http.requests(QStringLiteral("/chester/sticker.hex")), 1);
        // Two sources are still an invalid call.
        auto both = harness.call(QStringLiteral("flash"),
                                 args({{"path", "/a.hex"}, {"catalog_id", QString(32, u'a')}}));
        EXPECT_EQ(both.rpcError(), -32602);
        auto disconnected = harness.call(QStringLiteral("disconnect"), args({{"device", device}}));
        EXPECT_FALSE(disconnected.isError()) << disconnected.errorCode();
    }
    {
        // A target without a prepared firmware (the generic chip) needs a source.
        provider().settings().profile = hwio::device::ProfileRegistry::find("stm32");
        Harness generic(provider(), hwio::mcp::Limits{}, &catalog);
        connectGenericChip(generic);
        auto none = generic.call(QStringLiteral("flash"), {}, 30s);
        EXPECT_EQ(none.errorCode(), "usage.invalid_argument");
        EXPECT_TRUE(generic.consent.requests.empty());
    }
    qunsetenv("HWIO_DESIGNATED_URL");
    qunsetenv("HWIO_DESIGNATED_SHA256");
}

} // namespace
} // namespace hwio::mcp::tools::test
