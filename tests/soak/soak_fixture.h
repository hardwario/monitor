#pragma once

// The common part of the soak tests (plan/features/0082 B1): the duration, a registry in a
// temporary directory and the loop of the reconnect tests.

#include "fake_usb_probe_scanner.h"
#include "hwio/device/session_registry.h"
#include "process_usage.h"
#include "session_test_support.h"

#include <QTemporaryDir>
#include <QtEnvironmentVariables>

#include <gtest/gtest.h>

#include <chrono>
#include <cstddef>
#include <filesystem>
#include <functional>
#include <iostream>
#include <memory>

namespace hwio::soak {

using Clock = std::chrono::steady_clock;

class Soak : public ::testing::Test {
protected:
    void SetUp() override {
        if (!qEnvironmentVariableIsSet("HWIO_SOAK_MINUTES")) {
            GTEST_SKIP() << "soak test; set HWIO_SOAK_MINUTES to run it";
        }
        if (!processUsage()) {
            GTEST_SKIP() << "soak test; needs /proc (Linux)";
        }
        bool ok = false;
        m_duration = std::chrono::minutes(qEnvironmentVariable("HWIO_SOAK_MINUTES").toUInt(&ok));
        ASSERT_TRUE(ok && m_duration >= std::chrono::minutes(2))
            << "HWIO_SOAK_MINUTES must be a number, at least 2";
        ASSERT_TRUE(m_dir.isValid());
    }

    [[nodiscard]] std::chrono::seconds duration() const { return m_duration; }
    [[nodiscard]] std::filesystem::path root() const { return {m_dir.path().toStdString()}; }

    [[nodiscard]] device::RegistryOptions registryOptions() const {
        return {.instanceRoot = root() / "instances",
                .lockDirectory = root() / "locks",
                .consoleDirectory = root() / "console",
                .usbScanner = std::make_shared<test::FakeUsbProbeScanner>(),
                .usbSysfsRoot = root() / "sys",
                .usbDevRoot = root() / "dev"};
    }

    // SetUp() has checked that it can be read.
    [[nodiscard]] static ProcessUsage currentUsage() {
        return processUsage().value_or(ProcessUsage{});
    }

    // Repeats `cycle` (one open ... close; it reports its own failures) for the duration and
    // expects the numbers of threads and file handles to return to those after the first cycles,
    // which create what Qt and the backend keep for the life of the process.
    void repeatWithoutLeaks(const std::function<void()>& cycle) const {
        constexpr int warmUpCycles = 5;
        for (int i = 0; i < warmUpCycles && !HasFailure(); ++i) {
            cycle();
        }
        device::test::spin(settleTime);
        const ProcessUsage start = currentUsage();
        std::size_t cycles = 0;
        for (const auto end = Clock::now() + duration(); Clock::now() < end && !HasFailure();
             ++cycles) {
            cycle();
        }
        // What a closed session still ends in the background gets a moment for it.
        const auto returned = [&start] {
            const ProcessUsage now = currentUsage();
            return now.threads <= start.threads && now.handles <= start.handles;
        };
        EXPECT_TRUE(device::test::waitFor(returned));
        const ProcessUsage stop = currentUsage();
        std::cout << "cycles: " << cycles << ", threads: " << start.threads << " -> "
                  << stop.threads << ", handles: " << start.handles << " -> " << stop.handles
                  << ", resident KiB: " << start.residentKib << " -> " << stop.residentKib << '\n';
        EXPECT_LE(stop.threads, start.threads) << "threads after " << cycles << " cycles";
        EXPECT_LE(stop.handles, start.handles) << "file handles after " << cycles << " cycles";
        EXPECT_GT(cycles, 10U);
    }

private:
    static constexpr std::chrono::milliseconds settleTime{2000};

    std::chrono::seconds m_duration{0};
    QTemporaryDir m_dir;
};

} // namespace hwio::soak
