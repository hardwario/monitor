// noProbeError() / driverMissingError(): the refined error when the J-Link library lists no
// probe (plan 0047 A3, ADR-0441).

#include "hwio/core/error.h"
#include "hwio/core/result.h"
#include "hwio/core/usb_probe_scanner.h"

#include <gtest/gtest.h>

#include <cstdint>
#include <expected>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace {

using hwio::ErrorCode;
using hwio::diag::noProbeError;
using hwio::diag::UsbProbeDevice;
using Driver = UsbProbeDevice::Driver;
using Scan = hwio::Result<std::vector<UsbProbeDevice>>;

UsbProbeDevice device(std::string id, Driver driver,
                      std::optional<std::uint32_t> problemCode = std::nullopt,
                      std::string driverDetail = {}) {
    UsbProbeDevice result;
    result.instanceId = std::move(id);
    result.driver = driver;
    result.problemCode = problemCode;
    result.driverDetail = std::move(driverDetail);
    return result;
}

bool contains(const std::string& text, const std::string& part) {
    return text.find(part) != std::string::npos;
}

TEST(NoProbeError, ScanFailedIsThePlainNotFound) {
    const Scan scan = std::unexpected(hwio::makeError(ErrorCode::IoReadFailed, "n/a"));
    EXPECT_EQ(noProbeError(scan), hwio::makeError(ErrorCode::ProbeNotFound));
}

TEST(NoProbeError, NoDeviceAddsTheDataCableHint) {
    const hwio::Error plain = hwio::makeError(ErrorCode::ProbeNotFound);
    const hwio::Error error = noProbeError(Scan(std::vector<UsbProbeDevice>{}));
    EXPECT_EQ(error.code, ErrorCode::ProbeNotFound);
    EXPECT_EQ(error.message, plain.message);
    EXPECT_EQ(error.cause, plain.cause);
    EXPECT_EQ(error.suggestion, plain.suggestion +
                                    " Use a cable that carries data and plug the J-Link directly "
                                    "into the computer.");
    // Plan 0050 (ADR-0374): the English texts (MCP) carry the same refinement.
    EXPECT_EQ(error.suggestionEn, error.suggestion);
}

TEST(NoProbeError, MissingDriverWithoutCodeIsDriverMissing) {
    const hwio::Error error =
        noProbeError(Scan(std::vector{device(R"(USB\VID_1366&PID_1015\260012345)", Driver::Missing,
                                             std::nullopt, "no driver; services: usbccgp")}));
    EXPECT_EQ(error.code, ErrorCode::ProbeDriverMissing);
    EXPECT_EQ(error.message, "Windows sees a J-Link, but the SEGGER USB driver is not working.");
    EXPECT_EQ(error.cause, "The J-Link USB driver was not installed with the J-Link Software, or "
                           "Windows reports a problem with it (no driver).");
    EXPECT_EQ(error.causeEn, error.cause); // ADR-0374
    EXPECT_TRUE(contains(error.suggestion, "Install USB Driver for J-Link")) << error.suggestion;
    EXPECT_TRUE(contains(error.detail, R"(USB\VID_1366&PID_1015\260012345)")) << error.detail;
    EXPECT_TRUE(contains(error.detail, "usbccgp")) << error.detail;
}

TEST(NoProbeError, ProblemCodesGiveTheShortReason) {
    const hwio::Error disabled =
        noProbeError(Scan(std::vector{device("a", Driver::Problem, 22, "problem code 22")}));
    EXPECT_EQ(disabled.code, ErrorCode::ProbeDriverMissing);
    EXPECT_TRUE(contains(disabled.cause, "(driver disabled)")) << disabled.cause;
    EXPECT_TRUE(contains(disabled.detail, "problem code 22")) << disabled.detail;

    const hwio::Error code28 =
        noProbeError(Scan(std::vector{device("b", Driver::Missing, 28, "problem code 28")}));
    EXPECT_EQ(code28.code, ErrorCode::ProbeDriverMissing);
    EXPECT_TRUE(contains(code28.cause, "(Windows problem code 28)")) << code28.cause;

    const hwio::Error code43 = noProbeError(Scan(std::vector{device("c", Driver::Problem, 43)}));
    EXPECT_TRUE(contains(code43.cause, "(Windows problem code 43)")) << code43.cause;
    EXPECT_EQ(code43.causeEn, code43.cause); // ADR-0374
}

TEST(NoProbeError, WorkingOrLinuxDeviceIsConnectedButNotListed) {
    for (const Driver driver : {Driver::Working, Driver::NotApplicable}) {
        const hwio::Error error =
            noProbeError(Scan(std::vector{device("1-4", driver), device("1-5", driver)}));
        EXPECT_EQ(error.code, ErrorCode::ProbeNotFound);
        EXPECT_EQ(error.message, hwio::makeError(ErrorCode::ProbeNotFound).message);
        EXPECT_EQ(error.cause,
                  "The J-Link is connected, but the J-Link Software does not list it.");
        EXPECT_EQ(error.suggestion, "Close other programs that use the J-Link, unplug it and plug "
                                    "it in again. If it stays, check it with SEGGER J-Link "
                                    "Commander.");
        EXPECT_EQ(error.causeEn, error.cause);           // ADR-0374
        EXPECT_EQ(error.suggestionEn, error.suggestion); // ADR-0374
        EXPECT_TRUE(contains(error.detail, "1-4") && contains(error.detail, "1-5")) << error.detail;
    }
}

TEST(NoProbeError, AWorkingProbeWinsOverABrokenOne) {
    const hwio::Error error =
        noProbeError(Scan(std::vector{device("a", Driver::Missing), device("b", Driver::Working)}));
    EXPECT_EQ(error.code, ErrorCode::ProbeNotFound);
    EXPECT_TRUE(contains(error.cause, "does not list it")) << error.cause;
}

TEST(NoProbeError, DriverMissingErrorListsOnlyBrokenDevices) {
    const hwio::Error error = hwio::diag::driverMissingError(
        {device("ok", Driver::Working), device("bad", Driver::Problem, 10, "problem code 10")});
    EXPECT_EQ(error.code, ErrorCode::ProbeDriverMissing);
    EXPECT_EQ(error.detail, "bad (problem code 10)");
    EXPECT_TRUE(contains(error.cause, "(Windows problem code 10)")) << error.cause;
}

} // namespace
