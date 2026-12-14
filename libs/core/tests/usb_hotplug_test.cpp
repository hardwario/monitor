// The USB hot-plug monitor (plan 0078 step 8b, ADR-0508, ADR-0514): the platform-independent
// matching of Linux uevents, Windows symbolic links and the macOS vendor check (every
// platform), the coalescing core with the fake monitor (0 / 1 / 100 arrivals, stop while
// arrivals come in from another thread: run under TSan), and on Linux the netlink monitor's read
// path over a socketpair and its socket-open failure.

#include "fake_usb_hotplug_monitor.h"
#include "hwio/core/error.h"
#include "hwio/core/log.h"
#include "hwio/core/result.h"
#include "hwio/core/usb_hotplug_monitor.h"
#include "usb_hotplug_match.h"

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QLoggingCategory>
#include <QMessageLogContext>
#include <QObject>
#include <QString>
#include <QStringLiteral>
#include <QtLogging>
#include <QtSystemDetection>

#include <gtest/gtest.h>

#ifdef Q_OS_LINUX
#include "usb_hotplug_linux.h"

#include <array>
#include <sys/socket.h>
#include <sys/types.h>
#endif

#include <atomic>
#include <chrono>
#include <cstddef>
#include <expected>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <stop_token>
#include <string>
#include <string_view>
#include <thread>
#include <utility>

namespace {

using hwio::ErrorCode;
using hwio::diag::isSeggerDeviceInterfaceLink;
using hwio::diag::isSeggerUsbAddUevent;
using hwio::diag::IUsbHotplugMonitor;
using hwio::test::FakeUsbHotplugMonitor;
using namespace std::string_literals;
using namespace std::string_view_literals;

bool matches(std::string_view uevent) { return isSeggerUsbAddUevent(std::span(uevent)); }

// A kernel uevent of a J-Link (PRODUCT=vendor/product/bcdDevice in hex without leading zeros).
constexpr std::string_view jlinkAdd =
    "add@/devices/pci0000:00/0000:00:14.0/usb1/1-2\0ACTION=add\0"
    "DEVPATH=/devices/pci0000:00/0000:00:14.0/usb1/1-2\0SUBSYSTEM=usb\0MAJOR=189\0MINOR=5\0"
    "DEVNAME=bus/usb/001/006\0DEVTYPE=usb_device\0PRODUCT=1366/105/100\0TYPE=239/2/1\0"
    "BUSNUM=001\0DEVNUM=006\0SEQNUM=4321\0"sv;

std::string replaced(std::string_view text, std::string_view from, std::string_view to) {
    std::string result(text);
    const auto at = result.find(from);
    EXPECT_NE(at, std::string::npos) << from;
    result.replace(at, from.size(), to);
    return result;
}

TEST(UsbHotplugMatch, KernelUeventOfASeggerDeviceArrival) {
    EXPECT_TRUE(matches(jlinkAdd));
    // The last field without its terminating NUL, and udev's ID_VENDOR_ID without PRODUCT.
    EXPECT_TRUE(matches(jlinkAdd.substr(0, jlinkAdd.size() - 1)));
    EXPECT_TRUE(matches("ACTION=add\0SUBSYSTEM=usb\0DEVTYPE=usb_device\0ID_VENDOR_ID=1366\0"sv));
    EXPECT_TRUE(matches(replaced(jlinkAdd, "PRODUCT=1366/", "PRODUCT=01366/")));
}

TEST(UsbHotplugMatch, OtherUeventsDoNotMatch) {
    EXPECT_FALSE(matches(""));
    EXPECT_FALSE(matches(replaced(jlinkAdd, "ACTION=add", "ACTION=remove")));
    EXPECT_FALSE(matches(replaced(jlinkAdd, "ACTION=add", "ACTION=bind")));
    EXPECT_FALSE(matches(replaced(jlinkAdd, "DEVTYPE=usb_device", "DEVTYPE=usb_interface")));
    EXPECT_FALSE(matches(replaced(jlinkAdd, "SUBSYSTEM=usb", "SUBSYSTEM=tty")));
    EXPECT_FALSE(matches(replaced(jlinkAdd, "PRODUCT=1366/", "PRODUCT=1d6b/")));
    EXPECT_FALSE(matches(replaced(jlinkAdd, "PRODUCT=1366/", "PRODUCT=13660/")));
    EXPECT_FALSE(matches(replaced(jlinkAdd, "PRODUCT=1366/", "PRODUCT=13x6/")));
    EXPECT_FALSE(matches(replaced(jlinkAdd, "PRODUCT=1366/", "PRODUCT=/")));
    // No vendor at all.
    EXPECT_FALSE(matches("ACTION=add\0SUBSYSTEM=usb\0DEVTYPE=usb_device\0"sv));
}

TEST(UsbHotplugMatch, UeventFieldsAreBounded) {
    std::string padded = "ACTION=add\0SUBSYSTEM=usb\0DEVTYPE=usb_device\0"s;
    for (std::size_t i = 3; i < hwio::diag::maxUeventFields; ++i) {
        padded += "X=1"sv;
        padded += '\0';
    }
    EXPECT_FALSE(matches(padded + "PRODUCT=1366/105/100"));
    // Within the field bound but beyond maxUeventBytes.
    std::string large = "ACTION=add\0SUBSYSTEM=usb\0DEVTYPE=usb_device\0X="s;
    large.append(hwio::diag::maxUeventBytes, 'a');
    large += '\0';
    EXPECT_FALSE(matches(large + "PRODUCT=1366/105/100"));
}

TEST(UsbHotplugMatch, WindowsSymbolicLink) {
    EXPECT_TRUE(isSeggerDeviceInterfaceLink(
        L"\\\\?\\USB#VID_1366&PID_0105#000801000001#{a5dcbf10-6530-11d2-901f-00c04fb951ed}"));
    EXPECT_TRUE(isSeggerDeviceInterfaceLink(
        L"\\\\?\\usb#vid_1366&pid_1015#000123456789#{a5dcbf10-6530-11d2-901f-00c04fb951ed}"));
    EXPECT_TRUE(isSeggerDeviceInterfaceLink(L"USB\\Vid_1366&Pid_0101\\1"));
    EXPECT_FALSE(isSeggerDeviceInterfaceLink(
        L"\\\\?\\USB#VID_1D6B&PID_0002#5&1366#{a5dcbf10-6530-11d2-901f-00c04fb951ed}"));
    EXPECT_FALSE(isSeggerDeviceInterfaceLink(L"\\\\?\\USB#VID_13660&PID_0105#1#{x}"));
    EXPECT_FALSE(isSeggerDeviceInterfaceLink(L"\\\\?\\USB#XVID_1366&PID_0105#1#{x}"));
    EXPECT_FALSE(isSeggerDeviceInterfaceLink(L""));
    std::wstring longLink(hwio::diag::maxSymbolicLinkChars, L'x');
    longLink += L"#VID_1366&PID_0105";
    EXPECT_FALSE(isSeggerDeviceInterfaceLink(longLink));
}

TEST(UsbHotplugMatch, MacOsMatchesTheClassAndChecksTheVendorInTheHandler) {
    const auto matching = hwio::diag::seggerIoKitMatching();
    EXPECT_EQ(matching.className, "IOUSBHostDevice");
    EXPECT_EQ(matching.vendorKey, "idVendor");
    EXPECT_TRUE(hwio::diag::isSeggerVendor(0x1366));
    EXPECT_TRUE(hwio::diag::isSeggerVendor(hwio::diag::seggerUsbVendorIdNumeric));
    EXPECT_FALSE(hwio::diag::isSeggerVendor(0));
    EXPECT_FALSE(hwio::diag::isSeggerVendor(0x1d6b));
    EXPECT_FALSE(hwio::diag::isSeggerVendor(0x11366));
}

// Processes events until `done` or `timeout`.
bool processUntil(const std::function<bool()>& done,
                  std::chrono::milliseconds timeout = std::chrono::milliseconds(2000)) {
    QElapsedTimer timer;
    timer.start();
    while (!done()) {
        if (timer.elapsed() > timeout.count()) {
            return false;
        }
        QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
    }
    return true;
}

// Processes the events posted so far (and a little more for socket notifiers).
void settle() {
    for (int i = 0; i < 5; ++i) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
    }
}

class Arrivals {
public:
    explicit Arrivals(IUsbHotplugMonitor& monitor) {
        QObject::connect(&monitor, &IUsbHotplugMonitor::seggerDeviceArrived, &m_context,
                         [this] { ++m_count; });
    }
    [[nodiscard]] int count() const { return m_count; }

private:
    QObject m_context;
    int m_count = 0;
};

TEST(UsbHotplugMonitor, ArrivalsCoalesceWhilePending) {
    FakeUsbHotplugMonitor monitor;
    const Arrivals arrivals(monitor);
    ASSERT_TRUE(monitor.start());
    EXPECT_TRUE(monitor.isRunning());

    monitor.fire(0);
    settle();
    EXPECT_EQ(arrivals.count(), 0);

    monitor.fire(1);
    EXPECT_EQ(arrivals.count(), 0); // queued, not direct
    settle();
    EXPECT_EQ(arrivals.count(), 1);

    monitor.fire(100);
    settle();
    EXPECT_EQ(arrivals.count(), 2); // 100 arrivals, one notification

    monitor.fire(1); // a new arrival after the delivery
    settle();
    EXPECT_EQ(arrivals.count(), 3);
}

TEST(UsbHotplugMonitor, ArrivalsFromAnotherThreadAreDeliveredOnTheOwnerThread) {
    FakeUsbHotplugMonitor monitor;
    const Arrivals arrivals(monitor);
    ASSERT_TRUE(monitor.start());
    const std::thread::id owner = std::this_thread::get_id();
    std::thread::id deliveredOn;
    QObject::connect(&monitor, &IUsbHotplugMonitor::seggerDeviceArrived, &monitor,
                     [&deliveredOn] { deliveredOn = std::this_thread::get_id(); });
    {
        std::jthread system([&monitor] { monitor.fire(100); });
    }
    settle();
    EXPECT_EQ(arrivals.count(), 1);
    EXPECT_EQ(deliveredOn, owner);
}

TEST(UsbHotplugMonitor, StopDropsThePendingNotification) {
    FakeUsbHotplugMonitor monitor;
    const Arrivals arrivals(monitor);
    ASSERT_TRUE(monitor.start());
    monitor.fire(1);
    monitor.stop();
    EXPECT_FALSE(monitor.isRunning());
    monitor.fire(1); // not listening: ignored
    settle();
    EXPECT_EQ(arrivals.count(), 0);
    EXPECT_EQ(monitor.stopCount(), 1);

    // Restarted: a stale notification of the first run is not delivered, a new one is.
    monitor.fire(1);
    ASSERT_TRUE(monitor.start());
    monitor.fire(3);
    settle();
    EXPECT_EQ(arrivals.count(), 1);
}

TEST(UsbHotplugMonitor, TheSlotMayStopTheMonitor) {
    FakeUsbHotplugMonitor monitor;
    const Arrivals arrivals(monitor);
    // The owner's likely pattern: the first arrival raises the offer and stops listening.
    QObject::connect(&monitor, &IUsbHotplugMonitor::seggerDeviceArrived, &monitor,
                     [&monitor] { monitor.stop(); });
    ASSERT_TRUE(monitor.start());
    monitor.fire(100);
    settle();
    EXPECT_EQ(arrivals.count(), 1);
    EXPECT_FALSE(monitor.isRunning());
    monitor.fire(1);
    settle();
    EXPECT_EQ(arrivals.count(), 1);
}

TEST(UsbHotplugMonitor, StartAndStopAreIdempotent) {
    FakeUsbHotplugMonitor monitor;
    monitor.stop(); // not running: nothing
    EXPECT_EQ(monitor.stopCount(), 0);
    ASSERT_TRUE(monitor.start());
    ASSERT_TRUE(monitor.start());
    EXPECT_EQ(monitor.startCount(), 1);
    monitor.stop();
    monitor.stop();
    EXPECT_EQ(monitor.stopCount(), 1);
}

TEST(UsbHotplugMonitor, AFailedStartLeavesItStopped) {
    FakeUsbHotplugMonitor monitor;
    const Arrivals arrivals(monitor);
    monitor.failStart(hwio::makeError(ErrorCode::IoReadFailed, "sandbox"));
    const hwio::Status started = monitor.start();
    ASSERT_FALSE(started);
    EXPECT_EQ(started.error().code, ErrorCode::IoReadFailed);
    EXPECT_FALSE(monitor.isRunning());
    monitor.fire(5);
    settle();
    EXPECT_EQ(arrivals.count(), 0);
    monitor.failStart(std::nullopt);
    ASSERT_TRUE(monitor.start());
    monitor.fire(1);
    settle();
    EXPECT_EQ(arrivals.count(), 1);
}

// TSan: arrivals keep coming from another thread while the owner stops the monitor; nothing is
// delivered after stop(), and the destructor stops a running monitor.
TEST(UsbHotplugMonitor, StopWhileArrivalsComeInFromAnotherThread) {
    FakeUsbHotplugMonitor monitor;
    const Arrivals arrivals(monitor);
    ASSERT_TRUE(monitor.start());
    std::atomic<int> fired{0};
    std::jthread system([&monitor, &fired](const std::stop_token& stop) {
        while (!stop.stop_requested()) {
            monitor.fire(1);
            ++fired;
            std::this_thread::yield();
        }
    });
    ASSERT_TRUE(processUntil([&] { return arrivals.count() >= 3; }));
    monitor.stop();
    const int atStop = arrivals.count();
    // Arrivals after stop(): a fixed number past the stop (not an absolute count, which a slow
    // TSan run under load does not reach within the timeout).
    const int firedAtStop = fired.load();
    ASSERT_TRUE(processUntil([&] { return fired.load() > firedAtStop + 200; },
                             std::chrono::milliseconds(20000)));
    system.request_stop();
    system.join();
    settle();
    EXPECT_EQ(arrivals.count(), atStop);

    auto running = std::make_unique<FakeUsbHotplugMonitor>();
    ASSERT_TRUE(running->start());
    {
        std::jthread again([&running] { running->fire(10); });
    }
    running.reset(); // ~FakeUsbHotplugMonitor stops; the queued call is dropped with the object
    settle();
}

// The real OS part on every platform (Linux netlink, Windows cfgmgr32, macOS IOKit): it starts,
// or fails with io.read_failed (e.g. a sandbox), and stops; restartable.
TEST(UsbHotplugMonitor, ThePlatformMonitorStartsOrReportsWhyNot) {
    const auto monitor = hwio::diag::platformUsbHotplugMonitor();
    const hwio::Status started = monitor->start();
    if (started) {
        EXPECT_TRUE(monitor->isRunning());
        monitor->stop();
        EXPECT_FALSE(monitor->isRunning());
        EXPECT_TRUE(monitor->start());
        settle();
    } else {
        EXPECT_EQ(started.error().code, ErrorCode::IoReadFailed); // e.g. a sandbox
    }
}

#ifdef Q_OS_LINUX

// A socketpair stands in for the netlink socket: the test writes uevents into `peer`.
struct SocketPair {
    std::shared_ptr<hwio::diag::UniqueFd> monitorEnd = std::make_shared<hwio::diag::UniqueFd>();
    hwio::diag::UniqueFd peer;
};

// SOCK_SEQPACKET (datagrams that end): the monitor reads an end of stream once the peer closes.
SocketPair socketPair(int type = SOCK_DGRAM) {
    std::array<int, 2> fds{-1, -1};
    EXPECT_EQ(::socketpair(AF_UNIX, type | SOCK_NONBLOCK | SOCK_CLOEXEC, 0, fds.data()), 0);
    SocketPair pair;
    *pair.monitorEnd = hwio::diag::UniqueFd(fds[0]);
    pair.peer = hwio::diag::UniqueFd(fds[1]);
    return pair;
}

std::unique_ptr<IUsbHotplugMonitor> monitorOn(const SocketPair& pair) {
    return hwio::diag::netlinkUsbHotplugMonitor(
        [socket = pair.monitorEnd]() -> hwio::Result<hwio::diag::UniqueFd> {
            return std::move(*socket);
        });
}

void send(const hwio::diag::UniqueFd& peer, std::string_view message) {
    ASSERT_EQ(::send(peer.get(), message.data(), message.size(), 0),
              static_cast<ssize_t>(message.size()));
}

TEST(UsbHotplugNetlink, ASeggerArrivalIsReported) {
    const SocketPair pair = socketPair();
    const auto monitor = monitorOn(pair);
    const Arrivals arrivals(*monitor);
    ASSERT_TRUE(monitor->start());
    send(pair.peer, replaced(jlinkAdd, "PRODUCT=1366/", "PRODUCT=1d6b/"));
    send(pair.peer, replaced(jlinkAdd, "ACTION=add", "ACTION=remove"));
    settle();
    EXPECT_EQ(arrivals.count(), 0);
    send(pair.peer, jlinkAdd);
    EXPECT_TRUE(processUntil([&] { return arrivals.count() == 1; }));
}

TEST(UsbHotplugNetlink, ManyArrivalsCoalesce) {
    const SocketPair pair = socketPair();
    const auto monitor = monitorOn(pair);
    const Arrivals arrivals(*monitor);
    ASSERT_TRUE(monitor->start());
    for (int i = 0; i < 50; ++i) {
        send(pair.peer, jlinkAdd);
    }
    ASSERT_TRUE(processUntil([&] { return arrivals.count() >= 1; }));
    settle();
    EXPECT_EQ(arrivals.count(), 1);
}

TEST(UsbHotplugNetlink, ATruncatedDatagramIsIgnored) {
    const SocketPair pair = socketPair();
    const auto monitor = monitorOn(pair);
    const Arrivals arrivals(*monitor);
    ASSERT_TRUE(monitor->start());
    std::string large(jlinkAdd);
    large.append(hwio::diag::maxUeventBytes, 'x');
    send(pair.peer, large);
    settle();
    EXPECT_EQ(arrivals.count(), 0);
    send(pair.peer, jlinkAdd); // the next one is read normally
    EXPECT_TRUE(processUntil([&] { return arrivals.count() == 1; }));
}

TEST(UsbHotplugNetlink, StoppedMonitorClosesItsSocket) {
    const SocketPair pair = socketPair();
    const auto monitor = monitorOn(pair);
    const Arrivals arrivals(*monitor);
    ASSERT_TRUE(monitor->start());
    monitor->stop();
    // The monitor's end is closed: the peer cannot send any more.
    const std::string_view message = jlinkAdd;
    EXPECT_LT(::send(pair.peer.get(), message.data(), message.size(), MSG_NOSIGNAL), 0);
    settle();
    EXPECT_EQ(arrivals.count(), 0);
}

// Counts the debug messages of a stopped hot-plug socket while alive.
class StoppedSocketLog {
public:
    StoppedSocketLog() : m_previous(qInstallMessageHandler(&StoppedSocketLog::handle)) {
        stopped.store(0);
    }
    StoppedSocketLog(const StoppedSocketLog&) = delete;
    StoppedSocketLog& operator=(const StoppedSocketLog&) = delete;
    StoppedSocketLog(StoppedSocketLog&&) = delete;
    StoppedSocketLog& operator=(StoppedSocketLog&&) = delete;
    ~StoppedSocketLog() { qInstallMessageHandler(m_previous); }
    [[nodiscard]] static int count() { return stopped.load(); }

private:
    static void handle(QtMsgType /*type*/, const QMessageLogContext& /*context*/,
                       const QString& message) {
        if (message.contains(QStringLiteral("USB hot-plug socket stopped"))) {
            ++stopped;
        }
    }

    static inline std::atomic<int> stopped{0};
    QtMessageHandler m_previous = nullptr;
};

// The peer closed (an end of stream; a fatal error is handled alike): the notifier is disabled
// and the reason logged once instead of the event loop spinning on a readable socket.
TEST(UsbHotplugNetlink, AnEndedSocketStopsReadingInsteadOfSpinning) {
    if (!hwio::log::lcCore().isDebugEnabled()) {
        GTEST_SKIP() << "hwio.core debug messages are disabled (QT_LOGGING_RULES)";
    }
    const StoppedSocketLog log;
    SocketPair pair = socketPair(SOCK_SEQPACKET);
    const auto monitor = monitorOn(pair);
    const Arrivals arrivals(*monitor);
    ASSERT_TRUE(monitor->start());
    send(pair.peer, jlinkAdd);
    pair.peer.reset();
    ASSERT_TRUE(processUntil([&] { return StoppedSocketLog::count() >= 1; }));
    for (int i = 0; i < 20; ++i) {
        settle();
    }
    EXPECT_EQ(StoppedSocketLog::count(), 1); // no further activation
    EXPECT_EQ(arrivals.count(), 1);          // the message before the end was read
    monitor->stop();
}

TEST(UsbHotplugNetlink, ASocketThatCannotBeOpenedFailsTheStart) {
    const auto monitor =
        hwio::diag::netlinkUsbHotplugMonitor([]() -> hwio::Result<hwio::diag::UniqueFd> {
            return std::unexpected(hwio::makeError(ErrorCode::IoReadFailed, "socket: EPERM"));
        });
    const Arrivals arrivals(*monitor);
    const hwio::Status started = monitor->start();
    ASSERT_FALSE(started);
    EXPECT_EQ(started.error().code, ErrorCode::IoReadFailed);
    EXPECT_FALSE(monitor->isRunning());
    monitor->stop(); // nothing to stop
    settle();
    EXPECT_EQ(arrivals.count(), 0);
}

#endif

} // namespace
