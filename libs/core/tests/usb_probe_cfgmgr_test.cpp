// The classification of SEGGER device nodes from the Windows Configuration Manager into J-Link
// probes, with a fake ICfgMgr (plan 0047 A2, ADR-0370). Runs on every platform.

#include "hwio/core/error.h"
#include "hwio/core/result.h"
#include "hwio/core/usb_probe_scanner.h"
#include "usb_probe_cfgmgr.h"

#include <gtest/gtest.h>

#include <cstdint>
#include <expected>
#include <format>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace {

using hwio::diag::CfgMgrNodeStatus;
using hwio::diag::UsbProbeDevice;
using Driver = UsbProbeDevice::Driver;

struct FakeNode {
    CfgMgrNodeStatus status;
    std::optional<std::string> service;
    std::optional<std::string> parent;
};

class FakeCfgMgr final : public hwio::diag::ICfgMgr {
public:
    void add(const std::string& id, FakeNode node) {
        m_order.push_back(id);
        m_nodes[id] = std::move(node);
    }
    void fail() { m_fail = true; }

    [[nodiscard]] hwio::Result<std::vector<std::string>> presentUsbDeviceIds() override {
        if (m_fail) {
            return std::unexpected(hwio::makeError(hwio::ErrorCode::IoReadFailed, "fake"));
        }
        return m_order;
    }
    [[nodiscard]] std::optional<CfgMgrNodeStatus> status(const std::string& id) override {
        return m_nodes.at(id).status;
    }
    [[nodiscard]] std::optional<std::string> service(const std::string& id) override {
        return m_nodes.at(id).service;
    }
    [[nodiscard]] std::optional<std::string> parentId(const std::string& id) override {
        return m_nodes.at(id).parent;
    }

private:
    std::vector<std::string> m_order;
    std::map<std::string, FakeNode> m_nodes;
    bool m_fail = false;
};

const CfgMgrNodeStatus ok{.started = true, .problem = 0};
CfgMgrNodeStatus problem(std::uint32_t code) { return {.started = false, .problem = code}; }

const std::string single = "USB\\VID_1366&PID_0101\\000801234567";
const std::string parent = "USB\\VID_1366&PID_1015\\000260012345";
const std::string vcom = "USB\\VID_1366&PID_1015&MI_00\\6&1A2B3C4D&0&0000";
const std::string jlink = "USB\\VID_1366&PID_1015&MI_02\\6&1A2B3C4D&0&0002";

std::vector<UsbProbeDevice> scan(FakeCfgMgr& fake) {
    auto result = hwio::diag::scanCfgMgr(fake);
    EXPECT_TRUE(result.has_value());
    return result.value_or(std::vector<UsbProbeDevice>{});
}

UsbProbeDevice scanOne(FakeCfgMgr& fake) {
    const auto devices = scan(fake);
    EXPECT_EQ(devices.size(), 1U);
    return devices.empty() ? UsbProbeDevice{} : devices.front();
}

void addComposite(FakeCfgMgr& fake, FakeNode jlinkNode) {
    fake.add(parent, {.status = ok, .service = "usbccgp", .parent = "USB\\ROOT_HUB30\\4&1"});
    fake.add(vcom, {.status = ok, .service = "usbser", .parent = parent});
    jlinkNode.parent = parent;
    fake.add(jlink, std::move(jlinkNode));
}

TEST(UsbProbeCfgMgr, ListErrorIsPassedOn) {
    FakeCfgMgr fake;
    fake.fail();
    EXPECT_FALSE(hwio::diag::scanCfgMgr(fake).has_value());
}

TEST(UsbProbeCfgMgr, NoDevices) {
    FakeCfgMgr fake;
    EXPECT_TRUE(scan(fake).empty());
}

TEST(UsbProbeCfgMgr, OneWorkingDevice) {
    FakeCfgMgr fake;
    fake.add(single, {.status = ok, .service = "JLink", .parent = std::nullopt});
    const auto device = scanOne(fake);
    EXPECT_EQ(device.instanceId, single);
    EXPECT_EQ(device.productId, 0x0101);
    EXPECT_EQ(device.serialNumber, std::optional<std::uint32_t>(801234567));
    EXPECT_EQ(device.driver, Driver::Working);
    EXPECT_NE(device.driverDetail.find("JLink"), std::string::npos);
}

TEST(UsbProbeCfgMgr, ProblemCodes) {
    const std::vector<std::pair<std::uint32_t, Driver>> cases = {
        {1, Driver::Missing}, {10, Driver::Problem}, {28, Driver::Missing}, {43, Driver::Problem}};
    for (const auto& [code, expected] : cases) {
        FakeCfgMgr fake;
        fake.add(single,
                 {.status = problem(code), .service = std::nullopt, .parent = std::nullopt});
        const auto device = scanOne(fake);
        EXPECT_EQ(device.driver, expected) << code;
        EXPECT_EQ(device.problemCode, std::optional<std::uint32_t>(code));
        EXPECT_NE(device.driverDetail.find(std::format("problem code {}", code)), std::string::npos)
            << device.driverDetail;
    }
}

TEST(UsbProbeCfgMgr, NoServiceIsMissing) {
    FakeCfgMgr fake;
    fake.add(single, {.status = {.started = false, .problem = 0},
                      .service = std::nullopt,
                      .parent = std::nullopt});
    const auto device = scanOne(fake);
    EXPECT_EQ(device.driver, Driver::Missing);
    EXPECT_EQ(device.driverDetail, "no driver");
    EXPECT_FALSE(device.problemCode.has_value());
}

TEST(UsbProbeCfgMgr, CompositeWithoutJLinkDriverIsMissing) {
    FakeCfgMgr fake;
    addComposite(fake, {.status = problem(28), .service = std::nullopt, .parent = std::nullopt});
    const auto device = scanOne(fake);
    EXPECT_EQ(device.instanceId, parent);
    EXPECT_EQ(device.productId, 0x1015);
    EXPECT_EQ(device.serialNumber, std::optional<std::uint32_t>(260012345));
    EXPECT_EQ(device.driver, Driver::Missing);
    EXPECT_NE(device.driverDetail.find("problem code 28"), std::string::npos);
    EXPECT_NE(device.driverDetail.find("usbccgp"), std::string::npos);
    EXPECT_NE(device.driverDetail.find("usbser"), std::string::npos);
}

TEST(UsbProbeCfgMgr, StartedStorageAndHidInterfacesAreNotWorking) {
    FakeCfgMgr fake;
    addComposite(fake, {.status = problem(28), .service = std::nullopt, .parent = std::nullopt});
    fake.add("USB\\VID_1366&PID_1015&MI_03\\7&1",
             {.status = ok, .service = "USBSTOR", .parent = parent});
    fake.add("USB\\VID_1366&PID_1015&MI_04\\7&2",
             {.status = ok, .service = "HidUsb", .parent = parent});
    EXPECT_EQ(scanOne(fake).driver, Driver::Missing);
}

TEST(UsbProbeCfgMgr, CompositeWithWorkingJLinkInterfaceIsWorking) {
    FakeCfgMgr fake;
    addComposite(fake, {.status = ok, .service = "WinUSB", .parent = std::nullopt});
    EXPECT_EQ(scanOne(fake).driver, Driver::Working);
}

TEST(UsbProbeCfgMgr, GenericServiceAloneIsNotWorking) {
    FakeCfgMgr fake;
    fake.add(single, {.status = ok, .service = "USBSER", .parent = std::nullopt});
    EXPECT_EQ(scanOne(fake).driver, Driver::Missing);
}

TEST(UsbProbeCfgMgr, NonSeggerDevicesAreIgnored) {
    FakeCfgMgr fake;
    fake.add("USB\\VID_0483&PID_374B\\0670FF",
             {.status = ok, .service = "WinUSB", .parent = std::nullopt});
    fake.add("USB\\ROOT_HUB30\\4&1", {.status = ok, .service = "USBHUB3", .parent = std::nullopt});
    EXPECT_TRUE(scan(fake).empty());
}

TEST(UsbProbeCfgMgr, AtMost64Devices) {
    FakeCfgMgr fake;
    for (int i = 0; i < 70; ++i) {
        fake.add(std::format("USB\\VID_1366&PID_0101\\{}", 1000 + i),
                 {.status = ok, .service = "JLink", .parent = std::nullopt});
    }
    EXPECT_EQ(scan(fake).size(), hwio::diag::maxUsbProbeDevices);
}

TEST(UsbProbeCfgMgr, LongIdIsTruncated) {
    FakeCfgMgr fake;
    const std::string id = "usb\\vid_1366&pid_0101\\" + std::string(300, 'A');
    fake.add(id, {.status = ok, .service = "JLink", .parent = std::nullopt});
    EXPECT_EQ(scanOne(fake).instanceId.size(), hwio::diag::maxUsbProbeIdLength);
}

} // namespace
