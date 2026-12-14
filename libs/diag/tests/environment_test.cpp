// The environment checks against the fake J-Link library and the fake nRF Util
// (plan/features/0007, A2-A4).

#include "fake_usb_probe_scanner.h"
#include "hwio/core/error.h"
#include "hwio/core/result.h"
#include "hwio/core/usb_probe_scanner.h"
#include "hwio/device/probe_lock.h"
#include "hwio/diag/check.h"
#include "hwio/diag/environment.h"
#include "hwio/diag/process_scan.h"
#include "hwio/diag/report.h"
#include "hwio/hw/ble/ble_api.h"
#include "hwio/hw/ble/ble_host.h"
#include "hwio/hw/ble/types.h"
#include "hwio/hw/jlink/library_locator.h"
#include "hwio/hw/jlink/types.h"

#include <QByteArray>
#include <QFile>
#include <QIODevice>
#include <QJsonArray>
#include <QJsonDocument>
#include <QString>
#include <QStringLiteral>
#include <QTemporaryDir>
#include <QtEnvironmentVariables>
#include <QtSystemDetection>

#include <gtest/gtest.h>

#ifdef Q_OS_LINUX
#include <unistd.h>
#endif

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <format>
#include <fstream>
#include <memory>
#include <optional>
#include <span>
#include <stop_token>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

namespace {

namespace fs = std::filesystem;
using hwio::ErrorCode;
using hwio::diag::CheckResult;
using hwio::diag::CheckRunner;
using hwio::diag::CheckStatus;
using hwio::diag::IProcessSource;
using hwio::diag::OwnProbeFirmware;
using hwio::jlink::FirmwareStatus;

class ListSource final : public IProcessSource {
public:
    explicit ListSource(std::vector<Process> processes) : m_processes(std::move(processes)) {}
    hwio::Result<std::vector<Process>> list(std::size_t /*maxCount*/,
                                            const std::stop_token& /*stop*/) override {
        return m_processes;
    }

private:
    std::vector<Process> m_processes;
};

// An adapter in a fixed state (the `bluetooth` check reads only IBleApi::adapter()).
class StubBleApi final : public hwio::ble::IBleApi {
public:
    explicit StubBleApi(hwio::ble::AdapterInfo adapter) : m_adapter(std::move(adapter)) {}
    void setListener(hwio::ble::IBleListener* /*listener*/) override {}
    hwio::ble::AdapterInfo adapter() override { return m_adapter; }
    hwio::Status startScan(std::chrono::milliseconds /*duration*/) override {
        ADD_FAILURE() << "the bluetooth check must not scan (macOS prompt, ADR-0088)";
        return {};
    }
    void stopScan() override {}
    hwio::Result<hwio::ble::LinkId> connect(const hwio::ble::BleDeviceId& /*device*/,
                                            const hwio::ble::NusUuids& /*uuids*/) override {
        return hwio::fail(ErrorCode::BleConnectFailed);
    }
    hwio::Status write(hwio::ble::LinkId /*link*/, std::span<const std::byte> /*chunk*/,
                       hwio::ble::WriteMode /*mode*/, std::uint64_t /*token*/) override {
        return hwio::fail(ErrorCode::BleWriteFailed);
    }
    void disconnect(hwio::ble::LinkId /*link*/) override {}
    hwio::Status requestPairing(const hwio::ble::BleDeviceId& /*device*/) override { return {}; }
    bool isPaired(const hwio::ble::BleDeviceId& /*device*/) override { return false; }

private:
    hwio::ble::AdapterInfo m_adapter;
};

std::shared_ptr<hwio::ble::BleHost> bleHost(hwio::ble::AdapterState state) {
    return std::make_shared<hwio::ble::BleHost>([state]() -> std::unique_ptr<hwio::ble::IBleApi> {
        return std::make_unique<StubBleApi>(
            hwio::ble::AdapterInfo{.state = state, .name = "hci0", .address = "00:11:22:33:44:55"});
    });
}

constexpr const char* oneProbe = R"({"libraryVersion": 81000, "probes": [
    {"serialNumber": 801000001, "product": "Test Probe",
     "firmware": "J-Link V1 compiled Oct  1 2024 10:00:00"}]})";

class Environment : public ::testing::Test {
protected:
    void SetUp() override { scenario(oneProbe); }
    void TearDown() override {
        qunsetenv("HWIO_FAKE_JLINK_SCENARIO");
        qunsetenv("HWIO_FAKE_NRFUTIL_MODE");
    }

    void scenario(const char* json) const {
        const QString path = m_dir.filePath(QStringLiteral("scenario.json"));
        QFile file(path);
        ASSERT_TRUE(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
        file.write(json);
        file.close();
        qputenv("HWIO_FAKE_JLINK_SCENARIO", path.toUtf8());
    }

    [[nodiscard]] fs::path root() const { return {m_dir.path().toStdString()}; }

    [[nodiscard]] hwio::diag::EnvironmentContext context() const {
        hwio::diag::EnvironmentContext context;
        context.jlink.option = fs::path(HWIO_FAKE_JLINK_LIBRARY);
        context.nrfutil.option = fs::path(HWIO_FAKE_NRFUTIL);
        context.settingsDir = root() / "settings";
        context.logDir = root() / "logs";
        context.processes = std::make_shared<ListSource>(std::vector<IProcessSource::Process>{});
        context.instanceRoot = root() / "instances";
        context.lockDirectory = root() / "locks";
        context.usbSysfsRoot = root() / "sys"; // empty: no SEGGER device
        context.usbDevRoot = root() / "dev";
        // Hermetic on every platform: never the real cfgmgr32 / sysfs scan of this machine.
        context.usbScanner = m_scanner;
        context.facts = std::make_shared<hwio::diag::EnvironmentFacts>();
        context.ble = bleHost(hwio::ble::AdapterState::Ready);
        return context;
    }

    [[nodiscard]] static std::vector<CheckResult>
    run(const hwio::diag::EnvironmentContext& context) {
        return CheckRunner::run(hwio::diag::environmentChecks(context), {});
    }

    // The list without `jlink-presence` (plan 0078): its own USB scan would add to the scan
    // counts of `usb-access` and `probes` these tests are about.
    [[nodiscard]] static std::vector<CheckResult>
    runWithoutPresence(const hwio::diag::EnvironmentContext& context) {
        std::vector<hwio::diag::Check> checks = hwio::diag::environmentChecks(context);
        std::erase_if(checks,
                      [](const hwio::diag::Check& check) { return check.id == "jlink-presence"; });
        return CheckRunner::run(checks, {});
    }

    [[nodiscard]] static const CheckResult& find(const std::vector<CheckResult>& results,
                                                 const std::string& id) {
        for (const CheckResult& result : results) {
            if (result.id == id) {
                return result;
            }
        }
        static const CheckResult none;
        ADD_FAILURE() << "no result " << id;
        return none;
    }

    [[nodiscard]] hwio::test::FakeUsbProbeScanner& scanner() const { return *m_scanner; }

private:
    QTemporaryDir m_dir;
    std::shared_ptr<hwio::test::FakeUsbProbeScanner> m_scanner =
        std::make_shared<hwio::test::FakeUsbProbeScanner>();
};

TEST_F(Environment, AllGood) {
    fs::create_directories(root() / "sys/bus/usb/devices");
    const auto context = this->context();
    const auto results = run(context);
    ASSERT_EQ(results.size(), 14U);
    std::vector<std::string> ids;
    ids.reserve(results.size());
    for (const auto& result : results) {
        ids.push_back(result.id);
    }
    EXPECT_EQ(ids, hwio::diag::environmentCheckIds());
    EXPECT_EQ(find(results, "jlink-software").status, CheckStatus::Ok);
    EXPECT_TRUE(find(results, "jlink-software").result.starts_with("8.10 · "));
    EXPECT_EQ(find(results, "jlink-presence").status, CheckStatus::Ok);
    EXPECT_EQ(find(results, "jlink-presence").title, "J-Link detection");
    EXPECT_EQ(find(results, "jlink-presence").result,
              "J-Link Software: found · SEGGER USB devices: 0");
    EXPECT_EQ(context.facts->jlinkPresence,
              (hwio::diag::JLinkPresence{.softwareFound = true, .usbDevices = 0}));
    EXPECT_EQ(find(results, "nrfutil").status, CheckStatus::Ok);
    EXPECT_EQ(find(results, "nrfutil").result, "7.13.0, device 2.8.1");
#ifdef Q_OS_LINUX
    EXPECT_EQ(find(results, "usb-access").status, CheckStatus::Skipped);
    EXPECT_EQ(find(results, "usb-access").result, "No J-Link connected");
#endif
    EXPECT_EQ(find(results, "probe-holders").status, CheckStatus::Ok);
    EXPECT_EQ(find(results, "probe-holders").result, "None found");
    EXPECT_EQ(find(results, "probes").status, CheckStatus::Ok);
    EXPECT_EQ(find(results, "probes").result, "1 found: 801000001");
    EXPECT_EQ(find(results, "probe-firmware").status, CheckStatus::Ok);
    EXPECT_EQ(find(results, "app-dirs").status, CheckStatus::Ok);
    EXPECT_EQ(find(results, "bluetooth").status, CheckStatus::Ok);
    EXPECT_EQ(find(results, "bluetooth").title, "Bluetooth");
    EXPECT_EQ(find(results, "bluetooth").result, "Adapter ready (hci0, 00:11:22:33:44:55)");
    // Plan 0041: the NFC checks (the simulated reader of tests/nfc_scenarios/sticker.json). The
    // simulated PC/SC service is chosen only in HWIO_TEST_OVERRIDES builds; a release build checks
    // the machine's own service, which a CI runner does not have.
#ifdef HWIO_TEST_OVERRIDES
    EXPECT_EQ(find(results, "pcsc-service").status, CheckStatus::Ok);
    EXPECT_NE(find(results, "pcsc-service").result.find("ACR1552"), std::string::npos);
#endif
    EXPECT_NE(find(results, "nfc-reader-access").status, CheckStatus::Failed);
    EXPECT_NE(find(results, "crypto-library").status, CheckStatus::Failed);
    ASSERT_EQ(context.facts->probes.size(), 1U);
    EXPECT_EQ(context.facts->jlinkVersion, 81000U);
    EXPECT_EQ(context.facts->nrfUtilVersion, "7.13.0");
    // The library copies are unloaded and their instance directories removed.
    std::size_t left = 0;
    if (fs::exists(root() / "instances")) {
        for ([[maybe_unused]] const auto& entry : fs::directory_iterator(root() / "instances")) {
            ++left;
        }
    }
    EXPECT_EQ(left, 0U);
}

// M5 (ADR-0088): Bluetooth problems are warnings only; an undecided macOS permission is Ok.
#ifdef Q_OS_LINUX
// Review R1: a J-Link node every account can open (SEGGER's MODE="0666" rule) is a warning;
// a node the user cannot open is still a failure (usb.access_denied wins).
TEST_F(Environment, WorldAccessibleProbeIsAWarning) {
    const auto addDevice = [this](const std::string& entry, int device, fs::perms perms) {
        const fs::path dir = root() / "sys/bus/usb/devices" / entry;
        fs::create_directories(dir);
        std::ofstream(dir / "idVendor") << "1366\n";
        std::ofstream(dir / "busnum") << "1\n";
        std::ofstream(dir / "devnum") << device << "\n";
        const fs::path node = root() / "dev/bus/usb/001" / std::format("{:03}", device);
        fs::create_directories(node.parent_path());
        std::ofstream(node) << "";
        fs::permissions(node, perms);
    };
    const fs::perms rw = fs::perms::owner_read | fs::perms::owner_write;
    addDevice("1-2", 5, rw | fs::perms::others_read | fs::perms::others_write);
    auto results = run(context());
    const CheckResult& world = find(results, "usb-access");
    EXPECT_EQ(world.status, CheckStatus::Warning);
    EXPECT_EQ(world.result, "Accessible to every account");
    ASSERT_TRUE(world.error.has_value());
    EXPECT_EQ(world.error.value_or(hwio::Error{}).code, hwio::ErrorCode::UsbWorldAccessible);
    EXPECT_EQ(world.error.value_or(hwio::Error{}).detail,
              "/dev/bus/usb/001/005 accessible to every account");
    if (::geteuid() != 0) {
        addDevice("1-3", 6, fs::perms::none);
        results = run(context());
        EXPECT_EQ(find(results, "usb-access").status, CheckStatus::Failed);
        EXPECT_EQ(find(results, "usb-access").error.value_or(hwio::Error{}).code,
                  hwio::ErrorCode::UsbAccessDenied);
    }
}
#endif

// Plan 0060 A5 (ADR-0427): the check keeps the adapter address on screen (and in `hwio doctor`)
// and gives it to the report, whose summary hides it.
TEST_F(Environment, BluetoothAdapterAddressIsHiddenInTheReport) {
    const auto context = this->context();
    const auto results = run(context);
    EXPECT_EQ(find(results, "bluetooth").result, "Adapter ready (hci0, 00:11:22:33:44:55)");
    EXPECT_EQ(context.facts->bluetoothAdapterAddresses,
              std::vector<std::string>{"00:11:22:33:44:55"});
    EXPECT_FALSE(
        hwio::diag::toJson(*context.facts).contains(QStringLiteral("bluetoothAdapterAddresses")));
    hwio::diag::ReportInput input;
    input.doctor = results;
    input.redaction = hwio::diag::currentRedaction(*context.facts);
    const std::string summary = hwio::diag::ReportBuilder::summaryText(input);
    EXPECT_NE(summary.find("Adapter ready (hci0, <adapter address>)"), std::string::npos)
        << summary;
    EXPECT_EQ(summary.find("00:11:22:33:44:55"), std::string::npos) << summary;
    const QByteArray json =
        QJsonDocument(hwio::diag::ReportBuilder::summaryJson(input)).toJson(QJsonDocument::Compact);
    EXPECT_FALSE(json.contains("00:11:22:33:44:55")) << json.toStdString();
}

TEST_F(Environment, BluetoothStates) {
    for (const auto& [state, status, code] :
         {std::tuple{hwio::ble::AdapterState::NotFound, CheckStatus::Warning,
                     ErrorCode::BleAdapterNotFound},
          std::tuple{hwio::ble::AdapterState::PoweredOff, CheckStatus::Warning,
                     ErrorCode::BleAdapterOff},
          std::tuple{hwio::ble::AdapterState::PermissionDenied, CheckStatus::Warning,
                     ErrorCode::BlePermissionDenied},
          std::tuple{hwio::ble::AdapterState::StackUnavailable, CheckStatus::Warning,
                     ErrorCode::BleStackUnavailable}}) {
        auto context = this->context();
        context.ble = bleHost(state);
        const auto results = run(context);
        const auto& bluetooth = find(results, "bluetooth");
        EXPECT_EQ(bluetooth.status, status);
        ASSERT_TRUE(bluetooth.error.has_value());
        EXPECT_EQ(bluetooth.error.value_or(hwio::Error{}).code, code);
    }
    auto context = this->context();
    context.ble = bleHost(hwio::ble::AdapterState::PermissionUndetermined);
    const auto results = run(context);
    EXPECT_EQ(find(results, "bluetooth").status, CheckStatus::Ok);
    EXPECT_EQ(find(results, "bluetooth").result, "Permission will be asked on first use");
}

TEST_F(Environment, MissingJLinkFailsAndSkipsTheProbeChecks) {
    auto context = this->context();
    context.jlink.option = root() / "no-such-library.so";
    const auto results = run(context);
    const auto& jlink = find(results, "jlink-software");
    EXPECT_EQ(jlink.status, CheckStatus::Failed);
    ASSERT_TRUE(jlink.error.has_value());
    EXPECT_EQ(jlink.error.value_or(hwio::Error{}).code, ErrorCode::DependencyJLinkNotFound);
    EXPECT_EQ(find(results, "probes").status, CheckStatus::Skipped);
    EXPECT_EQ(find(results, "probe-firmware").status, CheckStatus::Skipped);
}

TEST_F(Environment, TooOldJLinkFails) {
    scenario(R"({"libraryVersion": 79000, "probes": []})");
    const auto results = run(context());
    const auto& jlink = find(results, "jlink-software");
    EXPECT_EQ(jlink.status, CheckStatus::Failed);
    ASSERT_TRUE(jlink.error.has_value());
    EXPECT_EQ(jlink.error.value_or(hwio::Error{}).code, ErrorCode::DependencyJLinkTooOld);
}

TEST_F(Environment, LoadFailureFails) {
    auto context = this->context();
    const fs::path bogus = root() / "libjlinkarm.so";
    {
        QFile file(QString::fromStdString(bogus.string()));
        ASSERT_TRUE(file.open(QIODevice::WriteOnly));
        file.write("not a library");
    }
    context.jlink.option = bogus;
    const auto results = run(context);
    const auto& jlink = find(results, "jlink-software");
    EXPECT_EQ(jlink.status, CheckStatus::Failed);
    ASSERT_TRUE(jlink.error.has_value());
    EXPECT_EQ(jlink.error.value_or(hwio::Error{}).code, ErrorCode::DependencyJLinkLoadFailed);
}

// Plan 0047: the Windows `usb-access` check (Driver mode), testable on every platform.
namespace {
hwio::diag::UsbProbeDevice usbDevice(hwio::diag::UsbProbeDevice::Driver driver,
                                     std::optional<std::uint32_t> problemCode = std::nullopt) {
    hwio::diag::UsbProbeDevice device;
    device.instanceId = R"(USB\VID_1366&PID_1015\000260012345)";
    device.productId = 0x1015;
    device.driver = driver;
    device.problemCode = problemCode;
    device.driverDetail = problemCode ? std::format("problem code {}", *problemCode) : "no driver";
    return device;
}
using UsbDriver = hwio::diag::UsbProbeDevice::Driver;
using UsbScan = hwio::Result<std::vector<hwio::diag::UsbProbeDevice>>;
} // namespace

TEST_F(Environment, UsbDriverCheck) {
    struct Row {
        UsbScan scan;
        CheckStatus status;
        std::string result;
        std::optional<ErrorCode> code;
    };
    const std::vector<Row> rows = {
        {.scan = UsbScan(std::vector<hwio::diag::UsbProbeDevice>{}),
         .status = CheckStatus::Skipped,
         .result = "No J-Link connected",
         .code = std::nullopt},
        {.scan = UsbScan(std::vector{usbDevice(UsbDriver::Working)}),
         .status = CheckStatus::Ok,
         .result = "Driver ready",
         .code = std::nullopt},
        {.scan = UsbScan(std::vector{usbDevice(UsbDriver::Missing)}),
         .status = CheckStatus::Failed,
         .result = "Driver missing",
         .code = ErrorCode::ProbeDriverMissing},
        {.scan = UsbScan(std::vector{usbDevice(UsbDriver::Problem, 22)}),
         .status = CheckStatus::Failed,
         .result = "Driver missing",
         .code = ErrorCode::ProbeDriverMissing},
        {.scan = UsbScan(std::unexpected(hwio::makeError(ErrorCode::IoReadFailed, "cm"))),
         .status = CheckStatus::Skipped,
         .result = "Could not be checked",
         .code = std::nullopt},
    };
    for (const Row& row : rows) {
        scanner().setResult(row.scan);
        auto context = this->context();
        context.usbCheckMode = hwio::diag::UsbCheckMode::Driver;
        const auto results = runWithoutPresence(context);
        const CheckResult& usb = find(results, "usb-access");
        EXPECT_EQ(usb.title, "J-Link USB driver");
        EXPECT_EQ(usb.status, row.status) << row.result;
        EXPECT_EQ(usb.result, row.result);
        EXPECT_EQ(usb.error.has_value() ? std::optional(usb.error->code) : std::nullopt, row.code)
            << row.result;
        // One probe is listed: the scan of usb-access only, none from `probes`.
        EXPECT_EQ(find(results, "probes").status, CheckStatus::Ok);
    }
    EXPECT_EQ(scanner().scanCount(), 5);
}

// Plan 0047 (ADR-0441): `probes` explains an empty probe list with the USB scan.
TEST_F(Environment, NoProbeIsRefinedByTheUsbScan) {
    scenario(R"({"libraryVersion": 81000, "probes": []})");
    struct Row {
        hwio::diag::UsbCheckMode mode;
        UsbScan scan;
        ErrorCode code;
        std::string causePart;
        int scans;
    };
    const std::vector<Row> rows = {
        // Driver mode: usb-access scans, `probes` reuses its result.
        {.mode = hwio::diag::UsbCheckMode::Driver,
         .scan = UsbScan(std::vector<hwio::diag::UsbProbeDevice>{}),
         .code = ErrorCode::ProbeNotFound,
         .causePart = "The USB cable is disconnected",
         .scans = 1},
        {.mode = hwio::diag::UsbCheckMode::Driver,
         .scan = UsbScan(std::vector{usbDevice(UsbDriver::Missing, 28)}),
         .code = ErrorCode::ProbeDriverMissing,
         .causePart = "(Windows problem code 28)",
         .scans = 1},
        {.mode = hwio::diag::UsbCheckMode::Driver,
         .scan = UsbScan(std::vector{usbDevice(UsbDriver::Working)}),
         .code = ErrorCode::ProbeNotFound,
         .causePart = "does not list it",
         .scans = 1},
        {.mode = hwio::diag::UsbCheckMode::Driver,
         .scan = UsbScan(std::unexpected(hwio::makeError(ErrorCode::IoReadFailed, "cm"))),
         .code = ErrorCode::ProbeNotFound,
         .causePart = "The USB cable is disconnected",
         .scans = 1},
        // Access mode (Linux): `probes` scans itself (sysfs has no SEGGER device here).
        {.mode = hwio::diag::UsbCheckMode::Access,
         .scan = UsbScan(std::vector{usbDevice(UsbDriver::NotApplicable)}),
         .code = ErrorCode::ProbeNotFound,
         .causePart = "does not list it",
         .scans = 1},
        // None (macOS): no scan, the plain error.
        {.mode = hwio::diag::UsbCheckMode::None,
         .scan = UsbScan(std::vector{usbDevice(UsbDriver::Working)}),
         .code = ErrorCode::ProbeNotFound,
         .causePart = "The USB cable is disconnected",
         .scans = 0},
    };
    for (const Row& row : rows) {
        auto fake = std::make_shared<hwio::test::FakeUsbProbeScanner>(row.scan);
        auto context = this->context();
        context.usbCheckMode = row.mode;
        context.usbScanner = fake;
        const auto results = runWithoutPresence(context);
        const CheckResult& probes = find(results, "probes");
        EXPECT_EQ(probes.status, CheckStatus::Warning) << row.causePart;
        EXPECT_EQ(probes.result, "None found");
        const hwio::Error error = probes.error.value_or(hwio::Error{});
        EXPECT_EQ(error.code, row.code) << row.causePart;
        EXPECT_NE(error.cause.find(row.causePart), std::string::npos) << error.cause;
        EXPECT_EQ(fake->scanCount(), row.scans) << row.causePart;
    }
}

#ifdef Q_OS_LINUX
// Plan 0047: a SEGGER device this account cannot open explains the empty list (as libs/device's
// explainProbeError).
TEST_F(Environment, NoProbeWithoutUsbAccessIsUsbAccessDenied) {
    if (::geteuid() == 0) {
        GTEST_SKIP() << "root can open every node";
    }
    scenario(R"({"libraryVersion": 81000, "probes": []})");
    const fs::path dir = root() / "sys/bus/usb/devices/1-2";
    fs::create_directories(dir);
    std::ofstream(dir / "idVendor") << "1366\n";
    std::ofstream(dir / "busnum") << "1\n";
    std::ofstream(dir / "devnum") << "5\n";
    const fs::path node = root() / "dev/bus/usb/001/005";
    fs::create_directories(node.parent_path());
    std::ofstream(node) << "";
    fs::permissions(node, fs::perms::none);
    auto context = this->context();
    context.usbCheckMode = hwio::diag::UsbCheckMode::Access;
    const auto results = runWithoutPresence(context);
    EXPECT_EQ(find(results, "probes").error.value_or(hwio::Error{}).code,
              ErrorCode::UsbAccessDenied);
    EXPECT_EQ(scanner().scanCount(), 0);
}
#endif

TEST_F(Environment, ListedProbesNeedNoUsbScan) {
    auto context = this->context();
    context.usbCheckMode = hwio::diag::UsbCheckMode::Access;
    const auto results = runWithoutPresence(context);
    EXPECT_EQ(find(results, "probes").status, CheckStatus::Ok);
    EXPECT_EQ(scanner().scanCount(), 0);
}

TEST_F(Environment, NoProbeIsAWarning) {
    scenario(R"({"libraryVersion": 81000, "probes": []})");
    const auto results = run(context());
    const auto& probes = find(results, "probes");
    EXPECT_EQ(probes.status, CheckStatus::Warning);
    ASSERT_TRUE(probes.error.has_value());
    EXPECT_EQ(probes.error.value_or(hwio::Error{}).code, ErrorCode::ProbeNotFound);
    EXPECT_EQ(find(results, "probe-firmware").status, CheckStatus::Skipped);
}

TEST_F(Environment, OutdatedFirmwareIsAWarning) {
    scenario(R"({"libraryVersion": 81000, "probes": [
        {"serialNumber": 801000001, "product": "Test Probe",
         "firmware": "J-Link V1 compiled Oct  1 2024 10:00:00",
         "libraryFirmware": "J-Link V1 compiled Oct  1 2025 10:00:00"}]})");
    const auto results = run(context());
    const auto& firmware = find(results, "probe-firmware");
    EXPECT_EQ(firmware.status, CheckStatus::Warning);
    ASSERT_TRUE(firmware.error.has_value());
    EXPECT_EQ(firmware.error.value_or(hwio::Error{}).code, ErrorCode::ProbeFirmwareOutdated);
}

// Review V8: a probe that nothing holds but that cannot be opened is not "in use": the check says
// it could not be checked, with the error.
TEST_F(Environment, ProbeThatCannotBeOpenedIsNotInUse) {
    scenario(R"({"libraryVersion": 81000, "probes": [
        {"serialNumber": 801000001, "product": "Test Probe",
         "firmware": "J-Link V1 compiled Oct  1 2024 10:00:00",
         "openError": "Cannot connect to J-Link."}]})");
    const auto results = run(context());
    EXPECT_EQ(find(results, "probes").status, CheckStatus::Ok);
    const auto& firmware = find(results, "probe-firmware");
    EXPECT_EQ(firmware.status, CheckStatus::Warning);
    ASSERT_TRUE(firmware.error.has_value());
    const hwio::Error error = firmware.error.value_or(hwio::Error{});
    EXPECT_NE(error.code, ErrorCode::ProbeInUseByOtherProcess);
    EXPECT_TRUE(firmware.result.starts_with("Could not be checked: ")) << firmware.result;
    EXPECT_NE(firmware.result.find(error.message), std::string::npos);
    EXPECT_NE(error.detail.find("801000001"), std::string::npos) << error.detail;
}

TEST_F(Environment, LockedProbeIsNotOpened) {
    const auto context = this->context();
    auto lock = hwio::device::ProbeLock::acquire(801000001, context.lockDirectory);
    ASSERT_TRUE(lock.has_value());
    const auto results = run(context);
    EXPECT_EQ(find(results, "probes").status, CheckStatus::Ok);
    EXPECT_EQ(find(results, "probe-firmware").status, CheckStatus::Skipped);
    ASSERT_EQ(context.facts->probes.size(), 1U);
    EXPECT_FALSE(context.facts->probes.front().inUseBy.empty());
}

// Plan 0060 B4 (ADR-0428): a firmware that cannot be compared is neither a pass nor a problem:
// Skipped "Could not be verified" (was a green "Not known").
TEST_F(Environment, ProbeFirmwareUnknownIsSkipped) {
    scenario(R"({"libraryVersion": 81000, "probes": [
        {"serialNumber": 801000001, "product": "Test Probe",
         "firmware": "J-Link V11 custom A", "libraryFirmware": "J-Link V11 custom B"}]})");
    const auto context = this->context();
    const auto results = run(context);
    const auto& firmware = find(results, "probe-firmware");
    EXPECT_EQ(firmware.status, CheckStatus::Skipped);
    EXPECT_EQ(firmware.result, "Could not be verified");
    EXPECT_FALSE(firmware.error.has_value());
    ASSERT_EQ(context.facts->probes.size(), 1U);
    EXPECT_EQ(context.facts->probes.front().firmware.value_or(FirmwareStatus::Current),
              FirmwareStatus::Unknown);
}

// Plan 0060 B5 (ADR-0428): a probe locked by this process asks the lookup (the GUI's own
// session) instead of counting as in use.
TEST_F(Environment, OwnSessionFirmwareIsReportedNotInUse) {
    auto context = this->context();
    auto lock = hwio::device::ProbeLock::acquire(801000001, context.lockDirectory);
    ASSERT_TRUE(lock.has_value());
    std::vector<std::uint32_t> asked;
    const auto lookup = [&asked](FirmwareStatus status) {
        return [&asked, status](std::uint32_t serial) -> std::optional<OwnProbeFirmware> {
            asked.push_back(serial);
            return OwnProbeFirmware{.status = status, .firmware = {}};
        };
    };

    context.ownSessionFirmware = lookup(FirmwareStatus::Current);
    auto results = run(context);
    EXPECT_EQ(find(results, "probe-firmware").status, CheckStatus::Ok);
    EXPECT_EQ(find(results, "probe-firmware").result, "Current");
    EXPECT_EQ(asked, std::vector<std::uint32_t>{801000001});
    ASSERT_EQ(context.facts->probes.size(), 1U);
    EXPECT_EQ(context.facts->probes.front().firmware.value_or(FirmwareStatus::Unknown),
              FirmwareStatus::Current);

    context = this->context();
    context.ownSessionFirmware = lookup(FirmwareStatus::Outdated);
    results = run(context);
    const auto& outdated = find(results, "probe-firmware");
    EXPECT_EQ(outdated.status, CheckStatus::Warning);
    EXPECT_EQ(outdated.error.value_or(hwio::Error{}).code, ErrorCode::ProbeFirmwareOutdated);
    EXPECT_NE(outdated.error.value_or(hwio::Error{}).detail.find("801000001"), std::string::npos);

    context = this->context();
    context.ownSessionFirmware = lookup(FirmwareStatus::Unknown);
    results = run(context);
    EXPECT_EQ(find(results, "probe-firmware").status, CheckStatus::Skipped);
    EXPECT_EQ(find(results, "probe-firmware").result, "Could not be verified");

    // No status from the lookup (no session of this process read it): in use, as before.
    context = this->context();
    context.ownSessionFirmware = [](std::uint32_t) -> std::optional<OwnProbeFirmware> {
        return std::nullopt;
    };
    results = run(context);
    EXPECT_EQ(find(results, "probe-firmware").status, CheckStatus::Skipped);
    EXPECT_EQ(find(results, "probe-firmware").result, "Not checked: the J-Link is in use");
}

// Plan 0069 F5: the firmware string the own session read reaches the facts (the report's J-Link
// list), not only the status; the library's probe list has no firmware string for it.
TEST_F(Environment, OwnSessionFirmwareTextIsReported) {
    auto context = this->context();
    auto lock = hwio::device::ProbeLock::acquire(801000001, context.lockDirectory);
    ASSERT_TRUE(lock.has_value());
    context.ownSessionFirmware = [](std::uint32_t) -> std::optional<OwnProbeFirmware> {
        return OwnProbeFirmware{.status = FirmwareStatus::Current,
                                .firmware = "J-Link EDU Mini V1 compiled Sep 23 2026"};
    };
    const auto results = run(context);
    EXPECT_EQ(find(results, "probe-firmware").status, CheckStatus::Ok);
    ASSERT_EQ(context.facts->probes.size(), 1U);
    EXPECT_EQ(context.facts->probes.front().info.firmware,
              "J-Link EDU Mini V1 compiled Sep 23 2026");
    const QJsonArray probes =
        hwio::diag::toJson(*context.facts).value(QStringLiteral("probes")).toArray();
    ASSERT_EQ(probes.size(), 1);
    EXPECT_EQ(probes.at(0).toObject().value(QStringLiteral("firmware")).toString(),
              QStringLiteral("J-Link EDU Mini V1 compiled Sep 23 2026"));
    EXPECT_EQ(probes.at(0).toObject().value(QStringLiteral("firmwareStatus")).toString(),
              QStringLiteral("current"));

    // An empty string from the session keeps what the library listed.
    context = this->context();
    context.ownSessionFirmware = [](std::uint32_t) -> std::optional<OwnProbeFirmware> {
        return OwnProbeFirmware{.status = FirmwareStatus::Current, .firmware = {}};
    };
    const auto again = run(context);
    EXPECT_EQ(find(again, "probe-firmware").status, CheckStatus::Ok);
    ASSERT_EQ(context.facts->probes.size(), 1U);
    EXPECT_EQ(context.facts->probes.front().info.firmware, "");
}

TEST_F(Environment, NrfUtilMissingTooOldOrWithoutDeviceIsAWarning) {
    auto context = this->context();
    context.nrfutil.option = root() / "no-nrfutil";
    auto results = run(context);
    EXPECT_EQ(find(results, "nrfutil").status, CheckStatus::Warning);
    EXPECT_EQ(find(results, "nrfutil").error.value_or(hwio::Error{}).code,
              ErrorCode::DependencyNrfUtilNotFound);
    EXPECT_EQ(find(results, "nrfutil").result, "Not found — needed only for LTE modem firmware");

    context.nrfutil.option = fs::path(HWIO_FAKE_NRFUTIL);
    qputenv("HWIO_FAKE_NRFUTIL_MODE", "old");
    results = run(context);
    EXPECT_EQ(find(results, "nrfutil").status, CheckStatus::Warning);
    EXPECT_EQ(find(results, "nrfutil").error.value_or(hwio::Error{}).code,
              ErrorCode::DependencyNrfUtilTooOld);

    qputenv("HWIO_FAKE_NRFUTIL_MODE", "nodevice");
    results = run(context);
    EXPECT_EQ(find(results, "nrfutil").status, CheckStatus::Warning);
    EXPECT_EQ(find(results, "nrfutil").error.value_or(hwio::Error{}).code,
              ErrorCode::DependencyNrfUtilDeviceMissing);
}

TEST_F(Environment, ProbeHolderIsAWarning) {
    auto context = this->context();
    context.processes = std::make_shared<ListSource>(std::vector<IProcessSource::Process>{
        {.pid = 4242, .name = "JLinkExe", .executablePath = ""}});
    const auto results = run(context);
    const auto& holders = find(results, "probe-holders");
    EXPECT_EQ(holders.status, CheckStatus::Warning);
    EXPECT_EQ(holders.result, "J-Link Commander (PID 4242) is running");
    ASSERT_TRUE(holders.error.has_value());
    EXPECT_EQ(holders.error.value_or(hwio::Error{}).code, ErrorCode::ProbeHeldByProgram);
    EXPECT_EQ(holders.error.value_or(hwio::Error{}).message,
              "J-Link Commander (PID 4242) is running and may be using the J-Link.");
    EXPECT_EQ(holders.error.value_or(hwio::Error{}).suggestion,
              "Close J-Link Commander and try again.");
}

#ifdef Q_OS_LINUX
TEST_F(Environment, UnwritableFolderFails) {
    if (::geteuid() == 0) {
        GTEST_SKIP() << "root can write everywhere";
    }
    auto context = this->context();
    fs::create_directories(root() / "ro");
    fs::permissions(root() / "ro", fs::perms::owner_read | fs::perms::owner_exec);
    context.logDir = root() / "ro";
    const auto results = run(context);
    const auto& dirs = find(results, "app-dirs");
    EXPECT_EQ(dirs.status, CheckStatus::Failed);
    ASSERT_TRUE(dirs.error.has_value());
    EXPECT_EQ(dirs.error.value_or(hwio::Error{}).code, ErrorCode::IoWriteFailed);
    fs::permissions(root() / "ro", fs::perms::owner_all);
}
#endif

// ---- jlink-presence (plan 0078, ADR-0508) ------------------------------------------------------

#ifdef Q_OS_WIN
constexpr const char* jlinkLibraryName = "JLink_x64.dll";
#elifdef Q_OS_MACOS
constexpr const char* jlinkLibraryName = "libjlinkarm.dylib";
#else
constexpr const char* jlinkLibraryName = "libjlinkarm.so";
#endif

class Presence : public Environment {
protected:
    // A SEGGER installation whose "library" is a text file: found on disk, never loadable.
    [[nodiscard]] hwio::diag::EnvironmentContext segger() const {
        const fs::path library = root() / "SEGGER" / "JLink" / jlinkLibraryName;
        fs::create_directories(library.parent_path());
        std::ofstream(library) << "not really a library";
        auto context = this->context();
        context.jlink = hwio::jlink::LocatorOptions{};
        context.jlink.searchRoots = {root() / "SEGGER"};
        return context;
    }

    [[nodiscard]] static CheckResult runPresence(const hwio::diag::EnvironmentContext& context) {
        std::vector<hwio::diag::Check> checks = hwio::diag::environmentChecks(context);
        std::erase_if(checks,
                      [](const hwio::diag::Check& check) { return check.id != "jlink-presence"; });
        const auto results = CheckRunner::run(checks, {});
        return results.size() == 1 ? results.front() : CheckResult{};
    }

    static std::vector<hwio::diag::UsbProbeDevice> devices(std::size_t count) {
        return std::vector<hwio::diag::UsbProbeDevice>(count, usbDevice(UsbDriver::NotApplicable));
    }
};

TEST_F(Presence, SoftwareOnDiskIsFoundWithoutLoadingTheLibrary) {
    const auto context = segger();
    const CheckResult presence = runPresence(context);
    EXPECT_EQ(presence.status, CheckStatus::Ok);
    EXPECT_EQ(presence.result, "J-Link Software: found · SEGGER USB devices: 0");
    EXPECT_FALSE(presence.error.has_value());
    EXPECT_EQ(hwio::diag::detectJLink(context),
              (hwio::diag::JLinkPresence{.softwareFound = true, .usbDevices = 0}));
    // The text file would fail to load: `jlink-software` on the same context fails, the presence
    // check does not even make a library copy.
    EXPECT_FALSE(fs::exists(context.instanceRoot));
    std::vector<hwio::diag::Check> checks = hwio::diag::environmentChecks(context);
    std::erase_if(checks,
                  [](const hwio::diag::Check& check) { return check.id != "jlink-software"; });
    const auto loaded = CheckRunner::run(checks, {});
    ASSERT_EQ(loaded.size(), 1U);
    EXPECT_EQ(loaded.front().status, CheckStatus::Failed);
}

TEST_F(Presence, TheFakeLibraryIsNeverLoaded) {
    auto context = this->context(); // jlink.option = the fake J-Link library
    const CheckResult presence = runPresence(context);
    EXPECT_EQ(presence.status, CheckStatus::Ok);
    EXPECT_EQ(presence.result, "J-Link Software: found · SEGGER USB devices: 0");
    EXPECT_FALSE(fs::exists(context.instanceRoot)); // no library copy (ADR-0030)
    EXPECT_FALSE(context.facts->jlinkLibrary.has_value());
    EXPECT_EQ(context.facts->jlinkVersion, 0U);
}

TEST_F(Presence, NothingInstalledIsNotFoundAndStillOk) {
    auto context = this->context();
    context.jlink = hwio::jlink::LocatorOptions{};
    context.jlink.searchRoots = {root() / "SEGGER"}; // does not exist
    const CheckResult presence = runPresence(context);
    EXPECT_EQ(presence.status, CheckStatus::Ok);
    EXPECT_EQ(presence.title, "J-Link detection");
    EXPECT_EQ(presence.result, "J-Link Software: not found · SEGGER USB devices: 0");
    EXPECT_FALSE(presence.error.has_value());
    EXPECT_EQ(context.facts->jlinkPresence,
              (hwio::diag::JLinkPresence{.softwareFound = false, .usbDevices = 0}));
}

// D2: an override that is set but does not exist is not found, even with an installation that
// auto-discovery would find.
TEST_F(Presence, MissingOverrideIsNotFound) {
    for (const auto set :
         {&hwio::jlink::LocatorOptions::option, &hwio::jlink::LocatorOptions::environment,
          &hwio::jlink::LocatorOptions::setting}) {
        auto context = segger();
        context.jlink.*set = root() / "nonexistent" / jlinkLibraryName;
        EXPECT_FALSE(hwio::diag::detectJLink(context).softwareFound);
        EXPECT_EQ(runPresence(context).result,
                  "J-Link Software: not found · SEGGER USB devices: 0");
    }
}

TEST_F(Presence, CountsSeggerUsbDevices) {
    struct Row {
        UsbScan scan;
        std::size_t devices;
        std::string result;
    };
    const std::vector<Row> rows = {
        {.scan = devices(0), .devices = 0, .result = "found · SEGGER USB devices: 0"},
        {.scan = devices(1), .devices = 1, .result = "found · SEGGER USB devices: 1"},
        // Bounded by maxUsbProbeDevices (64).
        {.scan = devices(65), .devices = 64, .result = "found · SEGGER USB devices: 64"},
        // A failing scan (macOS: no scan; a cfgmgr32 error) counts as no device.
        {.scan = std::unexpected(hwio::makeError(ErrorCode::IoReadFailed, "not available")),
         .devices = 0,
         .result = "found · SEGGER USB devices: 0"},
    };
    for (const Row& row : rows) {
        auto fake = std::make_shared<hwio::test::FakeUsbProbeScanner>(row.scan);
        auto context = segger();
        context.usbScanner = fake;
        const CheckResult presence = runPresence(context);
        EXPECT_EQ(presence.status, CheckStatus::Ok) << row.result;
        EXPECT_EQ(presence.result, "J-Link Software: " + row.result);
        EXPECT_EQ(hwio::diag::detectJLink(context).usbDevices, row.devices) << row.result;
        EXPECT_EQ(fake->scanCount(), 2);
    }
}

// No dependency: it runs (and is Ok) when `jlink-software` fails.
TEST_F(Presence, RunsWhenJLinkSoftwareFails) {
    auto context = this->context();
    context.jlink = hwio::jlink::LocatorOptions{};
    context.jlink.option = root() / "nonexistent";
    scanner().setResult(devices(1));
    const auto results = run(context);
    EXPECT_EQ(find(results, "jlink-software").status, CheckStatus::Failed);
    EXPECT_EQ(find(results, "jlink-presence").status, CheckStatus::Ok);
    EXPECT_EQ(find(results, "jlink-presence").result,
              "J-Link Software: not found · SEGGER USB devices: 1");
}

} // namespace
