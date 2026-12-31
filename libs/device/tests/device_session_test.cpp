// DeviceSession with an in-process scripted J-Link (plan/features/0002, phase D1). Run under
// ASan/UBSan and TSan by the sanitizer presets.

#include "fake_clock.h"
#include "fake_usb_probe_scanner.h"
#include "hwio/core/error.h"
#include "hwio/core/result.h"
#include "hwio/core/usb_probe_scanner.h"
#include "hwio/device/console_line.h"
#include "hwio/device/console_log.h"
#include "hwio/device/console_session.h"
#include "hwio/device/device_session.h"
#include "hwio/device/firmware_identity.h"
#include "hwio/device/operation.h"
#include "hwio/device/probe_lock.h"
#include "hwio/device/profile.h"
#include "hwio/device/session_events.h"
#include "hwio/device/session_registry.h"
#include "hwio/hw/jlink/clock.h"
#include "hwio/hw/jlink/jlink_api.h"
#include "hwio/hw/jlink/library_locator.h"
#include "hwio/hw/jlink/types.h"
#include "scripted_api.h"
#include "session_internal.h"
#include "session_test_support.h"

#include <QCoreApplication>
#include <QTemporaryDir>

#include <gtest/gtest.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <fstream>
#include <functional>
#include <memory>
#include <optional>
#include <sstream>
#include <stop_token>
#include <string>
#include <system_error>
#include <thread>
#include <utility>
#include <vector>

namespace {

namespace fs = std::filesystem;
using hwio::ErrorCode;
using hwio::device::Channel;
using hwio::device::ConnectionState;
using hwio::device::ConsoleSession;
using hwio::device::DeviceSession;
using hwio::device::Direction;
using hwio::device::LineSource;
using hwio::device::SessionOptions;
using hwio::device::SessionRegistry;
using hwio::device::detail::OpenHooks;
using hwio::device::test::Recorder;
using hwio::device::test::ScriptedApi;
using hwio::device::test::ScriptedTarget;
using hwio::device::test::spin;
using hwio::device::test::waitFor;

constexpr std::uint32_t defaultSerial = 801000001;

class Session : public ::testing::Test {
protected:
    Session()
        : m_registry(std::make_unique<SessionRegistry>(hwio::device::RegistryOptions{
              .instanceRoot = root() / "instances",
              .lockDirectory = root() / "locks",
              .consoleDirectory = root() / "console",
              .usbScanner = std::make_shared<hwio::test::FakeUsbProbeScanner>()})) {}

    [[nodiscard]] fs::path root() const { return {m_dir.path().toStdString()}; }

    [[nodiscard]] static SessionOptions options() {
        SessionOptions options;
        options.profile = hwio::device::ProfileRegistry::find("chester");
        options.targetId = "app";
        options.speedKhz = 2000;
        options.latencyMs = 5;
        options.consoleFile = fs::path(); // no console file unless a test wants one
        return options;
    }

    // Short timings so that the ADR-0034 rules run in milliseconds.
    [[nodiscard]] OpenHooks hooks(std::shared_ptr<ScriptedTarget> target = nullptr) {
        if (!target) {
            target = m_target;
        }
        OpenHooks hooks;
        hooks.apiFactory = [target,
                            this]() -> hwio::Result<std::unique_ptr<hwio::jlink::IJLinkApi>> {
            ++m_loads;
            if (m_simulatedTime) {
                m_clock.advance(m_loadDelay.load());
            } else {
                std::this_thread::sleep_for(m_loadDelay.load());
            }
            if (m_loadError) {
                return std::unexpected(hwio::makeError(ErrorCode::DependencyJLinkNotFound));
            }
            return std::make_unique<ScriptedApi>(target);
        };
        hooks.timing.powerCheckInterval = std::chrono::milliseconds(20);
        hooks.timing.reconnectInterval = m_reconnectInterval;
        hooks.timing.probe.connectRetryDelay = m_connectRetryDelay;
        // Long enough not to expire under sanitizers; tests of the deadline shorten it (R19).
        hooks.timing.rtt.attachDeadline = m_attachDeadline;
        hooks.timing.rtt.pollInterval = std::chrono::milliseconds(5);
        hooks.timing.rtt.loggerWait = m_loggerWait;
        hooks.timing.rtt.staleRetryDelay = std::chrono::milliseconds(5);
        hooks.timing.rtt.writeTimeout = std::chrono::milliseconds(100);
        // ADR-0425: a short boot settle; its own tests set longer values.
        hooks.timing.bootQuiet = m_bootQuiet;
        hooks.timing.bootSettleMax = m_bootSettleMax;
        hooks.cycles = m_cycles;
        hooks.usbScanner = m_usbScanner;
        hooks.clock = m_simulatedTime ? &m_clock : nullptr;
        return hooks;
    }

    hwio::Result<std::unique_ptr<DeviceSession>> open(SessionOptions opts) {
        return hwio::device::detail::openSession(*m_registry, hwio::jlink::LibraryLocation{},
                                                 std::move(opts), hooks());
    }

    std::unique_ptr<DeviceSession> openConnected(SessionOptions opts, Recorder*& recorder) {
        auto session = open(std::move(opts));
        EXPECT_TRUE(session) << session.error().message;
        if (!session) {
            return nullptr;
        }
        m_recorders.push_back(std::make_unique<Recorder>(**session));
        recorder = m_recorders.back().get();
        EXPECT_TRUE(waitFor([&] { return recorder->reached(ConnectionState::Connected); }))
            << (recorder->connections.empty() || !recorder->connections.back().error
                    ? std::string("no error")
                    : recorder->connections.back().error.value_or(hwio::Error{}).detail);
        return std::move(*session);
    }

    [[nodiscard]] ScriptedTarget& target() { return *m_target; }
    [[nodiscard]] SessionRegistry& registry() { return *m_registry; }
    // Plan 0047: the USB scan of the sessions (read after the worker reported its state).
    [[nodiscard]] hwio::test::FakeUsbProbeScanner& usbScanner() { return *m_usbScanner; }
    void destroyRegistry() { m_registry = nullptr; }
    [[nodiscard]] int loadCount() const { return m_loads.load(); }
    void setLoadDelay(std::chrono::milliseconds delay) { m_loadDelay = delay; }
    // Plan 0083 (ADR-0534): the sessions opened from now on, and the load, open and connect delays,
    // run on simulated time. Only the waits on the command queue stay in real time.
    void useSimulatedTime() {
        m_simulatedTime = true;
        target().set([this](ScriptedTarget& t) { t.clock = &m_clock; });
    }
    [[nodiscard]] hwio::jlink::Clock::TimePoint simulatedNow() const { return m_clock.now(); }
    void setLoadError(bool fail) { m_loadError = fail; }
    void useShortAttachDeadline() { m_attachDeadline = std::chrono::milliseconds(400); }
    void setAttachDeadline(std::chrono::milliseconds deadline) { m_attachDeadline = deadline; }
    void setConnectRetryDelay(std::chrono::milliseconds delay) { m_connectRetryDelay = delay; }
    void setLoggerWait(std::chrono::milliseconds wait) { m_loggerWait = wait; }
    void setBootSettle(std::chrono::milliseconds quiet, std::chrono::milliseconds max) {
        m_bootQuiet = quiet;
        m_bootSettleMax = max;
    }
    void setReconnectInterval(std::chrono::milliseconds interval) {
        m_reconnectInterval = interval;
    }
    [[nodiscard]] std::chrono::milliseconds reconnectInterval() const {
        return m_reconnectInterval;
    }
    // Worker loop iterations of the sessions opened by this test (review R40).
    [[nodiscard]] std::uint64_t cycles() const { return m_cycles->load(); }

    // Runs the event loop until the target counter `field` grew by `delta` (an observable
    // condition instead of a fixed sleep, review R19).
    bool waitForCount(int ScriptedTarget::* field, int delta) {
        const auto read = [field](ScriptedTarget& t) { return t.*field; };
        const int start = target().get(read);
        return waitFor([&] { return target().get(read) >= start + delta; });
    }
    // Waits (without draining) until the terminal output was read and the worker started later
    // read cycles, i.e. every line of that read is in the event queue.
    bool waitUntilOutputEmitted() {
        const auto reads = [](ScriptedTarget& t) { return t.rttReads; };
        if (!waitWithoutEvents([this] {
                return target().get([](ScriptedTarget& t) { return t.pending[0].empty(); });
            })) {
            return false;
        }
        const int start = target().get(reads);
        return waitWithoutEvents([&] { return target().get(reads) >= start + 3; });
    }
    // Waits WITHOUT running the event loop (the owner thread does not drain the session).
    static bool waitWithoutEvents(const std::function<bool()>& done) {
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
        while (!done()) {
            if (std::chrono::steady_clock::now() >= deadline) {
                return false;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        return true;
    }

private:
    QTemporaryDir m_dir;
    hwio::jlink::test::FakeClock m_clock; // useSimulatedTime(); outlives the sessions
    bool m_simulatedTime = false;         // set before a session is opened
    std::shared_ptr<ScriptedTarget> m_target = std::make_shared<ScriptedTarget>();
    std::unique_ptr<SessionRegistry> m_registry;
    std::vector<std::unique_ptr<Recorder>> m_recorders;
    std::atomic<int> m_loads{0};
    std::atomic<std::chrono::milliseconds> m_loadDelay{std::chrono::milliseconds(0)};
    std::atomic<bool> m_loadError{false};
    std::chrono::milliseconds m_attachDeadline{5000};
    std::chrono::milliseconds m_connectRetryDelay{5};
    std::chrono::milliseconds m_loggerWait{50};
    std::chrono::milliseconds m_bootQuiet{20};
    std::chrono::milliseconds m_bootSettleMax{200};
    std::chrono::milliseconds m_reconnectInterval{60};
    std::shared_ptr<std::atomic<std::uint64_t>> m_cycles =
        std::make_shared<std::atomic<std::uint64_t>>(0);
    std::shared_ptr<hwio::test::FakeUsbProbeScanner> m_usbScanner =
        std::make_shared<hwio::test::FakeUsbProbeScanner>();
};

TEST_F(Session, ConnectsAndDeliversLines) {
    Recorder* events = nullptr;
    auto session = openConnected(options(), events);
    ASSERT_TRUE(session);
    ASSERT_GE(events->connections.size(), 2U);
    EXPECT_EQ(events->connections.front().state, ConnectionState::Connecting);
    EXPECT_EQ(session->probe().serialNumber, defaultSerial); // set before Connected
    EXPECT_EQ(session->probe().product, "Test Probe");

    target().output(0, "uart:~$ hello\r\n# [00:00:00.010] <wrn> app: legacy log\n");
    target().output(1, "[00:00:01.234,000] <inf> app: Build version: v3.1.0\n");
    ASSERT_TRUE(waitFor([&] { return events->lines.size() >= 3; }));
    EXPECT_EQ(events->texts(Channel::Shell, Direction::Out),
              (std::vector<std::string>{"uart:~$ hello"}));
    const auto logs = events->texts(Channel::Log, Direction::Out);
    ASSERT_EQ(logs.size(), 2U);
    EXPECT_EQ(session->log().lastSeq(), 3U);
    EXPECT_EQ(events->lines.back().seq, 3U);
}

// M5 (ADR-0079): DeviceSession is a ConsoleSession.
TEST_F(Session, IsAConsoleSessionWithAllCapabilities) {
    Recorder* events = nullptr;
    auto session = openConnected(options(), events);
    ASSERT_TRUE(session);
    hwio::device::ConsoleSession& console = *session;
    const hwio::device::SessionIdentity identity = console.identity();
    EXPECT_EQ(identity.transport, hwio::device::Transport::JLink);
    EXPECT_EQ(identity.id, std::to_string(defaultSerial));
    EXPECT_EQ(identity.displayName, "J-Link " + std::to_string(defaultSerial));
    EXPECT_TRUE(console.capabilities().testFlag(hwio::device::Capability::Reset));
    EXPECT_TRUE(console.capabilities().testFlag(hwio::device::Capability::LogChannel));
    EXPECT_TRUE(console.capabilities().testFlag(hwio::device::Capability::Operations));
    EXPECT_EQ(console.consoleTargetId(), "app");
    EXPECT_EQ(&console.profile(), &session->profile());
    EXPECT_EQ(console.connection().state, ConnectionState::Connected);
    EXPECT_EQ(console.connection().transport, hwio::device::Transport::JLink);
    EXPECT_FALSE(console.connection().mtu.has_value());
    console.close();
    console.close(); // idempotent
    EXPECT_EQ(registry().sessionCount(), 0U);
}

TEST_F(Session, SendLineEchoesOnlyAfterTheWrite) {
    Recorder* events = nullptr;
    target().set([](ScriptedTarget& t) { t.responses["version"] = "Firmware version: v3.1.0\n"; });
    auto session = openConnected(options(), events);
    ASSERT_TRUE(session);
    ASSERT_TRUE(session->sendLine("version"));
    ASSERT_TRUE(waitFor([&] { return events->lines.size() >= 2; }));
    EXPECT_EQ(target().written(), "version\n");
    EXPECT_EQ(events->lines[0].dir, Direction::In);
    EXPECT_EQ(events->lines[0].text, "version");
    EXPECT_EQ(events->lines[1].text, "Firmware version: v3.1.0");
}

TEST_F(Session, LongLinesAreWrittenInDownBufferChunks) {
    Recorder* events = nullptr;
    auto session = openConnected(options(), events);
    ASSERT_TRUE(session);
    const std::string command(100, 'a');
    ASSERT_TRUE(session->sendLine(command));
    ASSERT_TRUE(waitFor([&] { return !events->lines.empty(); }));
    EXPECT_EQ(target().written(), command + "\n");
}

TEST_F(Session, WriteStallReportsDisconnectAndDataReconnects) {
    Recorder* events = nullptr;
    auto session = openConnected(options(), events);
    ASSERT_TRUE(session);
    target().set([](ScriptedTarget& t) { t.writeStall = true; });
    ASSERT_TRUE(session->sendLine("version"));
    ASSERT_TRUE(waitFor([&] { return events->reached(ConnectionState::Disconnected); }));
    ASSERT_TRUE(events->connections.back().error.has_value());
    EXPECT_EQ(events->connections.back().error.value_or(hwio::Error{}).code,
              ErrorCode::TargetRttWriteTimeout);
    EXPECT_TRUE(events->texts(Channel::Shell, Direction::In).empty()); // never echoed
    target().output(0, "alive\n");
    ASSERT_TRUE(waitFor([&] { return events->reached(ConnectionState::Connected); }));
}

TEST_F(Session, ReadFailureReportsDisconnectOnceAndDataClearsIt) {
    Recorder* events = nullptr;
    auto session = openConnected(options(), events);
    ASSERT_TRUE(session);
    target().set([](ScriptedTarget& t) { t.readFails = true; });
    ASSERT_TRUE(waitFor([&] { return events->reached(ConnectionState::Disconnected); }));
    EXPECT_EQ(events->connections.back().error.value_or(hwio::Error{}).code,
              ErrorCode::TargetRttReadFailed);
    // Many failing reads, still one event (state events only on change).
    ASSERT_TRUE(waitForCount(&ScriptedTarget::rttReads, 20));
    EXPECT_EQ(events->count(ConnectionState::Disconnected), 1);
    target().set([](ScriptedTarget& t) { t.readFails = false; });
    ASSERT_TRUE(waitForCount(&ScriptedTarget::rttReads, 10));
    EXPECT_TRUE(events->reached(ConnectionState::Disconnected)); // empty reads do not clear it
    target().output(0, "back\n");
    ASSERT_TRUE(waitFor([&] { return events->reached(ConnectionState::Connected); }));
}

TEST_F(Session, PowerLossAfterAHealthyReadingIsDisconnect) {
    Recorder* events = nullptr;
    auto session = openConnected(options(), events);
    ASSERT_TRUE(session);
    ASSERT_TRUE(waitForCount(&ScriptedTarget::hwStatusCalls, 1)); // a healthy VTref reading
    target().set([](ScriptedTarget& t) { t.vtref = 0; });
    ASSERT_TRUE(waitFor([&] { return events->reached(ConnectionState::Disconnected); }));
    EXPECT_EQ(events->connections.back().error.value_or(hwio::Error{}).code,
              ErrorCode::TargetNoPower);
    EXPECT_EQ(events->connections.back().error.value_or(hwio::Error{}).message,
              "The device has no power (0 mV).");
}

TEST_F(Session, ProbeThatAlwaysReportsZeroVoltsNeverTrips) {
    target().set([](ScriptedTarget& t) { t.reportedVtref = 0; }); // cannot measure VTref
    Recorder* events = nullptr;
    auto session = openConnected(options(), events);
    ASSERT_TRUE(session);
    ASSERT_TRUE(waitForCount(&ScriptedTarget::hwStatusCalls, 3)); // several power checks
    EXPECT_EQ(events->count(ConnectionState::Disconnected), 0);
    EXPECT_TRUE(events->reached(ConnectionState::Connected));
}

// Review R21: a probe that always reports 0 mV and a cable glitch (reads and connects fail). The
// failed connects are target.connect_failed, never target.no_power, the power gate stays off and
// auto-reconnect keeps retrying until the target connects again.
TEST_F(Session, AlwaysZeroVoltProbeWithACableGlitchKeepsRetryingAndRecovers) {
    target().set([](ScriptedTarget& t) { t.reportedVtref = 0; });
    SessionOptions opts = options();
    opts.autoReconnect = true;
    Recorder* events = nullptr;
    auto session = openConnected(opts, events);
    ASSERT_TRUE(session);
    target().set([](ScriptedTarget& t) {
        t.readFails = true;
        t.connectFailures = 1000; // the flat cable is off
    });
    ASSERT_TRUE(waitFor([&] {
        return events->reached(ConnectionState::Disconnected) &&
               events->connections.back().error.value_or(hwio::Error{}).code ==
                   ErrorCode::TargetConnectFailed;
    }));
    ASSERT_TRUE(waitForCount(&ScriptedTarget::connectsStarted, 9)); // three more retries
    for (const auto& event : events->connections) {
        EXPECT_NE(event.error.value_or(hwio::Error{}).code, ErrorCode::TargetNoPower);
    }
    target().set([](ScriptedTarget& t) {
        t.readFails = false;
        t.connectFailures = 0; // cable back
    });
    EXPECT_TRUE(waitFor([&] { return events->reached(ConnectionState::Connected); }));
}

// Review R21: the first attempt with a probe that reports 0 mV is target.connect_failed and the
// retries go on (no power gate without a healthy reading).
TEST_F(Session, FirstAttemptWithZeroVoltsIsConnectFailedAndKeepsRetrying) {
    target().set([](ScriptedTarget& t) {
        t.reportedVtref = 0;
        t.connectFailures = 6; // the first two attempts (3 connects each) fail
    });
    SessionOptions opts = options();
    opts.autoReconnect = true;
    auto session = open(opts);
    ASSERT_TRUE(session);
    Recorder events(**session);
    EXPECT_TRUE(hwio::device::waitForFirstAttempt(**session, std::chrono::milliseconds(5000)));
    EXPECT_TRUE(waitFor([&] { return events.reached(ConnectionState::Connected); }));
    EXPECT_GE(target().get([](ScriptedTarget& t) { return t.connects; }), 7);
    for (const auto& event : events.connections) {
        EXPECT_NE(event.error.value_or(hwio::Error{}).code, ErrorCode::TargetNoPower);
    }
}

TEST_F(Session, AutoReconnectOnlyWhilePowered) {
    SessionOptions opts = options();
    opts.autoReconnect = true;
    Recorder* events = nullptr;
    auto session = openConnected(opts, events);
    ASSERT_TRUE(session);
    ASSERT_TRUE(waitForCount(&ScriptedTarget::hwStatusCalls, 1)); // healthy reading
    target().set([](ScriptedTarget& t) { t.vtref = 0; });
    ASSERT_TRUE(waitFor([&] { return events->reached(ConnectionState::Disconnected); }));
    const int opensWhileUnpowered = target().get([](ScriptedTarget& t) { return t.opens; });
    // Several reconnect intervals (each checks the power) without power: no attempts.
    ASSERT_TRUE(waitForCount(&ScriptedTarget::hwStatusCalls, 4));
    EXPECT_EQ(target().get([](ScriptedTarget& t) { return t.opens; }), opensWhileUnpowered);
    target().set([](ScriptedTarget& t) { t.vtref = 3300; });
    ASSERT_TRUE(waitFor([&] { return events->reached(ConnectionState::Connected); }));
    EXPECT_GT(target().get([](ScriptedTarget& t) { return t.opens; }), opensWhileUnpowered);
}

TEST_F(Session, NoAutoReconnectWhenDisabled) {
    Recorder* events = nullptr;
    auto session = openConnected(options(), events);
    ASSERT_TRUE(session);
    target().set([](ScriptedTarget& t) { t.readFails = true; });
    ASSERT_TRUE(waitFor([&] { return events->reached(ConnectionState::Disconnected); }));
    const int opens = target().get([](ScriptedTarget& t) { return t.opens; });
    ASSERT_TRUE(waitForCount(&ScriptedTarget::rttReads, 40)); // well over 3 reconnect intervals
    EXPECT_EQ(target().get([](ScriptedTarget& t) { return t.opens; }), opens);
    // An explicit reconnect is always tried.
    target().set([](ScriptedTarget& t) { t.readFails = false; });
    ASSERT_TRUE(session->reconnect());
    ASSERT_TRUE(waitFor([&] {
        return target().get([](ScriptedTarget& t) { return t.opens; }) > opens &&
               events->reached(ConnectionState::Connected);
    }));
}

TEST_F(Session, SuspendedSessionNeverReattachesAutomatically) {
    SessionOptions opts = options();
    opts.autoReconnect = true;
    Recorder* events = nullptr;
    auto session = openConnected(opts, events);
    ASSERT_TRUE(session);
    ASSERT_TRUE(session->suspend());
    ASSERT_TRUE(waitFor([&] { return events->reached(ConnectionState::Stopped); }));
    EXPECT_FALSE(events->connections.back().error.has_value());
    EXPECT_FALSE(target().get([](ScriptedTarget& t) { return t.open; })); // probe released
    // Nothing runs while suspended, so only time can show that nothing happens.
    spin(std::chrono::milliseconds(250));
    EXPECT_TRUE(events->reached(ConnectionState::Stopped));
    ASSERT_TRUE(session->resume());
    ASSERT_TRUE(waitFor([&] { return events->reached(ConnectionState::Connected); }));
}

TEST_F(Session, ResetReattaches) {
    Recorder* events = nullptr;
    auto session = openConnected(options(), events);
    ASSERT_TRUE(session);
    const int starts = target().get([](ScriptedTarget& t) { return t.rttStarts; });
    ASSERT_TRUE(session->reset("app", hwio::device::ResetMode::Go));
    ASSERT_TRUE(waitFor([&] {
        return target().get([](ScriptedTarget& t) { return t.resets; }) == 1 &&
               target().get([](ScriptedTarget& t) { return t.rttStarts; }) > starts;
    }));
    target().output(0, "booted\n");
    ASSERT_TRUE(waitFor([&] { return !events->lines.empty(); }));
    EXPECT_EQ(events->count(ConnectionState::Disconnected), 0); // a plain reset is no disconnect
}

// Review R25: after a halting reset the session does not re-attach automatically (the CPU stays
// halted) until an explicit reconnect; Disconnected without an error, as for a suspend.
TEST_F(Session, HaltResetIsNotReattachedAutomatically) {
    SessionOptions opts = options();
    opts.autoReconnect = true;
    Recorder* events = nullptr;
    auto session = openConnected(opts, events);
    ASSERT_TRUE(session);
    const int starts = target().get([](ScriptedTarget& t) { return t.rttStarts; });
    ASSERT_TRUE(session->reset("app", hwio::device::ResetMode::Halt));
    ASSERT_TRUE(waitFor([&] { return events->reached(ConnectionState::Disconnected); }));
    EXPECT_FALSE(events->connections.back().error.has_value());
    // Review R40: wait for worker cycles instead of a fixed time. Each cycle lasts at least the
    // latency (5 ms) and checks auto-reconnect, so this many cycles span three reconnect
    // intervals (60 ms each), in which an unblocked session would have re-attached.
    const std::uint64_t perInterval =
        static_cast<std::uint64_t>(reconnectInterval().count() / options().latencyMs);
    const std::uint64_t start = cycles();
    ASSERT_TRUE(waitFor([&] { return cycles() >= start + (3 * perInterval); }));
    EXPECT_TRUE(events->reached(ConnectionState::Disconnected));
    EXPECT_EQ(target().get([](ScriptedTarget& t) { return t.rttStarts; }), starts);
    EXPECT_EQ(target().get([](ScriptedTarget& t) { return t.connects; }), 1);
    ASSERT_TRUE(session->reconnect()); // explicit (F4)
    ASSERT_TRUE(waitFor([&] { return events->reached(ConnectionState::Connected); }));
    EXPECT_GT(target().get([](ScriptedTarget& t) { return t.rttStarts; }), starts);
}

// Review R25: a reset without halt ends the halted state (re-attaches at once).
TEST_F(Session, ResetWithoutHaltAfterAHaltResetReattaches) {
    SessionOptions opts = options();
    opts.autoReconnect = true;
    Recorder* events = nullptr;
    auto session = openConnected(opts, events);
    ASSERT_TRUE(session);
    const auto halt = session->reset("app", hwio::device::ResetMode::Halt);
    ASSERT_TRUE(halt);
    ASSERT_TRUE(waitFor([&] { return events->result(*halt) != nullptr; })); // one at a time
    EXPECT_TRUE(events->reached(ConnectionState::Disconnected));
    ASSERT_TRUE(session->reset("app", hwio::device::ResetMode::Go));
    ASSERT_TRUE(waitFor([&] { return events->reached(ConnectionState::Connected); }));
}

TEST_F(Session, ResetOnOpen) {
    SessionOptions opts = options();
    opts.resetOnOpen = true;
    Recorder* events = nullptr;
    auto session = openConnected(opts, events);
    ASSERT_TRUE(session);
    EXPECT_EQ(target().get([](ScriptedTarget& t) { return t.resets; }), 1);
}

// ---- ADR-0425 (plan 0060 B2): Connected only after the boot output has gone quiet -------------

class SessionWorker : public Session {
protected:
    using Ms = std::chrono::milliseconds;
    using SteadyClock = std::chrono::steady_clock;

    // Prints "boot <n>" on the terminal every 20 ms, starting when `begin` returns true, for
    // `duration` (forever when nullopt) or until stopped. `afterPrint` runs after each line.
    std::jthread printer(std::function<bool()> begin, std::optional<Ms> duration,
                         std::function<void()> afterPrint = {}) {
        return std::jthread([this, begin = std::move(begin), duration,
                             afterPrint = std::move(afterPrint)](const std::stop_token& stop) {
            while (!stop.stop_requested() && !begin()) {
                std::this_thread::sleep_for(Ms(1));
            }
            const auto start = SteadyClock::now();
            for (int n = 0; !stop.stop_requested(); ++n) {
                if (duration && SteadyClock::now() - start >= *duration) {
                    break;
                }
                target().output(0, "boot " + std::to_string(n) + "\n");
                m_lastPrint.store(SteadyClock::now());
                m_printed.fetch_add(1);
                if (afterPrint) {
                    afterPrint();
                }
                std::this_thread::sleep_for(Ms(20));
            }
            m_printing.store(false);
        });
    }

    [[nodiscard]] std::function<bool()> afterReset() {
        return [this] { return target().get([](ScriptedTarget& t) { return t.resets; }) >= 1; };
    }
    [[nodiscard]] SteadyClock::time_point lastPrint() const { return m_lastPrint.load(); }
    [[nodiscard]] bool printing() const { return m_printing.load(); }
    // Lines printed so far (a slow runner prints fewer than duration / 20 ms).
    [[nodiscard]] std::size_t printed() const { return m_printed.load(); }

private:
    std::atomic<SteadyClock::time_point> m_lastPrint{SteadyClock::time_point{}};
    std::atomic<std::size_t> m_printed{0};
    std::atomic<bool> m_printing{true};
};

// After a reset the operation finishes (and the console is usable again) only once the boot
// output has been quiet for bootQuiet; the session never leaves Connected.
TEST_F(SessionWorker, ResetReportsConnectedAfterBootQuiet) {
    setBootSettle(Ms(250), Ms(5000));
    Recorder* events = nullptr;
    auto session = openConnected(options(), events);
    ASSERT_TRUE(session);
    const std::jthread boot = printer(afterReset(), Ms(500));
    const auto reset = session->reset("app", hwio::device::ResetMode::Go);
    ASSERT_TRUE(reset);
    ASSERT_TRUE(waitFor([&] { return events->result(*reset) != nullptr; }));
    const auto finished = SteadyClock::now();
    EXPECT_FALSE(printing());
    EXPECT_GE(finished - lastPrint(), Ms(200));
    EXPECT_TRUE(events->result(*reset)->status);
    EXPECT_TRUE(events->reached(ConnectionState::Connected));
    EXPECT_EQ(events->count(ConnectionState::Disconnected), 0);
    EXPECT_EQ(events->count(ConnectionState::Connecting), 1); // only the open's
    // Every boot line was forwarded meanwhile (not a fixed count: macOS runners sleep longer).
    ASSERT_GE(printed(), 2U);
    EXPECT_TRUE(waitFor([&] {
        return events->texts(Channel::Shell, Direction::Out).size() >= printed();
    })) << events->texts(Channel::Shell, Direction::Out).size()
        << " of " << printed();
}

// A firmware that keeps printing: the settle ends after bootSettleMax.
TEST_F(SessionWorker, ResetReportsConnectedAfterBootSettleMax) {
    setBootSettle(Ms(250), Ms(800));
    Recorder* events = nullptr;
    auto session = openConnected(options(), events);
    ASSERT_TRUE(session);
    const std::jthread boot = printer(afterReset(), std::nullopt);
    const auto started = SteadyClock::now();
    const auto reset = session->reset("app", hwio::device::ResetMode::Go);
    ASSERT_TRUE(reset);
    ASSERT_TRUE(waitFor([&] { return events->result(*reset) != nullptr; }));
    const auto elapsed = SteadyClock::now() - started;
    EXPECT_TRUE(printing());
    EXPECT_GE(elapsed, Ms(800));
    EXPECT_LT(elapsed, Ms(5000));
    EXPECT_TRUE(events->reached(ConnectionState::Connected));
}

// A line sent while the firmware boots waits in the command queue and is written only after the
// boot output went quiet.
TEST_F(SessionWorker, LineSentDuringSettleIsWrittenAfter) {
    setBootSettle(Ms(250), Ms(5000));
    target().set([](ScriptedTarget& t) { t.responses["version"] = "Firmware version: v3.1.0\n"; });
    Recorder* events = nullptr;
    auto session = openConnected(options(), events);
    ASSERT_TRUE(session);
    std::atomic<bool> sent{false};
    std::atomic<bool> writtenWhileBooting{false};
    const std::jthread boot = printer(afterReset(), Ms(500), [&] {
        if (sent.load() && !target().written().empty()) {
            writtenWhileBooting.store(true);
        }
    });
    const auto reset = session->reset("app", hwio::device::ResetMode::Go);
    ASSERT_TRUE(reset);
    ASSERT_TRUE(waitFor([&] { return !events->texts(Channel::Shell, Direction::Out).empty(); }));
    ASSERT_TRUE(session->sendLine("version"));
    sent.store(true);
    ASSERT_TRUE(waitFor([&] { return target().written() == "version\n"; }));
    const auto written = SteadyClock::now();
    EXPECT_FALSE(writtenWhileBooting.load());
    EXPECT_FALSE(printing());
    EXPECT_GE(written - lastPrint(), Ms(200));
    ASSERT_TRUE(waitFor([&] {
        const auto out = events->texts(Channel::Shell, Direction::Out);
        return !out.empty() && out.back() == "Firmware version: v3.1.0";
    }));
}

// The attach at open waits for the boot output to stop as well (a device that is booting when
// the console opens).
TEST_F(SessionWorker, AttachAtOpenWaitsForQuiet) {
    setBootSettle(Ms(250), Ms(5000));
    const std::jthread boot = printer([] { return true; }, Ms(500));
    auto session = open(options());
    ASSERT_TRUE(session);
    Recorder events(**session);
    ASSERT_TRUE(waitFor([&] { return events.reached(ConnectionState::Connected); }));
    const auto connected = SteadyClock::now();
    EXPECT_FALSE(printing());
    EXPECT_GE(connected - lastPrint(), Ms(200));
    EXPECT_EQ(events.count(ConnectionState::Connected), 1);
    // The boot lines came before Connected, while Connecting.
    EXPECT_FALSE(events.texts(Channel::Shell, Direction::Out).empty());
}

// An idle running device is Connected bootQuiet after the attach.
TEST_F(SessionWorker, IdleDeviceConnectedAfterBootQuiet) {
    setBootSettle(Ms(300), Ms(5000));
    const auto started = SteadyClock::now();
    Recorder* events = nullptr;
    auto session = openConnected(options(), events);
    ASSERT_TRUE(session);
    const auto elapsed = SteadyClock::now() - started;
    EXPECT_GE(elapsed, Ms(300));
    EXPECT_LT(elapsed, Ms(5000));
}

// Plan 0028: a boot banner printed during the settle at open is the fallback identity of the
// attach that becomes Connected.
TEST_F(SessionWorker, BootBannerDuringTheSettleIsTheFallbackIdentity) {
    setBootSettle(Ms(150), Ms(5000));
    target().output(0,
                    "*** Booting nRF Connect SDK v2.8.0 ***\r\n*** Booting My App v1.2.3 ***\r\n");
    SessionOptions opts = options();
    opts.consoleFile = std::nullopt;
    Recorder* events = nullptr;
    auto session = openConnected(opts, events);
    ASSERT_TRUE(session);
    ASSERT_GE(events->texts(Channel::Shell, Direction::Out).size(), 2U); // before Connected
    ASSERT_TRUE(session->setFirmwareIdentity(std::nullopt, session->connection().attach));
    ASSERT_TRUE(waitFor([&] { return session->adoptedIdentity().has_value(); }));
    EXPECT_EQ(session->adoptedIdentity().value_or(hwio::device::FirmwareIdentity{}).name, "My App");
}

// A power loss during the settle is Disconnected, not Connected.
TEST_F(SessionWorker, PowerLossDuringTheSettleIsNotConnected) {
    setBootSettle(Ms(400), Ms(5000));
    Recorder* events = nullptr;
    auto session = openConnected(options(), events);
    ASSERT_TRUE(session);
    const std::jthread boot = printer(afterReset(), Ms(100), [this] {
        target().set([](ScriptedTarget& t) { t.reportedVtref = 400; });
    });
    const auto reset = session->reset("app", hwio::device::ResetMode::Go);
    ASSERT_TRUE(reset);
    ASSERT_TRUE(waitFor([&] { return events->result(*reset) != nullptr; }));
    EXPECT_TRUE(events->reached(ConnectionState::Disconnected));
    EXPECT_EQ(events->connections.back().error.value_or(hwio::Error{}).code,
              ErrorCode::TargetNoPower);
}

TEST_F(Session, SendWhileNotConnectedIsAWarning) {
    useShortAttachDeadline();
    target().set([](ScriptedTarget& t) { t.controlBlockFound = false; });
    SessionOptions opts = options();
    opts.autoReconnect = true;
    auto session = open(opts);
    ASSERT_TRUE(session);
    Recorder events(**session);
    ASSERT_TRUE(waitFor([&] { return events.reached(ConnectionState::Disconnected); }));
    ASSERT_TRUE((*session)->sendLine("version"));
    ASSERT_TRUE(waitFor([&] { return !events.warnings.empty(); }));
    // Review R18: target.not_connected, with the auto-reconnect suggestion.
    EXPECT_EQ(events.warnings.back().code, ErrorCode::TargetNotConnected);
    EXPECT_EQ(events.warnings.back().message, "The device is not connected.");
    EXPECT_EQ(events.warnings.back().suggestion, "Wait for the console to reconnect.");
}

// Review R18: without auto-reconnect the suggestion is F4.
TEST_F(Session, SendAfterSuspendIsNotConnected) {
    Recorder* events = nullptr;
    auto session = openConnected(options(), events);
    ASSERT_TRUE(session);
    ASSERT_TRUE(session->suspend());
    ASSERT_TRUE(waitFor([&] { return events->reached(ConnectionState::Stopped); }));
    ASSERT_TRUE(session->sendLine("version"));
    ASSERT_TRUE(waitFor([&] { return !events->warnings.empty(); }));
    EXPECT_EQ(events->warnings.back().code, ErrorCode::TargetNotConnected);
    EXPECT_EQ(events->warnings.back().suggestion, "Reconnect the console (F4).");
    // The probe is released: a reset operation is not possible either (ADR-0062).
    const auto reset = session->reset("app", hwio::device::ResetMode::Go);
    ASSERT_TRUE(reset);
    ASSERT_TRUE(waitFor([&] { return events->result(*reset) != nullptr; }));
    ASSERT_FALSE(events->result(*reset)->status);
    EXPECT_EQ(events->result(*reset)->status.error().code, ErrorCode::TargetNotConnected);
}

// Review R35: "Wait for the console to reconnect." only while the session re-attaches by itself
// (auto-reconnect, not halted, suspended or fatally stopped); otherwise F4.
TEST_F(Session, NotConnectedSuggestionWhileHaltedIsReconnect) {
    SessionOptions opts = options();
    opts.autoReconnect = true;
    Recorder* events = nullptr;
    auto session = openConnected(opts, events);
    ASSERT_TRUE(session);
    ASSERT_TRUE(session->reset("app", hwio::device::ResetMode::Halt));
    ASSERT_TRUE(waitFor([&] { return events->reached(ConnectionState::Disconnected); }));
    ASSERT_TRUE(session->sendLine("version"));
    ASSERT_TRUE(waitFor([&] { return !events->warnings.empty(); }));
    EXPECT_EQ(events->warnings.back().code, ErrorCode::TargetNotConnected);
    EXPECT_EQ(events->warnings.back().suggestion, "Reconnect the console (F4).");
}

TEST_F(Session, NotConnectedSuggestionWhileSuspendedIsReconnect) {
    SessionOptions opts = options();
    opts.autoReconnect = true;
    Recorder* events = nullptr;
    auto session = openConnected(opts, events);
    ASSERT_TRUE(session);
    ASSERT_TRUE(session->suspend());
    ASSERT_TRUE(waitFor([&] { return events->reached(ConnectionState::Stopped); }));
    ASSERT_TRUE(session->sendLine("version"));
    ASSERT_TRUE(waitFor([&] { return !events->warnings.empty(); }));
    EXPECT_EQ(events->warnings.back().code, ErrorCode::TargetNotConnected);
    EXPECT_EQ(events->warnings.back().suggestion, "Reconnect the console (F4).");
}

TEST_F(Session, NotConnectedSuggestionAfterAFatalStopIsReconnect) {
    target().set([](ScriptedTarget& t) { t.probes.clear(); }); // fatal even with auto-reconnect
    SessionOptions opts = options();
    opts.autoReconnect = true;
    auto session = open(opts);
    ASSERT_TRUE(session);
    Recorder events(**session);
    ASSERT_TRUE(waitFor([&] { return events.reached(ConnectionState::Stopped); }));
    ASSERT_TRUE((*session)->sendLine("version"));
    ASSERT_TRUE(waitFor([&] { return !events.warnings.empty(); }));
    EXPECT_EQ(events.warnings.back().code, ErrorCode::TargetNotConnected);
    EXPECT_EQ(events.warnings.back().suggestion, "Reconnect the console (F4).");
}

// Without auto-reconnect, detached after a failed F4 (neither halted, suspended nor fatal).
TEST_F(Session, NotConnectedSuggestionWithoutAutoReconnectIsReconnect) {
    useShortAttachDeadline();
    Recorder* events = nullptr;
    auto session = openConnected(options(), events);
    ASSERT_TRUE(session);
    target().set([](ScriptedTarget& t) { t.controlBlockFound = false; });
    ASSERT_TRUE(session->reconnect());
    ASSERT_TRUE(waitFor([&] {
        return events->reached(ConnectionState::Disconnected) &&
               events->connections.back().error.value_or(hwio::Error{}).code ==
                   ErrorCode::TargetRttNotFound;
    }));
    ASSERT_TRUE(session->sendLine("version"));
    ASSERT_TRUE(waitFor([&] { return !events->warnings.empty(); }));
    EXPECT_EQ(events->warnings.back().code, ErrorCode::TargetNotConnected);
    EXPECT_EQ(events->warnings.back().suggestion, "Reconnect the console (F4).");
}

// ---- fatal and non-fatal open errors -----------------------------------------------------------

TEST_F(Session, NoProbeIsStopped) {
    target().set([](ScriptedTarget& t) { t.probes.clear(); });
    auto session = open(options());
    ASSERT_TRUE(session);
    Recorder events(**session);
    ASSERT_TRUE(waitFor([&] { return events.reached(ConnectionState::Stopped); }));
    EXPECT_EQ(events.connections.back().error.value_or(hwio::Error{}).code,
              ErrorCode::ProbeNotFound);
}

// Plan 0047 (ADR-0441): no probe listed -> one USB scan refines the error.
TEST_F(Session, NoProbeWithBrokenDriverIsDriverMissing) {
    target().set([](ScriptedTarget& t) { t.probes.clear(); });
    usbScanner().setResult(std::vector<hwio::diag::UsbProbeDevice>{
        {.instanceId = "USB\\VID_1366&PID_0105\\000801000001",
         .productId = 0x0105,
         .serialNumber = 801000001,
         .driver = hwio::diag::UsbProbeDevice::Driver::Missing,
         .driverDetail = "no driver",
         .problemCode = 28}});
    auto session = open(options());
    ASSERT_TRUE(session);
    Recorder events(**session);
    ASSERT_TRUE(waitFor([&] { return events.reached(ConnectionState::Stopped); }));
    const hwio::Error error = events.connections.back().error.value_or(hwio::Error{});
    EXPECT_EQ(error.code, ErrorCode::ProbeDriverMissing);
    EXPECT_EQ(usbScanner().scanCount(), 1);
}

TEST_F(Session, NoProbeBySerialKeepsTheSerialMessage) {
    target().set([](ScriptedTarget& t) { t.probes.clear(); });
    SessionOptions opts = options();
    opts.probeSn = 123;
    auto session = open(opts);
    ASSERT_TRUE(session);
    Recorder events(**session);
    ASSERT_TRUE(waitFor([&] { return events.reached(ConnectionState::Stopped); }));
    const hwio::Error error = events.connections.back().error.value_or(hwio::Error{});
    EXPECT_EQ(error.code, ErrorCode::ProbeNotFound);
    EXPECT_NE(error.message.find("123"), std::string::npos) << error.message;
    // No SEGGER device (the fake's empty scan): the cable hint is added.
    EXPECT_NE(error.suggestion.find("cable that carries data"), std::string::npos)
        << error.suggestion;
    EXPECT_NE(error.detail.find("probe(s) listed"), std::string::npos) << error.detail;
    EXPECT_EQ(usbScanner().scanCount(), 1);
}

TEST_F(Session, BySerialWithOtherProbesListedIsNotScanned) {
    SessionOptions opts = options();
    opts.probeSn = 123; // the scripted target lists defaultSerial only
    auto session = open(opts);
    ASSERT_TRUE(session);
    Recorder events(**session);
    ASSERT_TRUE(waitFor([&] { return events.reached(ConnectionState::Stopped); }));
    const hwio::Error error = events.connections.back().error.value_or(hwio::Error{});
    EXPECT_EQ(error.code, ErrorCode::ProbeNotFound);
    // Plan 0060 B3 (D10): the listed J-Links are named instead (JLinkProbe::open()).
    EXPECT_EQ(error.suggestion, "Use one of these serial numbers, or connect the J-Link 123.");
    EXPECT_EQ(usbScanner().scanCount(), 0);
}

TEST_F(Session, ListedProbeIsNotScanned) {
    Recorder* events = nullptr;
    auto session = openConnected(options(), events);
    ASSERT_NE(session, nullptr);
    EXPECT_EQ(usbScanner().scanCount(), 0);
}

TEST_F(Session, LibraryErrorIsStoppedEvenWithAutoReconnect) {
    setLoadError(true);
    SessionOptions opts = options();
    opts.autoReconnect = true;
    auto session = open(opts);
    ASSERT_TRUE(session);
    Recorder events(**session);
    ASSERT_TRUE(waitFor([&] { return events.reached(ConnectionState::Stopped); }));
    EXPECT_EQ(events.connections.back().error.value_or(hwio::Error{}).code,
              ErrorCode::DependencyJLinkNotFound);
}

TEST_F(Session, TargetErrorIsStoppedWithoutAutoReconnect) {
    target().set([](ScriptedTarget& t) { t.vtref = 150; }); // unpowered (0 mV: review R21)
    auto session = open(options());
    ASSERT_TRUE(session);
    Recorder events(**session);
    ASSERT_TRUE(waitFor([&] { return events.reached(ConnectionState::Stopped); }));
    EXPECT_EQ(events.connections.back().error.value_or(hwio::Error{}).code,
              ErrorCode::TargetNoPower);
}

TEST_F(Session, TargetErrorIsDisconnectedWithAutoReconnectAndRecovers) {
    target().set([](ScriptedTarget& t) { t.vtref = 150; });
    SessionOptions opts = options();
    opts.autoReconnect = true;
    auto session = open(opts);
    ASSERT_TRUE(session);
    Recorder events(**session);
    ASSERT_TRUE(waitFor([&] { return events.reached(ConnectionState::Disconnected); }));
    EXPECT_EQ(events.connections.back().error.value_or(hwio::Error{}).code,
              ErrorCode::TargetNoPower);
    target().set([](ScriptedTarget& t) { t.vtref = 3300; });
    ASSERT_TRUE(waitFor([&] { return events.reached(ConnectionState::Connected); }));
}

TEST_F(Session, ConnectRetriesBeforeFailing) {
    target().set([](ScriptedTarget& t) { t.connectFailures = 2; });
    Recorder* events = nullptr;
    auto session = openConnected(options(), events);
    ASSERT_TRUE(session);
    EXPECT_EQ(target().get([](ScriptedTarget& t) { return t.connects; }), 3);
}

TEST_F(Session, RttNotFoundIsStopped) {
    useShortAttachDeadline();
    target().set([](ScriptedTarget& t) { t.controlBlockFound = false; });
    auto session = open(options());
    ASSERT_TRUE(session);
    Recorder events(**session);
    ASSERT_TRUE(waitFor([&] { return events.reached(ConnectionState::Stopped); }));
    EXPECT_EQ(events.connections.back().error.value_or(hwio::Error{}).code,
              ErrorCode::TargetRttNotFound);
}

// ADR-0110: the session scales the attach deadline with its fixed low speed (base 400 ms here:
// 800 ms at 500 kHz) and the detail names the speed.
TEST_F(Session, AttachDeadlineScalesWithAFixedLowSpeed) {
    useShortAttachDeadline();
    target().set([](ScriptedTarget& t) { t.controlBlockFound = false; });
    for (const auto& [speed, detail] :
         {std::pair{std::optional<int>(500),
                    std::string("no RTT control block found within 800 ms at 500 kHz")},
          std::pair{std::optional<int>(), // auto: the base deadline
                    std::string("no RTT control block found within 400 ms at auto speed")}}) {
        SessionOptions opts = options();
        opts.speedKhz = speed;
        auto session = open(opts);
        ASSERT_TRUE(session);
        Recorder events(**session);
        const auto begin = std::chrono::steady_clock::now();
        ASSERT_TRUE(waitFor([&] { return events.reached(ConnectionState::Stopped); }));
        const auto elapsed = std::chrono::steady_clock::now() - begin;
        const hwio::Error error = events.connections.back().error.value_or(hwio::Error{});
        EXPECT_EQ(error.code, ErrorCode::TargetRttNotFound);
        EXPECT_EQ(error.detail, detail);
        if (speed) {
            EXPECT_GE(elapsed, std::chrono::milliseconds(800));
        }
        (*session)->close();
    }
}

TEST_F(Session, OutdatedProbeFirmwareIsOneWarning) {
    target().set(
        [](ScriptedTarget& t) { t.libraryFirmware = "J-Link V1 compiled Oct  1 2025 10:00:00"; });
    Recorder* events = nullptr;
    auto session = openConnected(options(), events);
    ASSERT_TRUE(session);
    ASSERT_TRUE(session->reconnect());
    ASSERT_TRUE(waitFor([&] { return events->count(ConnectionState::Connected) == 2; }));
    int warnings = 0;
    for (const hwio::Error& warning : events->warnings) {
        warnings += warning.code == ErrorCode::ProbeFirmwareOutdated ? 1 : 0;
    }
    EXPECT_EQ(warnings, 1);
    EXPECT_EQ(target().get([](ScriptedTarget& t) { return t.firmware; }),
              "J-Link V1 compiled Oct  1 2024 10:00:00"); // never updated automatically
    // Plan 0036: the warning carries the status and both firmware strings.
    EXPECT_TRUE(session->probeFirmwareNotice().has_value());
    const auto notice =
        session->probeFirmwareNotice().value_or(hwio::device::ProbeFirmwareNotice{});
    EXPECT_EQ(notice.status, hwio::jlink::FirmwareStatus::Outdated);
    EXPECT_EQ(notice.probeFirmware, "J-Link V1 compiled Oct  1 2024 10:00:00");
    EXPECT_EQ(notice.libraryFirmware, "J-Link V1 compiled Oct  1 2025 10:00:00");
}

// Plan 0060 B5 (ADR-0428): the session keeps the firmware status it read at open for every
// status, also without a warning (Current), and an unrelated warning does not clear it.
TEST_F(Session, ProbeFirmwareNoticeIsKeptForEveryStatus) {
    target().set([](ScriptedTarget& t) { t.up.pop_back(); }); // an unrelated warning, after open
    Recorder* events = nullptr;
    auto session = openConnected(options(), events);
    ASSERT_TRUE(session);
    ASSERT_EQ(events->warnings.size(), 1U);
    EXPECT_EQ(events->warnings[0].code, ErrorCode::TargetRttBufferNotFound);
    EXPECT_TRUE(session->probeFirmwareNotice().has_value());
    const auto notice = session->probeFirmwareNotice().value_or(
        hwio::device::ProbeFirmwareNotice{.status = hwio::jlink::FirmwareStatus::Unknown,
                                          .probeFirmware = {},
                                          .libraryFirmware = {}});
    EXPECT_EQ(notice.status, hwio::jlink::FirmwareStatus::Current);
    EXPECT_EQ(notice.probeFirmware, "J-Link V1 compiled Oct  1 2024 10:00:00");
}

TEST_F(Session, MissingLoggerIsAWarningAndTheConsoleWorks) {
    target().set([](ScriptedTarget& t) { t.up.pop_back(); });
    Recorder* events = nullptr;
    auto session = openConnected(options(), events);
    ASSERT_TRUE(session);
    ASSERT_EQ(events->warnings.size(), 1U);
    EXPECT_EQ(events->warnings[0].code, ErrorCode::TargetRttBufferNotFound);
}

// ---- open(): validation, registry, locks -------------------------------------------------------

TEST_F(Session, OpenValidatesOptions) {
    SessionOptions opts = options();
    opts.profile = nullptr;
    EXPECT_EQ(open(opts).error().code, ErrorCode::UsageInvalidArgument);
    opts = options();
    opts.targetId = "lte"; // no console
    EXPECT_EQ(open(opts).error().code, ErrorCode::UsageInvalidArgument);
    opts = options();
    opts.targetId = "nope";
    EXPECT_EQ(open(opts).error().code, ErrorCode::UsageInvalidArgument);
    opts = options();
    opts.speedKhz = 1;
    EXPECT_EQ(open(opts).error().message, "The J-Link speed must be between 5 and 50000 kHz.");
    opts = options();
    opts.latencyMs = 0;
    EXPECT_EQ(open(opts).error().code, ErrorCode::UsageInvalidArgument);
    EXPECT_EQ(registry().sessionCount(), 0U);
}

// Plan 0057 (ADR-0397): a registered family without support is refused before anything runs.
TEST_F(Session, OpenRefusesAnUnsupportedFamily) {
    SessionOptions opts = options();
    opts.profile = hwio::device::ProfileRegistry::find("nrf");
    ASSERT_NE(opts.profile, nullptr);
    opts.targetId = "nrf54h";
    const auto refused = open(opts);
    ASSERT_FALSE(refused);
    EXPECT_EQ(refused.error().code, ErrorCode::TargetFamilyNotSupported);
    EXPECT_EQ(refused.error().message, "HARDWARIO Monitor cannot program nRF54H chips yet.");
    EXPECT_EQ(refused.error().suggestion, "Use nRF Util (`nrfutil device`) for nRF54H chips.");
    EXPECT_EQ(registry().sessionCount(), 0U);
    // An operation on such a family of an open session is refused the same way.
    opts.targetId = "nrf52";
    auto session = open(opts);
    ASSERT_TRUE(session) << session.error().message;
    const auto erase = (*session)->erase("nrf51", hwio::device::EraseScope::Code);
    ASSERT_FALSE(erase);
    EXPECT_EQ(erase.error().code, ErrorCode::TargetFamilyNotSupported);
}

TEST_F(Session, OpenReturnsWithoutTouchingTheLibrary) {
    setLoadDelay(std::chrono::milliseconds(1000));
    // The session creates its own (lazily allocated) log.
    const auto start = std::chrono::steady_clock::now();
    auto session = open(options());
    const auto elapsed = std::chrono::steady_clock::now() - start;
    ASSERT_TRUE(session);
    // Half of the 1000 ms library load it must not wait for (review R46).
    EXPECT_LT(elapsed, std::chrono::milliseconds(500));
    EXPECT_EQ((*session)->connection().state, ConnectionState::Connecting);
}

TEST_F(Session, AtMostEightSessionsAndOnePerProbe) {
    std::vector<std::unique_ptr<DeviceSession>> sessions;
    for (std::uint32_t sn = 1; sn <= SessionRegistry::maxSessions; ++sn) {
        SessionOptions opts = options();
        opts.probeSn = sn;
        auto session = open(opts);
        ASSERT_TRUE(session) << session.error().message;
        sessions.push_back(std::move(*session));
    }
    SessionOptions ninth = options();
    ninth.probeSn = 99;
    EXPECT_EQ(open(ninth).error().code, ErrorCode::InternalSessionLimit);
    sessions.pop_back(); // closes, frees the slot and the lock of SN 8
    SessionOptions again = options();
    again.probeSn = 1;
    const auto duplicate = open(again);
    ASSERT_FALSE(duplicate);
    EXPECT_EQ(duplicate.error().code, ErrorCode::ProbeOpenFailed);
    EXPECT_EQ(duplicate.error().message, "The J-Link 1 is already used by this application.");
    again.probeSn = 8;
    EXPECT_TRUE(open(again));
}

TEST_F(Session, ExplicitSerialTakesTheProbeLock) {
    SessionOptions opts = options();
    opts.probeSn = defaultSerial;
    auto session = open(opts);
    ASSERT_TRUE(session);
    EXPECT_TRUE(hwio::device::ProbeLock::owner(defaultSerial, root() / "locks").has_value());
    (*session)->close();
    EXPECT_FALSE(hwio::device::ProbeLock::owner(defaultSerial, root() / "locks").has_value());
    EXPECT_EQ(registry().sessionCount(), 0U);
}

TEST_F(Session, FirstProbeSelectionSkipsLockedProbes) {
    target().set([](ScriptedTarget& t) {
        t.probes.push_back(hwio::jlink::ProbeInfo{.serialNumber = 222,
                                                  .product = "Test Probe 2",
                                                  .connection = hwio::jlink::Connection::Usb,
                                                  .firmware = {}});
    });
    auto held = hwio::device::ProbeLock::acquire(defaultSerial, root() / "locks");
    ASSERT_TRUE(held);
    Recorder* events = nullptr;
    auto session = openConnected(options(), events);
    ASSERT_TRUE(session);
    EXPECT_EQ(session->probe().serialNumber, 222U);
    EXPECT_TRUE(hwio::device::ProbeLock::owner(222, root() / "locks").has_value());
    EXPECT_EQ(registry().sessionForProbe(222), session.get());
}

TEST_F(Session, AllProbesLockedIsTheLockError) {
    auto held = hwio::device::ProbeLock::acquire(defaultSerial, root() / "locks");
    ASSERT_TRUE(held);
    auto session = open(options());
    ASSERT_TRUE(session);
    Recorder events(**session);
    ASSERT_TRUE(waitFor([&] { return events.reached(ConnectionState::Stopped); }));
    EXPECT_EQ(events.connections.back().error.value_or(hwio::Error{}).code,
              ErrorCode::ProbeOpenFailed);
}

// ---- close, queues, threads ------------------------------------------------------------------

TEST_F(Session, CloseDuringEachConnectStepReturnsQuickly) {
    // Closes once the worker is inside the step (`entered`, an observable counter, review R19).
    const auto closeAfter = [&](const std::function<bool()>& entered) {
        auto session = open(options());
        EXPECT_TRUE(session);
        EXPECT_TRUE(waitWithoutEvents(entered));
        const auto start = std::chrono::steady_clock::now();
        (*session)->close();
        return std::chrono::steady_clock::now() - start;
    };
    const auto counter = [this](int ScriptedTarget::* field) {
        const int start = target().get([field](ScriptedTarget& t) { return t.*field; });
        return [this, field, start] {
            return target().get([field](ScriptedTarget& t) { return t.*field; }) > start;
        };
    };
    setLoadDelay(std::chrono::milliseconds(300)); // library load
    const int loads = loadCount();
    EXPECT_LT(closeAfter([&] { return loadCount() > loads; }), std::chrono::milliseconds(1000));
    setLoadDelay(std::chrono::milliseconds(0));
    target().set(
        [](ScriptedTarget& t) { t.openDelay = std::chrono::milliseconds(300); }); // probe open
    EXPECT_LT(closeAfter(counter(&ScriptedTarget::opensStarted)), std::chrono::milliseconds(1000));
    target().set([](ScriptedTarget& t) {
        t.openDelay = std::chrono::milliseconds(0);
        t.connectDelay = std::chrono::milliseconds(300); // target connect
    });
    EXPECT_LT(closeAfter(counter(&ScriptedTarget::connectsStarted)),
              std::chrono::milliseconds(1000));
    target().set([](ScriptedTarget& t) {
        t.connectDelay = std::chrono::milliseconds(0);
        t.controlBlockFound = false; // RTT attach polls until the deadline
    });
    EXPECT_LT(closeAfter(counter(&ScriptedTarget::rttStarts)), std::chrono::milliseconds(1000));
    EXPECT_EQ(registry().sessionCount(), 0U);
}

TEST_F(Session, CloseIsIdempotentAndCommandsFailAfterwards) {
    Recorder* events = nullptr;
    auto session = openConnected(options(), events);
    ASSERT_TRUE(session);
    session->close();
    session->close();
    const auto status = session->sendLine("version");
    ASSERT_FALSE(status);
    EXPECT_EQ(status.error().code, ErrorCode::Cancelled);
    EXPECT_FALSE(target().get([](ScriptedTarget& t) { return t.open; }));
    EXPECT_GE(target().get([](ScriptedTarget& t) { return t.rttStops; }), 1); // rttt: stop RTT
}

TEST_F(Session, FullCommandQueueIsRejected) {
    target().set([](ScriptedTarget& t) {
        t.connectDelay = std::chrono::milliseconds(500);
    }); // worker busy connecting
    auto session = open(options());
    ASSERT_TRUE(session);
    std::optional<hwio::Error> rejected;
    for (std::size_t i = 0; i <= DeviceSession::commandQueueCapacity + 1 && !rejected; ++i) {
        const auto status = (*session)->sendLine("x");
        if (!status) {
            rejected = status.error();
        }
    }
    ASSERT_TRUE(rejected.has_value());
    EXPECT_EQ(rejected.value_or(hwio::Error{}).code, ErrorCode::InternalQueueFull);
}

TEST_F(Session, EventOverflowIsReportedAsDroppedLines) {
    target().set([](ScriptedTarget& t) { t.up[0].size = 64 * 1024; });
    Recorder* events = nullptr;
    auto session = openConnected(options(), events);
    ASSERT_TRUE(session);
    std::string burst;
    for (int i = 0; i < 15000; ++i) {
        burst += "x\n";
    }
    target().output(0, burst);
    // The worker reads everything before the owner thread drains the queue (R19: a condition).
    ASSERT_TRUE(waitUntilOutputEmitted());
    ASSERT_TRUE(waitFor([&] { return events->dropped > 0; }))
        << "lines " << events->lines.size() << " dropped " << events->dropped;
    EXPECT_GE(events->dropped, 5000U);
    EXPECT_LE(events->lines.size(), DeviceSession::eventQueueCapacity);
}

TEST_F(Session, ManyCommandsAndClose) {
    Recorder* events = nullptr;
    auto session = openConnected(options(), events);
    ASSERT_TRUE(session);
    for (int i = 0; i < 100; ++i) {
        ASSERT_TRUE(session->sendLine("cmd " + std::to_string(i)));
        if (i % 10 == 0) {
            QCoreApplication::processEvents();
        }
    }
    session->close();
    EXPECT_EQ(registry().sessionCount(), 0U);
}

// ---- waitUntilConnected ----------------------------------------------------------------------

TEST_F(Session, WaitUntilConnectedSuccess) {
    auto session = open(options());
    ASSERT_TRUE(session);
    EXPECT_TRUE(hwio::device::waitUntilConnected(**session, std::chrono::milliseconds(5000)));
    EXPECT_EQ((*session)->connection().state, ConnectionState::Connected);
}

TEST_F(Session, WaitUntilConnectedFailure) {
    target().set([](ScriptedTarget& t) { t.probes.clear(); });
    auto session = open(options());
    ASSERT_TRUE(session);
    const auto status =
        hwio::device::waitUntilConnected(**session, std::chrono::milliseconds(5000));
    ASSERT_FALSE(status);
    EXPECT_EQ(status.error().code, ErrorCode::ProbeNotFound);
}

TEST_F(Session, WaitUntilConnectedTimeout) {
    setLoadDelay(std::chrono::milliseconds(500));
    auto session = open(options());
    ASSERT_TRUE(session);
    const auto status = hwio::device::waitUntilConnected(**session, std::chrono::milliseconds(50));
    ASSERT_FALSE(status);
    EXPECT_EQ(status.error().code, ErrorCode::Timeout);
}

TEST_F(Session, WaitUntilConnectedCancelled) {
    setLoadDelay(std::chrono::milliseconds(500));
    auto session = open(options());
    ASSERT_TRUE(session);
    std::stop_source stop;
    stop.request_stop();
    const auto status = hwio::device::waitUntilConnected(**session, std::chrono::milliseconds(5000),
                                                         stop.get_token());
    ASSERT_FALSE(status);
    EXPECT_EQ(status.error().code, ErrorCode::Cancelled);
}

// ---- console log (ADR-0063) and console file --------------------------------------------------

TEST_F(Session, ProvidedLogReceivesTheLinesOfConsecutiveSessions) {
    auto log = std::make_shared<hwio::device::ConsoleLog>(100);
    SessionOptions opts = options();
    opts.consoleLog = log;
    {
        Recorder* events = nullptr;
        auto first = openConnected(opts, events);
        ASSERT_TRUE(first);
        EXPECT_EQ(&first->log(), log.get());
        target().output(0, "first\n");
        ASSERT_TRUE(waitFor([&] { return log->lastSeq() == 1; }));
    }
    log->appendMarker(Channel::Shell, "-- disconnected --");
    {
        Recorder* events = nullptr;
        auto second = openConnected(opts, events);
        ASSERT_TRUE(second);
        target().output(0, "second\n");
        ASSERT_TRUE(waitFor([&] { return log->lastSeq() == 3; }));
    }
    const auto lines = log->linesSince(0);
    ASSERT_EQ(lines.size(), 3U);
    EXPECT_EQ(lines[0].text, "first");
    EXPECT_EQ(lines[1].dir, Direction::Marker);
    EXPECT_EQ(lines[2].text, "second");
}

TEST_F(Session, OwnLogWhenNoneIsProvided) {
    Recorder* events = nullptr;
    auto session = openConnected(options(), events);
    ASSERT_TRUE(session);
    EXPECT_EQ(session->log().capacityPerChannel(),
              hwio::device::ConsoleLog::defaultCapacityPerChannel);
}

TEST_F(Session, ConsoleFileGetsHeaderLinesAndConnectionChanges) {
    const fs::path file = root() / "console.log";
    SessionOptions opts = options();
    opts.consoleFile = file;
    target().set([](ScriptedTarget& t) { t.responses["version"] = "v3.1.0\n"; });
    {
        Recorder* events = nullptr;
        auto session = openConnected(opts, events);
        ASSERT_TRUE(session);
        ASSERT_TRUE(session->sendLine("version"));
        ASSERT_TRUE(waitFor([&] { return events->lines.size() >= 2; }));
    }
    std::ifstream input(file);
    std::stringstream content;
    content << input.rdbuf();
    const std::string text = content.str();
    EXPECT_NE(text.find("Console: CHESTER app, J-Link 801000001"), std::string::npos) << text;
    EXPECT_NE(text.find(" @ connected"), std::string::npos) << text;
    EXPECT_NE(text.find(" < version"), std::string::npos) << text;
    EXPECT_NE(text.find(" > v3.1.0"), std::string::npos) << text;
    EXPECT_NE(text.find(" @ stopped"), std::string::npos) << text;
}

// Plan 0044 (ADR-0333): remote audit markers go into the log and the console file in order; a
// remote command's echo carries LineSource::Remote.
TEST_F(Session, RemoteEventsAndRemoteCommands) {
    const fs::path file = root() / "console.log";
    SessionOptions opts = options();
    opts.consoleFile = file;
    target().set([](ScriptedTarget& t) { t.responses["version"] = "v3.1.0\n"; });
    {
        Recorder* events = nullptr;
        auto session = openConnected(opts, events);
        ASSERT_TRUE(session);
        ASSERT_TRUE(session->recordRemoteEvent("Remote: participant allowed"));
        ASSERT_TRUE(session->sendRemoteLine("version"));
        ASSERT_TRUE(session->sendLine("version"));
        ASSERT_TRUE(waitFor([&] { return events->lines.size() >= 5; }));
        EXPECT_EQ(events->lines[0].dir, Direction::Marker);
        EXPECT_EQ(events->lines[0].source, LineSource::Remote);
        EXPECT_EQ(events->lines[0].text, "Remote: participant allowed");
        EXPECT_EQ(events->lines[1].dir, Direction::In);
        EXPECT_EQ(events->lines[1].source, LineSource::Remote);
        EXPECT_EQ(events->lines[3].dir, Direction::In);
        EXPECT_EQ(events->lines[3].source, LineSource::Local);
        EXPECT_EQ(session->log().last(10).front().source, LineSource::Remote);
        // Bounded text.
        ASSERT_TRUE(session->recordRemoteEvent(std::string(5000, 'x')));
        ASSERT_TRUE(waitFor([&] { return events->lines.size() >= 6; }));
        EXPECT_EQ(events->lines[5].text.size(), ConsoleSession::maxRemoteEventBytes);
    }
    std::ifstream input(file);
    std::stringstream content;
    content << input.rdbuf();
    const std::string text = content.str();
    EXPECT_NE(text.find(" @ Remote: participant allowed"), std::string::npos) << text;
    EXPECT_LT(text.find(" @ Remote: participant allowed"), text.find(" < version")) << text;
}

TEST_F(Session, DefaultConsoleFileInTheConsoleDirectory) {
    SessionOptions opts = options();
    opts.consoleFile = std::nullopt;
    Recorder* events = nullptr;
    auto session = openConnected(opts, events);
    ASSERT_TRUE(session);
    bool found = false;
    std::error_code ec;
    for (fs::directory_iterator it(root() / "console", ec), end; !ec && it != end;
         it.increment(ec)) {
        found = found || it->path().filename().string().starts_with("chester-app-");
    }
    EXPECT_TRUE(found);
}

// Plan 0005 amendment of 0002: consoleFile() names the file the worker writes.
TEST_F(Session, ConsoleFileIsReportedOnceOpened) {
    const fs::path file = root() / "reported.log";
    SessionOptions opts = options();
    opts.consoleFile = file;
    Recorder* events = nullptr;
    auto session = openConnected(opts, events);
    ASSERT_TRUE(session);
    EXPECT_TRUE(waitFor([&] { return session->consoleFile() == file; }));
    session->close();
    EXPECT_EQ(session->consoleFile(), file); // the last known file stays readable
}

TEST_F(Session, DefaultConsoleFileIsReported) {
    SessionOptions opts = options();
    opts.consoleFile = std::nullopt;
    Recorder* events = nullptr;
    auto session = openConnected(opts, events);
    ASSERT_TRUE(session);
    ASSERT_TRUE(waitFor([&] { return !session->consoleFile().empty(); }));
    const fs::path file = session->consoleFile();
    EXPECT_EQ(file.parent_path(), root() / "console");
    EXPECT_TRUE(file.filename().string().starts_with("chester-app-")) << file;
    EXPECT_TRUE(fs::exists(file)) << file;
}

// Plan 0028 (ADR-0200): the identity of the current attach renames the default console file; a
// stale attach is ignored; another identity continues in a new file (D3).
TEST_F(Session, FirmwareIdentityRenamesTheConsoleFile) {
    SessionOptions opts = options();
    opts.consoleFile = std::nullopt;
    Recorder* events = nullptr;
    auto session = openConnected(opts, events);
    ASSERT_TRUE(session);
    ASSERT_TRUE(waitFor([&] { return !session->consoleFile().empty(); }));
    const std::uint64_t first = session->connection().attach;
    EXPECT_EQ(first, 1U);
    const hwio::device::FirmwareIdentity clime{
        .name = "CHESTER Clime", .version = "v3.0.0", .deviceSerial = "1"};
    ASSERT_TRUE(session->setFirmwareIdentity(clime, first + 1)); // not this attach: ignored
    spin(std::chrono::milliseconds(100));
    EXPECT_FALSE(session->consoleFile().filename().string().starts_with("chester-app-clime-"));
    ASSERT_TRUE(session->setFirmwareIdentity(clime, first));
    ASSERT_TRUE(waitFor([&] {
        return session->consoleFile().filename().string().starts_with("chester-app-clime-v3.0.0-");
    })) << session->consoleFile();
    const fs::path renamed = session->consoleFile();
    EXPECT_TRUE(fs::exists(renamed));
    // R6: the session reports the identity it adopted.
    ASSERT_TRUE(waitFor([&] { return session->adoptedIdentity().has_value(); }));
    EXPECT_EQ(session->adoptedIdentity().value_or(hwio::device::FirmwareIdentity{}).name,
              "CHESTER Clime");

    // A new attach: answers of the earlier one are ignored.
    ASSERT_TRUE(session->reconnect());
    ASSERT_TRUE(waitFor([&] { return session->connection().attach == first + 1; }));
    const hwio::device::FirmwareIdentity push{
        .name = "hio-chester-push-fm", .version = "v4.0.1", .deviceSerial = "1"};
    ASSERT_TRUE(session->setFirmwareIdentity(push, first));
    spin(std::chrono::milliseconds(100));
    EXPECT_EQ(session->consoleFile(), renamed);
    ASSERT_TRUE(session->setFirmwareIdentity(push, first + 1));
    ASSERT_TRUE(waitFor([&] {
        return session->consoleFile().filename().string().starts_with(
            "chester-app-hio-chester-push-fm-v4.0.1-");
    })) << session->consoleFile();
    session->close();
    std::ifstream input(renamed);
    std::stringstream content;
    content << input.rdbuf();
    EXPECT_NE(content.str().find("Firmware changed to hio-chester-push-fm v4.0.1"),
              std::string::npos);
}

// D10: an application boot banner names the file only when `info show` gave no identity.
TEST_F(Session, BootBannerIsTheFallbackIdentity) {
    SessionOptions opts = options();
    opts.consoleFile = std::nullopt;
    Recorder* events = nullptr;
    auto session = openConnected(opts, events);
    ASSERT_TRUE(session);
    ASSERT_TRUE(waitFor([&] { return !session->consoleFile().empty(); }));
    target().output(0,
                    "*** Booting nRF Connect SDK v2.8.0 ***\r\n*** Booting My App v1.2.3 ***\r\n");
    ASSERT_TRUE(waitFor([&] { return events->lines.size() >= 2; }));
    spin(std::chrono::milliseconds(50));
    EXPECT_FALSE(session->consoleFile().filename().string().starts_with("chester-app-my-app-"));
    ASSERT_TRUE(session->setFirmwareIdentity(std::nullopt, session->connection().attach));
    ASSERT_TRUE(waitFor([&] {
        return session->consoleFile().filename().string().starts_with("chester-app-my-app-v1.2.3-");
    })) << session->consoleFile();
    // R6: the adopted (banner) identity is reported too.
    ASSERT_TRUE(waitFor([&] { return session->adoptedIdentity().has_value(); }));
    EXPECT_EQ(session->adoptedIdentity().value_or(hwio::device::FirmwareIdentity{}).name, "My App");
}

// Plan 0028 (U2): the secrets of `info show` are redacted in the J-Link console file.
TEST_F(Session, InfoShowSecretsAreRedactedInTheConsoleFile) {
    const fs::path file = root() / "secrets.log";
    SessionOptions opts = options();
    opts.consoleFile = file;
    target().set([](ScriptedTarget& t) {
        t.responses["info show"] =
            "firmware name: CHESTER Clime\nclaim token: 0123456789abcdef\nble passkey: 654321\n";
    });
    {
        Recorder* events = nullptr;
        auto session = openConnected(opts, events);
        ASSERT_TRUE(session);
        ASSERT_TRUE(session->sendLine("info show"));
        ASSERT_TRUE(waitFor([&] { return events->lines.size() >= 4; }));
        // The session itself (the console view) is unchanged.
        bool shown = false;
        for (const auto& line : events->lines) {
            shown = shown || line.text == "claim token: 0123456789abcdef";
        }
        EXPECT_TRUE(shown);
    }
    std::ifstream input(file);
    std::stringstream content;
    content << input.rdbuf();
    const std::string text = content.str();
    EXPECT_EQ(text.find("0123456789abcdef"), std::string::npos) << text;
    EXPECT_EQ(text.find("654321"), std::string::npos) << text;
    EXPECT_NE(text.find(" > claim token: <redacted>"), std::string::npos) << text;
    EXPECT_NE(text.find(" > ble passkey: <redacted>"), std::string::npos) << text;
    EXPECT_NE(text.find(" > firmware name: CHESTER Clime"), std::string::npos) << text;
}

TEST_F(Session, NoConsoleFileIsEmpty) {
    Recorder* events = nullptr;
    auto session = openConnected(options(), events); // consoleFile = empty path: none
    ASSERT_TRUE(session);
    ASSERT_TRUE(session->sendLine("x"));
    ASSERT_TRUE(waitFor([&] { return !events->lines.empty(); }));
    EXPECT_TRUE(session->consoleFile().empty());
}

TEST_F(Session, ConsoleFileIsEmptyAfterAWriteFailure) {
    const fs::path full("/dev/full"); // every write fails with ENOSPC
    if (!fs::exists(full)) {
        GTEST_SKIP() << "no /dev/full";
    }
    SessionOptions opts = options();
    opts.consoleFile = full;
    Recorder* events = nullptr;
    auto session = openConnected(opts, events);
    ASSERT_TRUE(session);
    ASSERT_TRUE(session->sendLine("x")); // a line to write (the sink flushes every cycle)
    ASSERT_TRUE(waitFor([&] {
        return std::ranges::any_of(events->warnings, [](const hwio::Error& warning) {
            return warning.code == ErrorCode::IoWriteFailed;
        });
    }));
    EXPECT_TRUE(session->consoleFile().empty());
}

TEST_F(Session, RegistryDestructionClosesSessions) {
    auto session = open(options());
    ASSERT_TRUE(session);
    destroyRegistry();
    EXPECT_FALSE((*session)->sendLine("x"));
}

// ---- review fixes (code review 2026-10-09) and user decisions ---------------------------------

// Review fix 2: a probe that stops answering (USB unplug) no longer blocks auto-reconnect.
TEST_F(Session, AutoReconnectRecoversAfterProbeUnplug) {
    SessionOptions opts = options();
    opts.autoReconnect = true;
    Recorder* events = nullptr;
    auto session = openConnected(opts, events);
    ASSERT_TRUE(session);
    ASSERT_TRUE(waitForCount(&ScriptedTarget::hwStatusCalls, 1)); // a healthy VTref reading
    const auto probes = target().get([](ScriptedTarget& t) { return t.probes; });
    target().set([](ScriptedTarget& t) {
        t.hardwareStatusFails = true; // unplugged
        t.readFails = true;
        t.probes.clear();
    });
    ASSERT_TRUE(waitFor([&] { return events->reached(ConnectionState::Disconnected); }));
    ASSERT_TRUE(waitForCount(&ScriptedTarget::lists, 2)); // retries while unplugged
    target().set([&probes](ScriptedTarget& t) {
        t.hardwareStatusFails = false; // plugged in again
        t.readFails = false;
        t.probes = probes;
    });
    EXPECT_TRUE(waitFor([&] { return events->reached(ConnectionState::Connected); },
                        std::chrono::milliseconds(5000)));
}

// Review R22: the network-J-Link check (a network scan) runs on the first failed open of the
// probe only, not on every auto-reconnect retry while the USB probe is unplugged.
TEST_F(Session, NetworkProbeCheckRunsOnceDuringRetries) {
    SessionOptions opts = options();
    opts.autoReconnect = true;
    opts.probeSn = defaultSerial;
    Recorder* events = nullptr;
    auto session = openConnected(opts, events);
    ASSERT_TRUE(session);
    EXPECT_EQ(target().get([](ScriptedTarget& t) { return t.ipLists; }), 0);
    target().set([](ScriptedTarget& t) {
        t.readFails = true;
        t.probes.clear(); // unplugged: every retry fails with probe.not_found
    });
    ASSERT_TRUE(waitFor([&] {
        return events->reached(ConnectionState::Disconnected) &&
               events->connections.back().error.value_or(hwio::Error{}).code ==
                   ErrorCode::ProbeNotFound;
    }));
    ASSERT_TRUE(waitForCount(&ScriptedTarget::lists, 5)); // several retries
    EXPECT_EQ(target().get([](ScriptedTarget& t) { return t.ipLists; }), 1);
}

// Review fix 3: automatic retries report neither Connecting nor an unchanged Disconnected; the
// console file gets the same (de-duplicated) '@' lines. An explicit reconnect reports Connecting.
TEST_F(Session, AutomaticRetriesReportOnlyChanges) {
    const fs::path file = root() / "retries.log";
    SessionOptions opts = options();
    opts.autoReconnect = true;
    opts.consoleFile = file;
    Recorder* events = nullptr;
    auto session = openConnected(opts, events);
    ASSERT_TRUE(session);
    target().set([](ScriptedTarget& t) {
        t.readFails = true;
        t.probes.clear(); // every retry fails with probe.not_found
    });
    ASSERT_TRUE(waitFor([&] {
        return events->reached(ConnectionState::Disconnected) &&
               events->connections.back().error.value_or(hwio::Error{}).code ==
                   ErrorCode::ProbeNotFound;
    }));
    ASSERT_TRUE(waitForCount(&ScriptedTarget::lists, 4));       // several automatic retries
    EXPECT_EQ(events->count(ConnectionState::Connecting), 1);   // the initial one only
    EXPECT_EQ(events->count(ConnectionState::Disconnected), 2); // read failed, then not found

    ASSERT_TRUE(session->reconnect()); // explicit: Connecting, then Disconnected again
    ASSERT_TRUE(waitFor([&] {
        return events->count(ConnectionState::Connecting) == 2 &&
               events->count(ConnectionState::Disconnected) == 3;
    }));
    ASSERT_TRUE(waitForCount(&ScriptedTarget::lists, 3)); // further automatic retries stay quiet
    EXPECT_EQ(events->count(ConnectionState::Disconnected), 3);
    session->close();
    std::ifstream input(file);
    int disconnectedLines = 0;
    for (std::string line; std::getline(input, line);) {
        disconnectedLines += line.find(" @ disconnected") != std::string::npos ? 1 : 0;
    }
    EXPECT_EQ(disconnectedLines, events->count(ConnectionState::Disconnected));
}

// Decided 2026-10-09 (rttt): with auto-reconnect a first attempt without power is not fatal; the
// retries wait for power although no healthy reading was ever seen.
// The probe reads a low non-zero VTref (0 mV without a healthy reading is not trusted, R21).
TEST_F(Session, FirstAttemptWithoutPowerWaitsForPowerWithAutoReconnect) {
    target().set([](ScriptedTarget& t) { t.vtref = 150; });
    SessionOptions opts = options();
    opts.autoReconnect = true;
    auto session = open(opts);
    ASSERT_TRUE(session);
    Recorder events(**session);
    EXPECT_TRUE(hwio::device::waitForFirstAttempt(**session, std::chrono::milliseconds(5000)));
    EXPECT_EQ((*session)->connection().state, ConnectionState::Disconnected);
    EXPECT_EQ((*session)->connection().error.value_or(hwio::Error{}).code,
              ErrorCode::TargetNoPower);
    const int connects = target().get([](ScriptedTarget& t) { return t.connects; });
    // Retries stay off the probe while unpowered (each interval checks the power).
    ASSERT_TRUE(waitForCount(&ScriptedTarget::hwStatusCalls, 4));
    EXPECT_EQ(target().get([](ScriptedTarget& t) { return t.connects; }), connects);
    target().set([](ScriptedTarget& t) { t.vtref = 3300; });
    EXPECT_TRUE(waitFor([&] { return events.reached(ConnectionState::Connected); }));
}

TEST_F(Session, WaitForFirstAttemptFailsOnFatalErrors) {
    target().set([](ScriptedTarget& t) { t.probes.clear(); });
    SessionOptions opts = options();
    opts.autoReconnect = true;
    auto session = open(opts);
    ASSERT_TRUE(session);
    const auto status =
        hwio::device::waitForFirstAttempt(**session, std::chrono::milliseconds(5000));
    ASSERT_FALSE(status);
    EXPECT_EQ(status.error().code, ErrorCode::ProbeNotFound); // probe errors stay fatal
}

// Review fix 9: a session stopped on purpose (no error) ends the wait as cancelled at once.
TEST_F(Session, WaitUntilConnectedOnASuspendedSessionIsCancelled) {
    Recorder* events = nullptr;
    auto session = openConnected(options(), events);
    ASSERT_TRUE(session);
    ASSERT_TRUE(session->suspend());
    ASSERT_TRUE(waitFor([&] { return events->reached(ConnectionState::Stopped); }));
    const auto start = std::chrono::steady_clock::now();
    const auto status = hwio::device::waitUntilConnected(*session, std::chrono::milliseconds(5000));
    EXPECT_LT(std::chrono::steady_clock::now() - start, std::chrono::milliseconds(1000));
    ASSERT_FALSE(status);
    EXPECT_EQ(status.error().code, ErrorCode::Cancelled);
}

// ---- independent review 2026-10-10 ------------------------------------------------------------

// Review R10: when the event queue overflows only console lines are dropped; state changes,
// warnings and the probe identity arrive in order, and the drop count is exact.
TEST_F(Session, EventOverflowDropsOnlyConsoleLines) {
    target().set([](ScriptedTarget& t) {
        t.up[0].size = 64 * 1024;
        t.downBuffers[0].size = 0; // sendLine() gives a warning (unsized buffer)
    });
    Recorder* events = nullptr;
    auto session = openConnected(options(), events);
    ASSERT_TRUE(session);
    const std::size_t linesBefore = events->lines.size();
    const auto connectedBefore = events->count(ConnectionState::Connected);
    std::string burst;
    for (int i = 0; i < 15000; ++i) {
        burst += "x\n";
    }
    // From here on the owner thread does not drain: the queue (10 000) overflows.
    target().output(0, burst);
    ASSERT_TRUE(waitUntilOutputEmitted());
    ASSERT_TRUE(session->sendLine("version")); // warning
    target().set([](ScriptedTarget& t) { t.probes[0].product = "Renamed Probe"; });
    ASSERT_TRUE(session->reconnect()); // ProbeIdentified, Connecting, Connected
    ASSERT_TRUE(waitWithoutEvents(
        [this] { return target().get([](ScriptedTarget& t) { return t.opens; }) >= 2; }));
    target().output(0, burst);
    ASSERT_TRUE(waitUntilOutputEmitted());
    ASSERT_TRUE(waitFor([&] {
        return events->count(ConnectionState::Connected) == connectedBefore + 1 &&
               events->lines.size() - linesBefore + events->dropped == 30000U;
    })) << "lines "
        << events->lines.size() - linesBefore << " dropped " << events->dropped;
    EXPECT_GT(events->dropped, 0U);
    EXPECT_EQ(events->connections.back().state, ConnectionState::Connected);
    EXPECT_EQ(session->probe().product, "Renamed Probe"); // ProbeIdentified arrived
    ASSERT_FALSE(events->warnings.empty());
    EXPECT_EQ(events->warnings.back().code, ErrorCode::TargetRttBufferNotFound);
}

// Review R54: echo lines (Direction::In) are never dropped on an event-queue overflow (only shell
// and log output is), so a caller that counts the written lines (`chester app command`) sees every
// echo. 40 commands, each answered by 500 lines, while the owner thread does not drain: 20 000
// output lines overflow the queue (10 000); every echo arrives, in order.
TEST_F(Session, EventOverflowKeepsEveryEcho) {
    constexpr int commands = 40;
    constexpr int answerLines = 500;
    std::string answer;
    for (int i = 0; i < answerLines; ++i) {
        answer += "x\n";
    }
    target().set([&answer](ScriptedTarget& t) {
        t.up[0].size = 64 * 1024;
        t.downBuffers[0].size = 64;
        for (int i = 0; i < commands; ++i) {
            t.responses["cmd" + std::to_string(i)] = answer;
        }
    });
    Recorder* events = nullptr;
    auto session = openConnected(options(), events);
    ASSERT_TRUE(session);
    const std::size_t linesBefore = events->lines.size();
    // From here on the owner thread does not drain until every command was written and answered.
    for (int i = 0; i < commands; ++i) {
        ASSERT_TRUE(session->sendLine("cmd" + std::to_string(i)));
    }
    ASSERT_TRUE(waitWithoutEvents([this] {
        return target().written().ends_with("cmd" + std::to_string(commands - 1) + "\n");
    }));
    ASSERT_TRUE(waitUntilOutputEmitted());
    const std::size_t total = static_cast<std::size_t>(commands) * (answerLines + 1);
    ASSERT_TRUE(waitFor([&] {
        return events->lines.size() - linesBefore + events->dropped == total;
    })) << "lines "
        << events->lines.size() - linesBefore << " dropped " << events->dropped;
    EXPECT_GT(events->dropped, 0U);
    const std::vector<std::string> echoes = events->texts(Channel::Shell, Direction::In);
    ASSERT_EQ(echoes.size(), static_cast<std::size_t>(commands));
    for (int i = 0; i < commands; ++i) {
        EXPECT_EQ(echoes.at(static_cast<std::size_t>(i)), "cmd" + std::to_string(i));
    }
}

// Review R52: a failed JLINKARM_GetHWStatus during the session (the J-Link did not answer) is
// reported as probe.io_failed, not probe.not_found.
TEST_F(Session, FailedStatusReadIsProbeIoFailed) {
    Recorder* events = nullptr;
    auto session = openConnected(options(), events);
    ASSERT_TRUE(session);
    target().set([](ScriptedTarget& t) { t.hardwareStatusFails = true; });
    ASSERT_TRUE(waitFor([&] { return events->reached(ConnectionState::Disconnected); }));
    EXPECT_EQ(events->connections.back().error.value_or(hwio::Error{}).code,
              ErrorCode::ProbeIoFailed);
}

// ADR-0090 / review R49: a session connects at the automatic speed (JLINKARM_SetSpeed(0)) unless
// a kHz value is given; then every speed call uses that fixed value.
TEST_F(Session, SpeedIsAutomaticByDefaultAndFixedWhenGiven) {
    SessionOptions opts = options();
    opts.speedKhz = std::nullopt;
    Recorder* events = nullptr;
    auto session = openConnected(opts, events);
    ASSERT_TRUE(session);
    const auto automatic = target().get([](ScriptedTarget& t) { return t.speeds; });
    ASSERT_GE(automatic.size(), 2U); // before the connect and after `Device =`
    for (const std::uint32_t speed : automatic) {
        EXPECT_EQ(speed, 0U);
    }
    session->close();
    session.reset();

    target().set([](ScriptedTarget& t) { t.speeds.clear(); });
    opts.speedKhz = 4000;
    auto fixed = openConnected(opts, events);
    ASSERT_TRUE(fixed);
    const auto fixedSpeeds = target().get([](ScriptedTarget& t) { return t.speeds; });
    ASSERT_GE(fixedSpeeds.size(), 2U);
    for (const std::uint32_t speed : fixedSpeeds) {
        EXPECT_EQ(speed, 4000U);
    }
}

// Review R13: a power loss is detected while the target keeps printing.
TEST_F(Session, PowerLossIsDetectedDuringContinuousOutput) {
    Recorder* events = nullptr;
    auto session = openConnected(options(), events);
    ASSERT_TRUE(session);
    target().set([](ScriptedTarget& t) { t.vtref = 0; });
    EXPECT_TRUE(waitFor([&] {
        target().output(0, "still printing\n"); // data every event-loop round
        return events->reached(ConnectionState::Disconnected);
    }));
    EXPECT_EQ(events->connections.back().error.value_or(hwio::Error{}).code,
              ErrorCode::TargetNoPower);
}

// Review R31: retries that fail the same way (firmware without RTT: every attach ends with
// target.rtt_not_found after its deadline, which is as long as the reconnect interval here) are
// paced from the END of each attempt, not run back to back; a command sent meanwhile is handled
// within one attempt plus one cycle.
TEST_F(Session, FailedRetriesArePacedFromTheEndOfEachAttempt) {
    const auto interval = std::chrono::milliseconds(300);
    const auto deadline = std::chrono::milliseconds(300);
    setReconnectInterval(interval);
    setAttachDeadline(deadline);
    target().set([](ScriptedTarget& t) { t.controlBlockFound = false; });
    SessionOptions opts = options();
    opts.autoReconnect = true;
    auto session = open(opts);
    ASSERT_TRUE(session);
    Recorder events(**session);
    ASSERT_TRUE(waitFor([&] {
        return events.reached(ConnectionState::Disconnected) &&
               events.connections.back().error.value_or(hwio::Error{}).code ==
                   ErrorCode::TargetRttNotFound;
    }));
    ASSERT_TRUE(
        waitFor([&] { return target().get([](ScriptedTarget& t) { return t.rttStarts; }) >= 2; }));
    const auto sent = std::chrono::steady_clock::now();
    ASSERT_TRUE((*session)->sendLine("version"));
    ASSERT_TRUE(waitFor([&] { return !events.warnings.empty(); }));
    const auto handled = std::chrono::steady_clock::now() - sent;
    EXPECT_EQ(events.warnings.back().code, ErrorCode::TargetNotConnected);
    // One attempt (the attach deadline) plus one cycle, with slack for the sanitizer builds.
    EXPECT_LT(handled, deadline + std::chrono::milliseconds(1000));
    ASSERT_TRUE(
        waitFor([&] { return target().get([](ScriptedTarget& t) { return t.rttStarts; }) >= 5; }));
    const auto [starts, stops] =
        target().get([](ScriptedTarget& t) { return std::pair(t.rttStartTimes, t.rttStopTimes); });
    // Each attempt ends with rttStop() at its deadline; the next rttStart() is at least one
    // reconnect interval later.
    for (std::size_t k = 1; k < starts.size(); ++k) {
        std::optional<std::chrono::steady_clock::time_point> previousEnd;
        for (const auto stop : stops) {
            if (stop <= starts[k]) {
                previousEnd = stop;
            }
        }
        ASSERT_TRUE(previousEnd.has_value()) << "attempt " << k;
        EXPECT_GE(starts[k] - previousEnd.value_or(starts[k]), interval)
            << "attempt " << k << " started "
            << std::chrono::duration_cast<std::chrono::milliseconds>(
                   starts[k] - previousEnd.value_or(starts[k]))
                   .count()
            << " ms after the previous one ended";
    }
    for (const auto& event : events.connections) {
        EXPECT_NE(event.state, ConnectionState::Connected);
    }
}

// Review R33: a probe that always reads 0 mV and one failed status read: the next successful
// read counts as powered, so data reports Connected again.
TEST_F(Session, AlwaysZeroVoltProbeRecoversAfterAFailedStatusRead) {
    target().set([](ScriptedTarget& t) { t.reportedVtref = 0; });
    Recorder* events = nullptr;
    auto session = openConnected(options(), events);
    ASSERT_TRUE(session);
    target().set([](ScriptedTarget& t) { t.hardwareStatusFails = true; });
    ASSERT_TRUE(waitFor([&] { return events->reached(ConnectionState::Disconnected); }));
    target().set([](ScriptedTarget& t) { t.hardwareStatusFails = false; });
    ASSERT_TRUE(waitForCount(&ScriptedTarget::hwStatusCalls, 2)); // successful reads again
    EXPECT_TRUE(waitFor([&] {
        target().output(0, "data\n");
        return events->reached(ConnectionState::Connected);
    }));
}

// Review R43: each term of connectTimeoutFor() dominates one first connect below (the other terms
// are small). The attempt ends with its own result (target.rtt_not_found, or Connected); it takes
// at most the timeout, and longer than the timeout would be without that term: dropping the term
// from the formula makes the test fail.
// Plan 0083 (ADR-0534): the attempt runs on simulated time, so a stall of the machine does not
// change its duration.
// The budgets below leave out the boot settle (ADR-0425; bootSettle 0) unless they test it: the
// fixture's target is idle, so its settle (20 ms) stays within the margin.
class ConnectTimeout : public Session {
protected:
    struct Attempt {
        hwio::Status status;
        std::chrono::milliseconds elapsed{0};
    };

    // The timeout of the test timings with `budget`; checked against the hand-computed value.
    std::chrono::milliseconds timeoutFor(const hwio::device::ConnectTimeoutBudget& budget,
                                         std::chrono::milliseconds handComputed) {
        const hwio::device::detail::SessionTiming timing = hooks().timing;
        const auto timeout = hwio::device::connectTimeoutFor(timing.probe, timing.rtt, budget);
        EXPECT_EQ(timeout, handComputed);
        return timeout;
    }

    // The first connect and its simulated duration. The clock stands still once the attempt has
    // ended (an idle session waits on the command queue, in real time).
    Attempt connectOnce() {
        // Real time: guards only against a hang, nothing below measures it.
        constexpr std::chrono::minutes hangGuard{2};
        const auto begin = simulatedNow(); // before the worker starts
        auto session = open(options());
        EXPECT_TRUE(session);
        if (!session) {
            return {.status = hwio::fail(ErrorCode::InternalUnexpected)};
        }
        Attempt attempt{.status = hwio::device::waitUntilConnected(**session, hangGuard)};
        attempt.elapsed =
            std::chrono::duration_cast<std::chrono::milliseconds>(simulatedNow() - begin);
        return attempt;
    }

    // `timeout` covers the attempt, but would not without `term`.
    static void expectCovered(const Attempt& attempt, std::chrono::milliseconds timeout,
                              std::chrono::milliseconds term) {
        EXPECT_LE(attempt.elapsed, timeout);
        EXPECT_GT(attempt.elapsed, timeout - term);
    }

    static void expectNoRtt(const Attempt& attempt) {
        ASSERT_FALSE(attempt.status);
        EXPECT_EQ(attempt.status.error().code, ErrorCode::TargetRttNotFound)
            << attempt.status.error().detail;
    }

    // Small terms: 5 ms retry delay, 50 ms logger wait (the fixture's), 100 ms attach deadline.
    void SetUp() override {
        useSimulatedTime();
        setAttachDeadline(std::chrono::milliseconds(100));
    }
};

// Review R38 / R43: connectTimeoutFor() against hand-computed values. Production timings:
// 5 s library load + 3 x (3 s connect + 0.5 s retry delay) + 15 s attach deadline + 3 s logger
// wait + 3 s boot settle (ADR-0425) + 2 s margin = 38.5 s. With distinct powers of ten per term, a
// term that is dropped, counted twice or not multiplied by the connect attempts changes the digits.
TEST_F(ConnectTimeout, HandComputedValues) {
    using std::chrono::milliseconds;
    EXPECT_EQ(hwio::device::connectTimeoutFor(hwio::jlink::ProbeTiming{}, hwio::jlink::RttTiming{}),
              milliseconds(38500));
    EXPECT_EQ(hwio::device::defaultConnectTimeout, milliseconds(38500));
    // ADR-0110: the attach deadline of the speed; 30 s at 500 kHz, capped at 60 s.
    EXPECT_EQ(hwio::device::connectTimeoutForSpeed(std::nullopt), milliseconds(38500));
    EXPECT_EQ(hwio::device::connectTimeoutForSpeed(1000), milliseconds(38500));
    EXPECT_EQ(hwio::device::connectTimeoutForSpeed(500), milliseconds(53500));
    EXPECT_EQ(hwio::device::connectTimeoutForSpeed(100), milliseconds(83500));
    hwio::jlink::ProbeTiming probe;
    probe.connectAttempts = 3;
    probe.connectRetryDelay = milliseconds(100);
    hwio::jlink::RttTiming rtt;
    rtt.attachDeadline = milliseconds(1000);
    rtt.loggerWait = milliseconds(10000);
    const hwio::device::ConnectTimeoutBudget budget{.libraryLoad = milliseconds(1),
                                                    .connectAttempt = milliseconds(10),
                                                    .margin = milliseconds(100000),
                                                    .bootSettle = milliseconds(1000000)};
    // 1 + 3 x (10 + 100) + 1000 + 10000 + 1000000 + 100000
    EXPECT_EQ(hwio::device::connectTimeoutFor(probe, rtt, budget), milliseconds(1111331));
}

// ADR-0110: the CLI warning before connecting at a fixed speed below 125 kHz.
TEST(SlowSpeedWarning, OnlyBelow125kHz) {
    EXPECT_FALSE(hwio::device::slowSpeedWarning(std::nullopt));
    EXPECT_FALSE(hwio::device::slowSpeedWarning(125));
    EXPECT_EQ(hwio::device::slowSpeedWarning(100).value_or(std::string()),
              "At this J-Link speed the console may not be found within 60 s. Use auto or "
              "1000 kHz or more.");
}

TEST_F(ConnectTimeout, LibraryLoadTermCoversASlowLoad) {
    using std::chrono::milliseconds;
    setLoadDelay(milliseconds(800));
    target().set([](ScriptedTarget& t) { t.controlBlockFound = false; });
    const hwio::device::ConnectTimeoutBudget budget{.libraryLoad = milliseconds(1000),
                                                    .connectAttempt = milliseconds(50),
                                                    .margin = milliseconds(300),
                                                    .bootSettle = milliseconds(0)};
    // 1000 + 3 x (50 + 5) + 100 + 50 + 300
    const auto timeout = timeoutFor(budget, milliseconds(1615));
    const Attempt attempt = connectOnce();
    expectNoRtt(attempt);
    expectCovered(attempt, timeout, budget.libraryLoad);
}

TEST_F(ConnectTimeout, ConnectAttemptTermCoversThreeSlowConnects) {
    using std::chrono::milliseconds;
    target().set([](ScriptedTarget& t) {
        t.connectFailures = 2;
        t.connectDelay = milliseconds(450);
        t.controlBlockFound = false;
    });
    const hwio::device::ConnectTimeoutBudget budget{.libraryLoad = milliseconds(100),
                                                    .connectAttempt = milliseconds(500),
                                                    .margin = milliseconds(300),
                                                    .bootSettle = milliseconds(0)};
    // 100 + 3 x (500 + 5) + 100 + 50 + 300
    const auto timeout = timeoutFor(budget, milliseconds(2065));
    const Attempt attempt = connectOnce();
    expectNoRtt(attempt);
    EXPECT_EQ(target().get([](ScriptedTarget& t) { return t.connects; }), 3);
    // Not covered by one connect attempt alone (the term must be multiplied by the attempts).
    expectCovered(attempt, timeout, 2 * budget.connectAttempt);
}

TEST_F(ConnectTimeout, RetryDelayTermCoversTheDelaysBetweenConnects) {
    using std::chrono::milliseconds;
    setConnectRetryDelay(milliseconds(500));
    target().set([](ScriptedTarget& t) {
        t.connectFailures = 2;
        t.controlBlockFound = false;
    });
    const hwio::device::ConnectTimeoutBudget budget{.libraryLoad = milliseconds(100),
                                                    .connectAttempt = milliseconds(50),
                                                    .margin = milliseconds(300),
                                                    .bootSettle = milliseconds(0)};
    // 100 + 3 x (50 + 500) + 100 + 50 + 300
    const auto timeout = timeoutFor(budget, milliseconds(2200));
    const Attempt attempt = connectOnce();
    expectNoRtt(attempt);
    EXPECT_EQ(target().get([](ScriptedTarget& t) { return t.connects; }), 3);
    expectCovered(attempt, timeout, 3 * milliseconds(500));
}

TEST_F(ConnectTimeout, AttachDeadlineTermCoversFirmwareWithoutRtt) {
    using std::chrono::milliseconds;
    setAttachDeadline(milliseconds(1000));
    target().set([](ScriptedTarget& t) { t.controlBlockFound = false; });
    const hwio::device::ConnectTimeoutBudget budget{.libraryLoad = milliseconds(100),
                                                    .connectAttempt = milliseconds(50),
                                                    .margin = milliseconds(300),
                                                    .bootSettle = milliseconds(0)};
    // 100 + 3 x (50 + 5) + 1000 + 50 + 300
    const auto timeout = timeoutFor(budget, milliseconds(1615));
    const Attempt attempt = connectOnce();
    expectNoRtt(attempt);
    expectCovered(attempt, timeout, milliseconds(1000));
}

// The terminal is found at once, the logger buffer never: the session connects without logs after
// the logger wait (which runs after the attach deadline's search, not inside it).
TEST_F(ConnectTimeout, LoggerWaitTermCoversALateLogger) {
    using std::chrono::milliseconds;
    setLoggerWait(milliseconds(1000));
    target().set(
        [](ScriptedTarget& t) { t.up = {{.name = "Terminal", .size = 1024, .flags = 0}}; });
    const hwio::device::ConnectTimeoutBudget budget{.libraryLoad = milliseconds(100),
                                                    .connectAttempt = milliseconds(50),
                                                    .margin = milliseconds(300),
                                                    .bootSettle = milliseconds(0)};
    // 100 + 3 x (50 + 5) + 100 + 1000 + 300
    const auto timeout = timeoutFor(budget, milliseconds(1665));
    const Attempt attempt = connectOnce();
    ASSERT_TRUE(attempt.status) << attempt.status.error().detail;
    expectCovered(attempt, timeout, milliseconds(1000));
}

// The margin absorbs delays outside the modelled terms; here a probe open that takes longer than
// the library-load budget.
TEST_F(ConnectTimeout, MarginCoversOtherDelays) {
    using std::chrono::milliseconds;
    target().set([](ScriptedTarget& t) {
        t.openDelay = milliseconds(700);
        t.controlBlockFound = false;
    });
    const hwio::device::ConnectTimeoutBudget budget{.libraryLoad = milliseconds(100),
                                                    .connectAttempt = milliseconds(50),
                                                    .margin = milliseconds(1000),
                                                    .bootSettle = milliseconds(0)};
    // 100 + 3 x (50 + 5) + 100 + 50 + 1000
    const auto timeout = timeoutFor(budget, milliseconds(1415));
    const Attempt attempt = connectOnce();
    expectNoRtt(attempt);
    expectCovered(attempt, timeout, budget.margin);
}

// ADR-0425: a firmware that keeps printing after the attach is Connected after bootSettleMax.
TEST_F(ConnectTimeout, BootSettleTermCoversAStreamingBoot) {
    using std::chrono::milliseconds;
    setBootSettle(milliseconds(200), milliseconds(1000));
    target().set([](ScriptedTarget& t) { t.endlessOutput = "boot\n"; });
    const hwio::device::ConnectTimeoutBudget budget{.libraryLoad = milliseconds(100),
                                                    .connectAttempt = milliseconds(50),
                                                    .margin = milliseconds(300),
                                                    .bootSettle = milliseconds(1000)};
    // 100 + 3 x (50 + 5) + 100 + 50 + 1000 + 300
    const auto timeout = timeoutFor(budget, milliseconds(1715));
    const Attempt attempt = connectOnce();
    ASSERT_TRUE(attempt.status) << attempt.status.error().detail;
    expectCovered(attempt, timeout, budget.bootSettle);
}

// ---- ADR-0091: the target voltage in connection events ---------------------------------------

TEST_F(Session, ConnectedEventCarriesTheTargetVoltage) {
    target().set([](ScriptedTarget& t) { t.vtref = 3280; });
    Recorder* events = nullptr;
    auto session = openConnected(options(), events);
    ASSERT_TRUE(session);
    EXPECT_EQ(events->connections.back().targetMillivolts, 3280);
    EXPECT_FALSE(events->connections.front().targetMillivolts.has_value()); // Connecting
    // A power loss is reported with the voltage that was measured.
    target().set([](ScriptedTarget& t) { t.reportedVtref = 400; });
    ASSERT_TRUE(waitFor([&] { return events->reached(ConnectionState::Disconnected); }));
    EXPECT_EQ(events->connections.back().targetMillivolts, 400);
}

TEST_F(Session, ProbeThatCannotMeasureReportsNoVoltage) {
    target().set([](ScriptedTarget& t) { t.reportedVtref = 0; }); // always 0 mV
    Recorder* events = nullptr;
    auto session = openConnected(options(), events);
    ASSERT_TRUE(session);
    EXPECT_FALSE(events->connections.back().targetMillivolts.has_value());
}

} // namespace
