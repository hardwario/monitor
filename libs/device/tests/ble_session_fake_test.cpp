// BleSession end to end on the scenario-driven fake backend (plan 0011 B4, ADR-0087, ADR-0127):
// a shell command answered with the prompt, and a link drop recovered by auto-reconnect.

#include "fake/fake_ble_api.h"
#include "fake_usb_probe_scanner.h"
#include "hwio/core/error.h"
#include "hwio/device/ble_session.h"
#include "hwio/device/console_line.h"
#include "hwio/device/console_session.h"
#include "hwio/device/profile.h"
#include "hwio/device/session_events.h"
#include "hwio/device/session_registry.h"
#include "hwio/hw/ble/ble_api.h"
#include "hwio/hw/ble/ble_host.h"
#include "session_test_support.h"

#include <QByteArray>
#include <QFile>
#include <QList>
#include <QObject>
#include <QTemporaryDir>
#include <QtTypes>

#include <gtest/gtest.h>

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace {

namespace fs = std::filesystem;
using hwio::device::BleSession;
using hwio::device::ConnectionState;
using hwio::device::ConsoleLine;
using hwio::device::test::waitFor;
using namespace std::chrono_literals;

hwio::ble::BleHost::ApiFactory fake(const char* name) {
    return [file =
                fs::path(HWIO_BLE_SCENARIOS_DIR) / name]() -> std::unique_ptr<hwio::ble::IBleApi> {
        auto scenario = hwio::ble::loadFakeScenario(file);
        return scenario ? std::make_unique<hwio::ble::FakeBleApi>(std::move(*scenario)) : nullptr;
    };
}

using BleSessionOptionsFactory = std::function<hwio::device::BleSessionOptions()>;

class BleSessionFake : public ::testing::Test {
protected:
    [[nodiscard]] hwio::device::RegistryOptions registryOptions() const {
        const fs::path root(m_dir.path().toStdString());
        return {.instanceRoot = root / "instances",
                .lockDirectory = root / "locks",
                .consoleDirectory = root / "console",
                .usbScanner = std::make_shared<hwio::test::FakeUsbProbeScanner>()};
    }

private:
    QTemporaryDir m_dir;
};

TEST_F(BleSessionFake, CommandIsAnsweredBeforeThePrompt) {
    hwio::device::SessionRegistry registry(registryOptions());
    hwio::ble::BleHost host(fake("chester.json"));
    auto session = BleSession::open(registry, host,
                                    {.profile = hwio::device::ProfileRegistry::find("chester"),
                                     .deviceId = "F1:22:33:44:55:66",
                                     .deviceName = "CHESTER-ABC123",
                                     .autoReconnect = false,
                                     .consoleFile = fs::path(),
                                     .consoleLog = nullptr});
    ASSERT_TRUE(session) << session.error().message;
    std::vector<std::string> lines;
    int prompts = 0;
    QObject::connect(session->get(), &BleSession::linesReceived, session->get(),
                     [&lines](const QList<ConsoleLine>& received) {
                         for (const ConsoleLine& line : received) {
                             lines.push_back(line.text);
                         }
                     });
    QObject::connect(session->get(), &BleSession::promptSeen, session->get(),
                     [&prompts] { ++prompts; });
    ASSERT_TRUE(hwio::device::waitUntilConnected(**session, 5s));
    ASSERT_TRUE((*session)->sendLine("version")); // chester.json: no prompt on connect (H5)
    ASSERT_TRUE(waitFor([&prompts] { return prompts == 1; }));
    EXPECT_EQ(lines, (std::vector<std::string>{"version", "Firmware version: v3.1.0"}));
    EXPECT_EQ((*session)->log().lastSeq(), 2U);
}

// Plan 0044 (ADR-0333): a remote audit marker in order with the lines and in the console file; the
// echo of a remote command carries LineSource::Remote.
TEST_F(BleSessionFake, RemoteEventsAndRemoteCommands) {
    hwio::device::SessionRegistry registry(registryOptions());
    hwio::ble::BleHost host(fake("chester.json"));
    const fs::path file = fs::path(registryOptions().consoleDirectory) / "remote.log";
    auto session = BleSession::open(registry, host,
                                    {.profile = hwio::device::ProfileRegistry::find("chester"),
                                     .deviceId = "F1:22:33:44:55:66",
                                     .deviceName = "CHESTER-ABC123",
                                     .autoReconnect = false,
                                     .consoleFile = file,
                                     .consoleLog = nullptr});
    ASSERT_TRUE(session) << session.error().message;
    std::vector<ConsoleLine> lines;
    QObject::connect(session->get(), &BleSession::linesReceived, session->get(),
                     [&lines](const QList<ConsoleLine>& received) {
                         lines.insert(lines.end(), received.begin(), received.end());
                     });
    ASSERT_TRUE(hwio::device::waitUntilConnected(**session, 5s));
    ASSERT_TRUE((*session)->recordRemoteEvent("Remote: participant allowed"));
    ASSERT_TRUE((*session)->sendRemoteLine("version"));
    ASSERT_TRUE(waitFor([&lines] { return lines.size() >= 3; }));
    EXPECT_EQ(lines[0].dir, hwio::device::Direction::Marker);
    EXPECT_EQ(lines[0].source, hwio::device::LineSource::Remote);
    EXPECT_EQ(lines[1].text, "version");
    EXPECT_EQ(lines[1].source, hwio::device::LineSource::Remote);
    EXPECT_EQ(lines[2].source, hwio::device::LineSource::Local);
    (*session)->close();
    session->reset();
    // The BLE thread closes the link (and flushes the file) after close() returned.
    const auto fileText = [&file] {
        QFile written(QString::fromStdString(file.string()));
        return written.open(QIODevice::ReadOnly) ? written.readAll() : QByteArray();
    };
    EXPECT_TRUE(waitFor([&] { return fileText().contains(" @ Remote: participant allowed"); }))
        << fileText().toStdString();
}

// close() returns at once; the same device opens again right away (plan 0011 decisions).
TEST_F(BleSessionFake, CloseAndReopenAtOnce) {
    hwio::device::SessionRegistry registry(registryOptions());
    hwio::ble::BleHost host(fake("chester.json"));
    const BleSessionOptionsFactory make = [] {
        return hwio::device::BleSessionOptions{.profile =
                                                   hwio::device::ProfileRegistry::find("chester"),
                                               .deviceId = "F1:22:33:44:55:66",
                                               .deviceName = "CHESTER-ABC123",
                                               .autoReconnect = false,
                                               .consoleFile = std::nullopt,
                                               .consoleLog = nullptr};
    };
    for (int round = 0; round < 3; ++round) {
        auto session = BleSession::open(registry, host, make());
        ASSERT_TRUE(session) << session.error().message;
        ASSERT_TRUE(hwio::device::waitUntilConnected(**session, 5s)) << round;
        int prompts = 0;
        QObject::connect(session->get(), &BleSession::promptSeen, session->get(),
                         [&prompts] { ++prompts; });
        ASSERT_TRUE((*session)->sendLine("version"));
        ASSERT_TRUE(waitFor([&prompts] { return prompts >= 1; }));
        session->reset(); // close() without waiting, then destruction
    }
    host.stop();
}

// Review B2: the adapter turns off while the session is Disconnected with auto-reconnect: the
// background scan fails with ble.adapter_off and the session stops (Q9) instead of spinning.
TEST_F(BleSessionFake, AdapterOffWhileReconnectingStops) {
    hwio::device::SessionRegistry registry(registryOptions());
    hwio::ble::BleHost host(fake("adapter_off_after_drop.json"));
    auto session = BleSession::open(registry, host,
                                    {.profile = hwio::device::ProfileRegistry::find("chester"),
                                     .deviceId = "F1:22:33:44:55:66",
                                     .deviceName = "",
                                     .autoReconnect = true,
                                     .consoleFile = fs::path(),
                                     .consoleLog = nullptr});
    ASSERT_TRUE(session) << session.error().message;
    std::vector<hwio::device::ConnectionEvent> events;
    QObject::connect(
        session->get(), &BleSession::connectionChanged, session->get(),
        [&events](const hwio::device::ConnectionEvent& event) { events.push_back(event); });
    ASSERT_TRUE(waitFor(
        [&events] { return !events.empty() && events.back().state == ConnectionState::Stopped; },
        15s));
    ASSERT_GE(events.size(), 3U);
    EXPECT_EQ(events.at(events.size() - 2).state, ConnectionState::Disconnected);
    EXPECT_EQ(events.back().error.value_or(hwio::Error{}).code, hwio::ErrorCode::BleAdapterOff);
}

TEST_F(BleSessionFake, DropIsRecoveredWithAutoReconnect) {
    hwio::device::SessionRegistry registry(registryOptions());
    hwio::ble::BleHost host(fake("drop.json"));
    auto session = BleSession::open(registry, host,
                                    {.profile = hwio::device::ProfileRegistry::find("chester"),
                                     .deviceId = "F1:22:33:44:55:66",
                                     .deviceName = "",
                                     .autoReconnect = true,
                                     .consoleFile = fs::path(),
                                     .consoleLog = nullptr});
    ASSERT_TRUE(session) << session.error().message;
    std::vector<ConnectionState> states;
    QObject::connect(
        session->get(), &BleSession::connectionChanged, session->get(),
        [&states](const hwio::device::ConnectionEvent& event) { states.push_back(event.state); });
    ASSERT_TRUE(waitFor(
        [&states] { return states.size() >= 4 && states.back() == ConnectionState::Connected; },
        15s));
    // An automatic attempt does not report Connecting (as DeviceSession).
    EXPECT_EQ(states, (std::vector<ConnectionState>{
                          ConnectionState::Connecting, ConnectionState::Connected,
                          ConnectionState::Disconnected, ConnectionState::Connected}));
    EXPECT_TRUE((*session)->rssi().has_value());
}

} // namespace

namespace {

// ADR-0156 (M6): the default console file of a BLE session goes into consoleFileDir.
TEST_F(BleSessionFake, ConsoleFileDir) {
    hwio::device::SessionRegistry registry(registryOptions());
    hwio::ble::BleHost host(fake("chester.json"));
    const fs::path dir = registryOptions().instanceRoot.parent_path() / "mcp-console";
    fs::create_directories(dir);
    auto session = BleSession::open(registry, host,
                                    {.profile = hwio::device::ProfileRegistry::find("chester"),
                                     .deviceId = "F1:22:33:44:55:66",
                                     .deviceName = "CHESTER-ABC123",
                                     .autoReconnect = false,
                                     .consoleFile = std::nullopt,
                                     .consoleLog = nullptr,
                                     .consoleFileDir = dir});
    ASSERT_TRUE(session) << session.error().message;
    ASSERT_TRUE(hwio::device::waitUntilConnected(**session, 5s));
    ASSERT_TRUE(waitFor([&session] { return !(*session)->consoleFile().empty(); }));
    EXPECT_EQ((*session)->consoleFile().parent_path(), dir);
    EXPECT_TRUE((*session)->consoleFile().filename().string().starts_with("chester-ble-"));
}

} // namespace

namespace {

// Plan 0069 F1b (ADR-0471): an unpaired device whose own-agent passkey request the session owner
// answers (passkey.json expects 123456, passkey_wrong.json 654321); nullopt = no answer handler.
struct PasskeyRun {
    int requests = 0;
    std::optional<hwio::device::ConnectionEvent> end;
};

PasskeyRun connectWithPasskey(hwio::device::SessionRegistry& registry, const char* scenarioName,
                              std::optional<std::optional<std::uint32_t>> answer) {
    hwio::ble::BleHost host(fake(scenarioName));
    auto session = BleSession::open(registry, host,
                                    {.profile = hwio::device::ProfileRegistry::find("chester"),
                                     .deviceId = "F1:22:33:44:55:66",
                                     .deviceName = "CHESTER-ABC123",
                                     .autoReconnect = false,
                                     .consoleFile = fs::path(),
                                     .consoleLog = nullptr});
    EXPECT_TRUE(session);
    PasskeyRun run;
    if (!session) {
        return run;
    }
    BleSession& ble = **session;
    if (answer) {
        QObject::connect(&ble, &BleSession::passkeyRequested, &ble,
                         [&run, &ble, value = *answer](quint64 request) {
                             ++run.requests;
                             EXPECT_TRUE(ble.providePasskey(request, value));
                         });
    }
    QObject::connect(&ble, &BleSession::connectionChanged, &ble,
                     [&run](const hwio::device::ConnectionEvent& event) {
                         if (event.state == ConnectionState::Connected ||
                             event.state == ConnectionState::Stopped) {
                             run.end = event;
                         }
                     });
    EXPECT_TRUE(waitFor([&run] { return run.end.has_value(); }, 10s));
    ble.close();
    return run;
}

} // namespace

TEST_F(BleSessionFake, PasskeyRequestIsAnsweredAndConnects) {
    hwio::device::SessionRegistry registry(registryOptions());
    const PasskeyRun run =
        connectWithPasskey(registry, "passkey.json", std::optional<std::uint32_t>(123456U));
    EXPECT_EQ(run.requests, 1);
    ASSERT_TRUE(run.end);
    EXPECT_EQ(run.end.value_or(hwio::device::ConnectionEvent{}).state, ConnectionState::Connected);
}

TEST_F(BleSessionFake, WrongPasskeyStopsWithPairingFailed) {
    hwio::device::SessionRegistry registry(registryOptions());
    const PasskeyRun run =
        connectWithPasskey(registry, "passkey_wrong.json", std::optional<std::uint32_t>(123456U));
    ASSERT_TRUE(run.end && run.end->error);
    const hwio::device::ConnectionEvent end = run.end.value_or(hwio::device::ConnectionEvent{});
    const hwio::Error error = end.error.value_or(hwio::Error{});
    EXPECT_EQ(end.state, ConnectionState::Stopped);
    EXPECT_EQ(error.code, hwio::ErrorCode::BlePairingFailed);
    EXPECT_EQ(error.messageEn, "Pairing with CHESTER-ABC123 failed.");
    EXPECT_EQ(error.causeEn, "The passkey was wrong or the device rejected the pairing.");
}

// Nobody connected to passkeyRequested (e.g. `ble info save`): the request is cancelled at once.
TEST_F(BleSessionFake, UnhandledPasskeyRequestIsCancelledAtOnce) {
    hwio::device::SessionRegistry registry(registryOptions());
    const auto started = std::chrono::steady_clock::now();
    const PasskeyRun run = connectWithPasskey(registry, "passkey.json", std::nullopt);
    ASSERT_TRUE(run.end && run.end->error);
    const hwio::Error error =
        run.end.value_or(hwio::device::ConnectionEvent{}).error.value_or(hwio::Error{});
    EXPECT_EQ(error.code, hwio::ErrorCode::BlePairingFailed);
    EXPECT_EQ(error.causeEn, "Pairing was cancelled.");
    EXPECT_LT(std::chrono::steady_clock::now() - started, 5s);
}
