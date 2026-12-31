// Soak test with the fake Bluetooth backend (plan/features/0082 B1). Skipped unless
// HWIO_SOAK_MINUTES is set; see CMakeLists.txt.

#include "fake/fake_ble_api.h"
#include "hwio/device/ble_session.h"
#include "hwio/device/console_session.h"
#include "hwio/device/profile.h"
#include "hwio/device/session_registry.h"
#include "hwio/hw/ble/ble_api.h"
#include "hwio/hw/ble/ble_host.h"
#include "session_test_support.h"
#include "soak_fixture.h"

#include <gtest/gtest.h>

#include <chrono>
#include <filesystem>
#include <memory>
#include <utility>

namespace hwio::soak {
namespace {

namespace fs = std::filesystem;
using device::BleSession;
using device::test::waitFor;
using namespace std::chrono_literals;

std::unique_ptr<ble::IBleApi> fakeApi() {
    auto scenario = ble::loadFakeScenario(fs::path(HWIO_BLE_SCENARIOS_DIR) / "chester.json");
    return scenario ? std::make_unique<ble::FakeBleApi>(std::move(*scenario)) : nullptr;
}

// One host for all sessions, as in the application: what a session leaves behind in it would stay.
TEST_F(Soak, BleReconnectLoop) {
    device::SessionRegistry registry(registryOptions());
    ble::BleHost host(fakeApi);
    repeatWithoutLeaks([&registry, &host] {
        auto session = BleSession::open(registry, host,
                                        {.profile = device::ProfileRegistry::find("chester"),
                                         .deviceId = "F1:22:33:44:55:66",
                                         .deviceName = "CHESTER-ABC123",
                                         .autoReconnect = false,
                                         .consoleFile = fs::path(),
                                         .consoleLog = nullptr});
        ASSERT_TRUE(session) << session.error().message;
        ASSERT_TRUE(device::waitUntilConnected(**session, 20s));
        ASSERT_TRUE((*session)->sendLine("version"));
        ASSERT_TRUE(waitFor([&session] { return (*session)->log().lastSeq() >= 2; })); // answered
        (*session)->close();
    });
}

} // namespace
} // namespace hwio::soak
