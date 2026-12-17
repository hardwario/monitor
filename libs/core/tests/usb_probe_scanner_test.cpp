// The sysfs J-Link presence scanner on a temporary tree, and the fake scanner (plan 0047 A1).

#include "fake_usb_probe_scanner.h"
#include "hwio/core/error.h"
#include "hwio/core/usb_probe_scanner.h"

#include <QTemporaryDir>
#include <QtSystemDetection>

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <format>
#include <fstream>
#include <optional>
#include <string>
#include <vector>

namespace {

namespace fs = std::filesystem;
using hwio::diag::UsbProbeDevice;

class UsbProbeScannerSysfs : public ::testing::Test {
protected:
    [[nodiscard]] fs::path root() const { return {m_dir.path().toStdString()}; }

    void addEntry(const std::string& name, const std::string& vendor, bool device = true,
                  const std::string& product = "0101",
                  const std::optional<std::string>& serial = std::nullopt) const {
        const fs::path dir = root() / "bus/usb/devices" / name;
        fs::create_directories(dir);
        std::ofstream(dir / "idVendor") << vendor << "\n";
        std::ofstream(dir / "idProduct") << product << "\n";
        if (device) {
            std::ofstream(dir / "busnum") << "1\n";
            std::ofstream(dir / "devnum") << "4\n";
        }
        if (serial) {
            std::ofstream(dir / "serial") << *serial << "\n";
        }
    }

    [[nodiscard]] std::vector<UsbProbeDevice> scanSorted() const {
        auto result = hwio::diag::sysfsUsbProbeScanner(root())->scan();
        EXPECT_TRUE(result.has_value());
        auto devices = result.value_or(std::vector<UsbProbeDevice>{});
        std::ranges::sort(devices, {}, &UsbProbeDevice::instanceId);
        return devices;
    }

private:
    QTemporaryDir m_dir;
};

TEST_F(UsbProbeScannerSysfs, MissingDirectoryIsReadError) {
    auto result = hwio::diag::sysfsUsbProbeScanner(root() / "nothing")->scan();
    ASSERT_FALSE(result.has_value());
    EXPECT_EQ(result.error().code, hwio::ErrorCode::IoReadFailed);
}

TEST_F(UsbProbeScannerSysfs, EmptyTreeHasNoDevices) {
    fs::create_directories(root() / "bus/usb/devices");
    EXPECT_TRUE(scanSorted().empty());
}

TEST_F(UsbProbeScannerSysfs, ListsSeggerDevicesOnly) {
    addEntry("1-2", "1366", true, "1015", "000801234567");
    // An interface entry ("1-2:1.0" in sysfs; ':' is not allowed in a Windows file name).
    addEntry("1-2_1.0", "1366", false);
    addEntry("1-3", "0483");
    addEntry("2-1", "1366", true, "0105", "ABC");
    const auto devices = scanSorted();
    ASSERT_EQ(devices.size(), 2U);
    EXPECT_EQ(devices[0].instanceId, "1-2");
    EXPECT_EQ(devices[0].productId, 0x1015);
    EXPECT_EQ(devices[0].serialNumber, std::optional<std::uint32_t>(801234567));
    EXPECT_EQ(devices[0].driver, UsbProbeDevice::Driver::NotApplicable);
    EXPECT_EQ(devices[1].instanceId, "2-1");
    EXPECT_EQ(devices[1].productId, 0x0105);
    EXPECT_FALSE(devices[1].serialNumber.has_value());
}

TEST_F(UsbProbeScannerSysfs, AtMost64Devices) {
    for (int i = 0; i < 70; ++i) {
        addEntry(std::format("1-{}", i), "1366");
    }
    EXPECT_EQ(scanSorted().size(), hwio::diag::maxUsbProbeDevices);
}

// Plan 0047 (Tests): on Windows (the CI runner has no SEGGER device) the real cfgmgr32 scanner
// works; a developer's J-Link may be plugged in, so the list is not checked. Elsewhere the platform
// scanner reads this machine (macOS: not available), so it is not run there.
TEST(UsbProbeScannerPlatform, WindowsScanSucceeds) {
#ifdef Q_OS_WIN
    const auto scanner = hwio::diag::platformUsbProbeScanner();
    ASSERT_NE(scanner, nullptr);
    const auto devices = scanner->scan();
    EXPECT_TRUE(devices.has_value()) << devices.error().detail;
#else
    GTEST_SKIP() << "Windows only";
#endif
}

TEST(FakeUsbProbeScanner, ReturnsResultAndCountsScans) {
    hwio::test::FakeUsbProbeScanner fake;
    EXPECT_TRUE(fake.scan().value().empty());
    UsbProbeDevice device;
    device.instanceId = "x";
    fake.setResult(std::vector{device});
    EXPECT_EQ(fake.scan().value().size(), 1U);
    EXPECT_EQ(fake.scanCount(), 2);
}

} // namespace
