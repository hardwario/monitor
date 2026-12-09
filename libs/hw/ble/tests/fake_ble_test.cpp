// FakeBleApi (ADR-0087, ADR-0127) through BleHost and BleScanner with the shared scenarios
// (tests/ble_scenarios): scenario loading, scan rows (de-duplication by id, the 256-device bound,
// RSSI order, --all), adapter states, a scripted shell session, pairing, thread checks.

#include "fake/fake_ble_api.h"
#include "hwio/core/error.h"
#include "hwio/core/result.h"
#include "hwio/hw/ble/ble_api.h"
#include "hwio/hw/ble/ble_host.h"
#include "hwio/hw/ble/ble_scanner.h"
#include "hwio/hw/ble/link_handler.h"
#include "hwio/hw/ble/types.h"
#include "mock_ble_api.h"

#include <QList>
#include <QObject>

#include <gtest/gtest.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <variant>
#include <vector>

namespace {

using hwio::ErrorCode;
using hwio::ble::BleHost;
using hwio::ble::BleScanner;
using hwio::ble::FakeBleApi;
using hwio::ble::ScanOptions;
using hwio::ble::test::runUntil;
using namespace std::chrono_literals;

std::filesystem::path scenario(const char* name) {
    return std::filesystem::path(HWIO_BLE_SCENARIOS_DIR) / name;
}

BleHost::ApiFactory fakeFactory(const char* name) {
    return [file = scenario(name)]() -> std::unique_ptr<hwio::ble::IBleApi> {
        auto loaded = hwio::ble::loadFakeScenario(file);
        if (!loaded) {
            return nullptr;
        }
        return std::make_unique<FakeBleApi>(std::move(*loaded));
    };
}

hwio::ble::ProfileMatcher chesterMatcher() {
    return [](const hwio::ble::Advertisement& advertisement) {
        return advertisement.name.find("CHESTER") != std::string::npos ? std::string("chester")
                                                                       : std::string();
    };
}

struct ScanResult {
    std::vector<hwio::ble::BleDeviceInfo> devices;
    std::optional<hwio::Error> error;
    bool finished = false;
    int signalCount = 0;
};

ScanResult scan(const char* name, bool all, std::chrono::milliseconds duration = 300ms) {
    BleHost host(fakeFactory(name));
    BleScanner scanner(host);
    ScanResult result;
    QObject::connect(&scanner, &BleScanner::devicesChanged, &scanner,
                     [&result](const QList<hwio::ble::BleDeviceInfo>&) { ++result.signalCount; });
    QObject::connect(&scanner, &BleScanner::finished, &scanner,
                     [&result](const std::optional<hwio::Error>& error) {
                         result.finished = true;
                         result.error = error;
                     });
    EXPECT_TRUE(
        scanner.start(ScanOptions{.duration = duration, .matcher = chesterMatcher(), .all = all}));
    EXPECT_TRUE(runUntil([&result] { return result.finished; }));
    result.devices = scanner.devices();
    return result;
}

TEST(FakeScenario, LoadsDevicesAndGenerated) {
    const auto chester = hwio::ble::loadFakeScenario(scenario("chester.json"));
    ASSERT_TRUE(chester.has_value());
    ASSERT_EQ(chester->devices.size(), 4U);
    EXPECT_EQ(chester->devices[0].responses.at("version"), "Firmware version: v3.1.0\n");
    const auto many = hwio::ble::loadFakeScenario(scenario("many.json"));
    ASSERT_TRUE(many.has_value());
    EXPECT_EQ(many->devices.size(), 300U);
    EXPECT_FALSE(hwio::ble::loadFakeScenario(scenario("missing.json")).has_value());
}

TEST(BleScanner, ProfileMatchesSortedByRssi) {
    const ScanResult result = scan("chester.json", false);
    EXPECT_FALSE(result.error.has_value());
    ASSERT_EQ(result.devices.size(), 2U);
    EXPECT_EQ(result.devices[0].name, "CHESTER-ABC123");
    EXPECT_EQ(result.devices[0].rssi, -58);
    EXPECT_EQ(result.devices[0].profileId, "chester");
    EXPECT_TRUE(result.devices[0].nusAdvertised);
    EXPECT_EQ(result.devices[1].id, "C0:11:22:33:44:55");
    EXPECT_GE(result.signalCount, 1);
}

// HIL 2026-11-03 H14: an advertisement with RSSI 0 (unknown) keeps the measured value, and
// devices without one sort after all others.
TEST(BleScanner, UnknownRssiKeepsTheLastValueAndSortsLast) {
    const ScanResult result = scan("rssi_unknown.json", false);
    ASSERT_EQ(result.devices.size(), 3U);
    EXPECT_EQ(result.devices[0].name, "CHESTER-NEAR");
    EXPECT_EQ(result.devices[0].rssi, -50);
    EXPECT_EQ(result.devices[1].name, "CHESTER-FLICKER");
    EXPECT_EQ(result.devices[1].rssi, -60);
    EXPECT_EQ(result.devices[2].name, "CHESTER-UNKNOWN");
    EXPECT_EQ(result.devices[2].rssi, 0);
}

TEST(BleScanner, AllKeepsDevicesWithoutAProfile) {
    const ScanResult result = scan("chester.json", true);
    ASSERT_EQ(result.devices.size(), 4U);
    EXPECT_EQ(result.devices[0].name, "Phone"); // the strongest signal first
    EXPECT_TRUE(result.devices[0].profileId.empty());
    EXPECT_FALSE(result.devices[0].nusAdvertised);
}

TEST(BleScanner, DevicesWithEqualNamesAreKeptApart) {
    const ScanResult result = scan("same_names.json", false);
    ASSERT_EQ(result.devices.size(), 2U); // legacy bug: de-duplicated by name
    EXPECT_NE(result.devices[0].id, result.devices[1].id);
}

// ADR-0183 (review L-19): an advertised name cannot forge lines or drive a terminal.
TEST(BleScanner, AdvertisedNamesAreSanitised) {
    const ScanResult result = scan("hostile_name.json", false);
    ASSERT_EQ(result.devices.size(), 1U);
    EXPECT_EQ(result.devices[0].name, "CHESTER-EVILfake line\xEF\xBF\xBD"
                                      "2J");
}

TEST(BleScanner, ListIsBounded) {
    const ScanResult result = scan("many.json", false);
    EXPECT_EQ(result.devices.size(), BleScanner::maxDevices);
    for (std::size_t i = 1; i < result.devices.size(); ++i) {
        EXPECT_GE(result.devices[i - 1].rssiSmoothed, result.devices[i].rssiSmoothed);
    }
}

// Plan 0033 (ADR-0235): the time-based EMA with a fake clock (the advertisements' times).
TEST(BleScanner, RssiSmoothingIsATimeBasedMovingAverage) {
    using hwio::ble::smoothRssi;
    // No time passed: unchanged; one time constant: 1 - 1/e of the way; long after: the sample.
    EXPECT_DOUBLE_EQ(smoothRssi(-60.0, -80, 0ns), -60.0);
    EXPECT_NEAR(smoothRssi(-60.0, -80, BleScanner::rssiTimeConstant), -60.0 - (20.0 * 0.6321206),
                1e-6);
    EXPECT_NEAR(smoothRssi(-60.0, -80, 60s), -80.0, 1e-6);
    // A clock that steps back counts as no time.
    EXPECT_DOUBLE_EQ(smoothRssi(-60.0, -80, -1s), -60.0);
    // Three samples 1 s apart from -50 towards -80.
    double smoothed = -50.0;
    for (int i = 0; i < 3; ++i) {
        smoothed = smoothRssi(smoothed, -80, 1s);
    }
    EXPECT_NEAR(smoothed, -50.0 - (30.0 * (1.0 - std::exp(-1.0))), 1e-6);
}

// Plan 0033 (ADR-0235): noisy advertisements are averaged; the order follows the average and the
// last value stays available (CLI JSON rssiLast).
TEST(BleScanner, NoisyRssiIsSmoothedAndSortedByTheAverage) {
    const ScanResult result = scan("noisy.json", false, 600ms);
    ASSERT_EQ(result.devices.size(), 30U);
    for (std::size_t i = 1; i < result.devices.size(); ++i) {
        EXPECT_GE(result.devices[i - 1].rssiSmoothed, result.devices[i].rssiSmoothed);
    }
    for (const hwio::ble::BleDeviceInfo& device : result.devices) {
        EXPECT_LT(device.rssiSmoothed, 0.0);
        EXPECT_NE(device.rssi, 0);
        if (device.name == "CHESTER-NOISY-A") {
            EXPECT_GE(device.rssiSmoothed, -70.0);
            EXPECT_LE(device.rssiSmoothed, -50.0);
        }
    }
}

TEST(BleScanner, AdapterProblemsEndTheScan) {
    for (const auto& [file, code] :
         {std::pair{"adapter_off.json", ErrorCode::BleAdapterOff},
          std::pair{"no_adapter.json", ErrorCode::BleAdapterNotFound},
          std::pair{"permission_denied.json", ErrorCode::BlePermissionDenied},
          std::pair{"stack_unavailable.json", ErrorCode::BleStackUnavailable}}) {
        const ScanResult result = scan(file, false);
        ASSERT_TRUE(result.error.has_value()) << file;
        EXPECT_EQ(result.error.value_or(hwio::Error{}).code, code) << file;
        EXPECT_TRUE(result.devices.empty());
    }
}

TEST(BleScanner, DiscoveryErrorWithoutAnyLink) {
    // Legacy bug: the discovery error handler dereferenced a controller that did not exist.
    const ScanResult result = scan("scan_error.json", false);
    ASSERT_TRUE(result.error.has_value());
    EXPECT_EQ(result.error.value_or(hwio::Error{}).code, ErrorCode::BleStackUnavailable);
}

TEST(BleScanner, NamesAreCutAtACharacterBoundary) {
    EXPECT_EQ(hwio::ble::truncateUtf8("CHESTER", 64), "CHESTER");
    // "č" is two bytes: cutting inside it drops it.
    EXPECT_EQ(hwio::ble::truncateUtf8(std::string("ab\xc4\x8d"), 3), "ab");
    EXPECT_EQ(hwio::ble::truncateUtf8(std::string(100, 'x'), 64).size(), 64U);
}

// A thread-safe text log of a link handler.
struct SharedLog {
    std::mutex mutex;
    std::vector<std::string> events;
    std::string data;
    std::string downDetail;
    bool closed = false;
};

class LogHandler : public hwio::ble::ILinkHandler {
public:
    explicit LogHandler(std::shared_ptr<SharedLog> log) : m_log(std::move(log)) {}
    void onConnecting(bool /*automatic*/) override { add("connecting"); }
    void onPairingPrompt() override { add("prompt"); }
    void onReady(hwio::ble::LinkReady ready) override { add("ready " + std::to_string(ready.mtu)); }
    void onData(std::span<const std::byte> data) override {
        const std::scoped_lock lock(m_log->mutex);
        for (const std::byte b : data) {
            m_log->data.push_back(static_cast<char>(b));
        }
    }
    void onLineWritten(std::string line) override { add("written " + line); }
    void onLineRejected(std::string line, hwio::Error /*error*/) override {
        add("rejected " + line);
    }
    void onDown(hwio::Error error) override {
        {
            const std::scoped_lock lock(m_log->mutex);
            m_log->downDetail = error.detail;
        }
        add("down " + std::string(hwio::idOf(error.code)));
    }
    void onPasskeyRequested(std::uint64_t /*request*/) override { add("passkey requested"); }
    void onPasskeyCancelled(std::uint64_t /*request*/) override { add("passkey cancelled"); }
    void onPairingFinished(hwio::Status status, bool alreadyPaired) override {
        add(std::string("paired ") + (status ? "ok" : "fail") + (alreadyPaired ? " already" : ""));
    }
    void onFlush() override {}
    void onClosed() override {
        const std::scoped_lock lock(m_log->mutex);
        m_log->closed = true;
    }

private:
    void add(std::string event) {
        const std::scoped_lock lock(m_log->mutex);
        m_log->events.push_back(std::move(event));
    }
    std::shared_ptr<SharedLog> m_log;
};

bool hasEvent(SharedLog& log, const std::string& event) {
    const std::scoped_lock lock(log.mutex);
    return std::ranges::find(log.events, event) != log.events.end();
}

TEST(FakeBleApi, ShellAnswersWithThePrompt) {
    const int violations = hwio::ble::fakeBleThreadViolations();
    auto log = std::make_shared<SharedLog>();
    {
        BleHost host(fakeFactory("chester.json"));
        const auto client = host.newClientId();
        ASSERT_TRUE(host.post(hwio::ble::OpenLink{.client = client,
                                                  .device = "F1:22:33:44:55:66",
                                                  .uuids = {},
                                                  .handler = std::make_unique<LogHandler>(log),
                                                  .timing = {}}));
        ASSERT_TRUE(runUntil([&] { return hasEvent(*log, "ready 247"); }));
        ASSERT_TRUE(host.post(hwio::ble::SendLine{.client = client, .line = "version"}));
        ASSERT_TRUE(runUntil([&] {
            const std::scoped_lock lock(log->mutex);
            // chester.json is CHESTER: no prompt on connect, a new line first (HIL H5).
            return log->data == "\r\nFirmware version: v3.1.0\nbt_nus:~$ ";
        }));
        EXPECT_TRUE(hasEvent(*log, "written version"));
    }
    const std::scoped_lock lock(log->mutex);
    EXPECT_TRUE(log->closed);
    EXPECT_EQ(hwio::ble::fakeBleThreadViolations(), violations);
}

TEST(FakeBleApi, ConnectErrorAndUnknownDevice) {
    auto paired = std::make_shared<SharedLog>();
    auto unknown = std::make_shared<SharedLog>();
    BleHost host(fakeFactory("not_paired.json"));
    ASSERT_TRUE(host.post(hwio::ble::OpenLink{.client = 1,
                                              .device = "F1:22:33:44:55:66",
                                              .uuids = {},
                                              .handler = std::make_unique<LogHandler>(paired),
                                              .timing = {}}));
    ASSERT_TRUE(host.post(hwio::ble::OpenLink{.client = 2,
                                              .device = "00:00:00:00:00:00",
                                              .uuids = {},
                                              .handler = std::make_unique<LogHandler>(unknown),
                                              // H6: retried until this deadline
                                              .timing = {.connectDeadline = 300ms,
                                                         .connectRetryDelay = 50ms,
                                                         .connectBusyRetryDelay = 50ms}}));
    EXPECT_TRUE(runUntil([&] { return hasEvent(*paired, "down ble.not_paired"); }));
    EXPECT_TRUE(runUntil([&] { return hasEvent(*unknown, "down ble.connect_failed"); }));
}

TEST(FakeBleApi, PairingOutcomes) {
    BleHost host(fakeFactory("unpaired.json"));
    auto subscriber = BleHost::subscribe([] {});
    for (const char* device : {"F1:22:33:44:55:66", "C0:11:22:33:44:55"}) {
        ASSERT_TRUE(host.post(hwio::ble::PairDevice{
            .device = device, .subscriber = subscriber, .client = std::nullopt}));
    }
    ASSERT_TRUE(runUntil([&] { return subscriber->size() >= 2; }));
    std::vector<hwio::ble::PairingResult> results;
    while (auto event = subscriber->pop()) {
        results.push_back(std::get<hwio::ble::PairingResult>(*event));
    }
    ASSERT_EQ(results.size(), 2U);
    for (const auto& result : results) {
        if (result.device == "F1:22:33:44:55:66") {
            EXPECT_TRUE(result.status.has_value());
            EXPECT_FALSE(result.alreadyPaired);
        } else {
            ASSERT_FALSE(result.status.has_value());
            EXPECT_EQ(result.status.error().code, ErrorCode::BlePairingFailed);
        }
    }
    // Now bonded: "Already paired."
    ASSERT_TRUE(host.post(hwio::ble::PairDevice{
        .device = "F1:22:33:44:55:66", .subscriber = subscriber, .client = std::nullopt}));
    ASSERT_TRUE(runUntil([&] { return subscriber->size() >= 1; }));
    EXPECT_TRUE(
        std::get<hwio::ble::PairingResult>(subscriber->pop().value_or(hwio::ble::BleEvent{}))
            .alreadyPaired);
    subscriber->detach();
}

// Plan 0069 F1b: the fake's own agent asks for the passkey (as BluezAgent); the subscriber that
// pairs answers. passkey.json expects 123456, passkey_wrong.json 654321.
hwio::ble::PairingResult pairWithPasskey(const char* scenarioName,
                                         std::optional<std::uint32_t> passkey,
                                         int* requests = nullptr) {
    BleHost host(fakeFactory(scenarioName));
    auto subscriber = BleHost::subscribe([] {});
    EXPECT_TRUE(host.post(hwio::ble::PairDevice{
        .device = "F1:22:33:44:55:66", .subscriber = subscriber, .client = std::nullopt}));
    std::optional<hwio::ble::PairingResult> result;
    EXPECT_TRUE(runUntil([&] {
        while (auto event = subscriber->pop()) {
            if (const auto* request = std::get_if<hwio::ble::PasskeyRequest>(&*event)) {
                if (requests != nullptr) {
                    ++*requests;
                }
                EXPECT_EQ(request->device, "F1:22:33:44:55:66");
                EXPECT_TRUE(host.post(hwio::ble::ProvidePasskey{
                    .device = request->device, .request = request->request, .passkey = passkey}));
            } else if (auto* pairing = std::get_if<hwio::ble::PairingResult>(&*event)) {
                result = std::move(*pairing);
            }
        }
        return result.has_value();
    }));
    subscriber->detach();
    return result.value_or(hwio::ble::PairingResult{});
}

TEST(FakeBleApi, PasskeyRequestPairsWithTheRightPasskey) {
    int requests = 0;
    const auto result = pairWithPasskey("passkey.json", 123456U, &requests);
    EXPECT_EQ(requests, 1);
    EXPECT_TRUE(result.status.has_value());
}

TEST(FakeBleApi, WrongPasskeyIsPairingFailed) {
    const auto result = pairWithPasskey("passkey_wrong.json", 123456U);
    ASSERT_FALSE(result.status.has_value());
    EXPECT_EQ(result.status.error().code, ErrorCode::BlePairingFailed);
    EXPECT_EQ(result.status.error().causeEn,
              "The passkey was wrong or the device rejected the pairing.");
}

TEST(FakeBleApi, CancelledPasskeyIsPairingFailedCancelled) {
    const auto result = pairWithPasskey("passkey.json", std::nullopt);
    ASSERT_FALSE(result.status.has_value());
    EXPECT_EQ(result.status.error().code, ErrorCode::BlePairingFailed);
    EXPECT_EQ(result.status.error().causeEn, "Pairing was cancelled.");
}

// Plan 0069 U8: the link's pairing deadline is longer than the passkey request expiry and the app's
// own Device1.Pair timeout (passkeyTimeout), so a passkey left unanswered on the connect path ends
// with "passkey not entered in time" (ble.pairing_failed), not ble.not_paired. The real values
// (65 s, 60 s) are pinned here and by the static_assert in nus_link.h; the flow runs at scaled
// times (the fake's expiry 300 ms, the link's pairing deadline 3 s).
TEST(FakeBleApi, UnansweredPasskeyEndsBeforeThePairingDeadline) {
    EXPECT_EQ(hwio::ble::LinkTiming{}.pairingDeadline, 65s);
    EXPECT_EQ(hwio::ble::passkeyTimeout, 60s);

    auto log = std::make_shared<SharedLog>();
    BleHost host([file = scenario("passkey.json")]() -> std::unique_ptr<hwio::ble::IBleApi> {
        auto loaded = hwio::ble::loadFakeScenario(file);
        if (!loaded) {
            return nullptr;
        }
        loaded->passkeyTimeout = 300ms;
        return std::make_unique<FakeBleApi>(std::move(*loaded));
    });
    ASSERT_TRUE(host.post(hwio::ble::OpenLink{.client = 1,
                                              .device = "F1:22:33:44:55:66",
                                              .uuids = {},
                                              .handler = std::make_unique<LogHandler>(log),
                                              .timing = {.pairingDeadline = 3s}}));
    ASSERT_TRUE(runUntil(
        [&] {
            const std::scoped_lock lock(log->mutex);
            return std::ranges::any_of(
                log->events, [](const std::string& event) { return event.starts_with("down "); });
        },
        10s));
    EXPECT_TRUE(hasEvent(*log, "passkey requested"));
    EXPECT_TRUE(hasEvent(*log, "passkey cancelled"));
    EXPECT_TRUE(hasEvent(*log, "down ble.pairing_failed"));
    EXPECT_FALSE(hasEvent(*log, "down ble.not_paired"));
    const std::scoped_lock lock(log->mutex);
    EXPECT_NE(log->downDetail.find("passkey not entered in time"), std::string::npos)
        << log->downDetail;
}

TEST(FakeBleApi, MacOsDoesNotPairOnRequest) {
    BleHost host(fakeFactory("macos.json"));
    auto subscriber = BleHost::subscribe([] {});
    ASSERT_TRUE(host.post(hwio::ble::PairDevice{.device = "6A0B3F1C-1D2E-4F50-8A9B-0C1D2E3F4A5B",
                                                .subscriber = subscriber,
                                                .client = std::nullopt}));
    ASSERT_TRUE(runUntil([&] { return subscriber->size() >= 1; }));
    const auto result =
        std::get<hwio::ble::PairingResult>(subscriber->pop().value_or(hwio::ble::BleEvent{}));
    ASSERT_FALSE(result.status.has_value());
    EXPECT_EQ(result.status.error().code, ErrorCode::BlePairingNotSupported);
    subscriber->detach();
}

TEST(FakeBleApi, PermissionUndeterminedIsNotAnError) {
    BleHost host(fakeFactory("permission_undetermined.json"));
    const auto adapter = host.queryAdapter(2s);
    ASSERT_TRUE(adapter.has_value());
    EXPECT_EQ(adapter->state, hwio::ble::AdapterState::PermissionUndetermined);
    EXPECT_FALSE(hwio::ble::adapterError(*adapter).has_value());
}

} // namespace
