// Soak tests with the fake J-Link library (plan/features/0082 B1). Skipped unless
// HWIO_SOAK_MINUTES is set; see CMakeLists.txt.

#include "hwio/device/console_file_sink.h"
#include "hwio/device/console_line.h"
#include "hwio/device/console_log.h"
#include "hwio/device/console_session.h"
#include "hwio/device/device_session.h"
#include "hwio/device/profile.h"
#include "hwio/device/session_events.h"
#include "hwio/device/session_registry.h"
#include "hwio/hw/jlink/library_locator.h"
#include "process_usage.h"
#include "session_test_support.h"
#include "soak_fixture.h"

#include <QList>
#include <QObject>
#include <QtEnvironmentVariables>
#include <QtTypes>

#include <gtest/gtest.h>

#include <algorithm>
#include <charconv>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace hwio::soak {
namespace {

namespace fs = std::filesystem;
using device::Channel;
using device::ConnectionState;
using device::ConsoleLine;
using device::DeviceSession;
using device::test::spin;
using device::test::waitFor;
using namespace std::chrono_literals;

// The history of one channel (100 000 lines) is full after 40 s. The fake keeps 1 MiB of unread
// output, about 10 s of this stream, before it loses some like a real target; the buffer is large
// enough to read it all with one poll in 10 ms.
constexpr const char* streamScenario = R"({
  "probes": [{"serialNumber": 801000001, "product": "Test Probe", "rtt": {
    "up": [{"name": "Terminal", "size": 1024}, {"name": "Logger", "size": 65536}],
    "stream": [{"buffer": 1, "linesPerSecond": 2500,
                "text": "[00:00:01.000,000] <inf> soak: line"}]}}]})";
constexpr const char* quietScenario = R"({
  "probes": [{"serialNumber": 801000001, "product": "Test Probe", "rtt": {"output": [
    {"atMs": 0, "buffer": 0, "text": "booted\n"}]}}]})";

// Follows the numbers at the end of the generated lines.
class StreamCheck {
public:
    void add(const ConsoleLine& line) {
        if (line.channel != Channel::Log) {
            return;
        }
        const std::string_view text = line.text;
        const std::string_view digits = text.substr(text.rfind(' ') + 1);
        std::uint64_t number = 0;
        const auto parsed =
            std::from_chars(std::to_address(digits.begin()), std::to_address(digits.end()), number);
        if (parsed.ec != std::errc() || parsed.ptr != std::to_address(digits.end()) ||
            (m_received > 0 && number < m_next)) {
            ++m_wrong;
            m_firstWrong = m_wrong == 1 ? line.text : m_firstWrong; // for the message
            return;
        }
        if (m_received > 0) {
            m_missing += number - m_next;
        }
        m_next = number + 1;
        ++m_received;
    }

    [[nodiscard]] std::uint64_t received() const { return m_received; }
    [[nodiscard]] std::uint64_t missing() const { return m_missing; } // holes in the numbers
    [[nodiscard]] std::uint64_t wrong() const { return m_wrong; }     // garbled, repeated
    [[nodiscard]] const std::string& firstWrong() const { return m_firstWrong; }

private:
    std::uint64_t m_received = 0;
    std::uint64_t m_missing = 0;
    std::uint64_t m_wrong = 0;
    std::uint64_t m_next = 0;
    std::string m_firstWrong;
};

std::size_t median(std::vector<std::size_t> values) {
    const auto middle = values.begin() + static_cast<std::ptrdiff_t>(values.size() / 2);
    std::ranges::nth_element(values, middle);
    return *middle;
}

std::uintmax_t directoryBytes(const fs::path& directory) {
    std::uintmax_t total = 0;
    for (const fs::directory_entry& entry : fs::directory_iterator(directory)) {
        total += entry.file_size();
    }
    return total;
}

void useScenario(const fs::path& directory, const char* json) {
    const fs::path file = directory / "scenario.json";
    std::ofstream(file) << json;
    qputenv("HWIO_FAKE_JLINK_SCENARIO", file.string().c_str());
}

jlink::LibraryLocation location() { return {.path = fs::path(HWIO_FAKE_JLINK_LIBRARY)}; }

// `consoleFile`: nullopt = the default one, with rotation and pruning.
device::SessionOptions options(std::optional<fs::path> consoleFile) {
    device::SessionOptions options;
    options.profile = device::ProfileRegistry::find("chester");
    options.targetId = "app";
    options.probeSn = 801000001;
    options.latencyMs = 10;
    options.consoleFile = std::move(consoleFile);
    return options;
}

// A device that prints all the time: every line arrives or is reported as dropped, the history and
// the console files stay within their documented bounds, memory does not grow.
TEST_F(Soak, ConsoleStream) {
    constexpr std::size_t samplesPerReading = 15; // one sample per second
    useScenario(root(), streamScenario);
    device::SessionRegistry registry(registryOptions());
    auto session = DeviceSession::open(registry, location(), options(std::nullopt));
    ASSERT_TRUE(session) << session.error().message;

    StreamCheck stream;
    std::uint64_t dropped = 0;
    QObject context;
    QObject::connect(session->get(), &DeviceSession::linesReceived, &context,
                     [&stream](const QList<ConsoleLine>& lines) {
                         std::ranges::for_each(
                             lines, [&stream](const ConsoleLine& line) { stream.add(line); });
                     });
    QObject::connect(session->get(), &DeviceSession::linesDropped, &context,
                     [&dropped](quint64 count) { dropped += count; });
    ASSERT_TRUE(device::waitUntilConnected(**session, 20s));

    const device::ConsoleLog& log = (*session)->log();
    constexpr std::size_t bound = device::ConsoleLog::defaultCapacityPerChannel;
    ASSERT_EQ(log.capacityPerChannel(), bound);

    const auto warmUp = std::min<std::chrono::seconds>(5min, duration() / 2);
    std::vector<std::size_t> resident; // KiB, after the warm-up
    std::uint64_t receivedBefore = 0;
    int silentSeconds = 0;
    const auto start = Clock::now();
    while (Clock::now() < start + duration()) {
        spin(1s);
        ASSERT_LE(log.size(Channel::Log), bound);
        silentSeconds = stream.received() == receivedBefore ? silentSeconds + 1 : 0;
        receivedBefore = stream.received();
        ASSERT_EQ(stream.wrong(), 0U)
            << "after " << stream.received() << " lines: " << stream.firstWrong();
        ASSERT_LT(silentSeconds, 30) << "the console stalled after " << receivedBefore << " lines";
        if (Clock::now() >= start + warmUp) {
            // Otherwise the memory check would see the history fill up.
            ASSERT_EQ(log.size(Channel::Log), bound) << "the history is not full after the warm-up";
            resident.push_back(currentUsage().residentKib);
        }
    }

    ASSERT_GE(resident.size(), 2 * samplesPerReading);
    const std::size_t before = median({resident.begin(), resident.begin() + samplesPerReading});
    const std::size_t after = median({resident.end() - samplesPerReading, resident.end()});
    const std::uintmax_t files = directoryBytes(root() / "console");
    std::cout << "lines: " << stream.received() << ", missing: " << stream.missing()
              << ", reported as dropped: " << dropped << ", resident KiB: " << before << " -> "
              << after << ", console files: " << files / 1024 << " KiB\n";
    EXPECT_EQ(stream.missing(), dropped) << "lines were lost without being reported";
    EXPECT_EQ(log.total(Channel::Log), stream.received());
    EXPECT_LT(after * 10, before * 11) << "resident memory grew by 10 % or more";
    EXPECT_LE(files, device::ConsoleFileSink::maxDefaultTotalBytes +
                         device::ConsoleFileSink::maxDefaultFileBytes);
}

TEST_F(Soak, ReconnectLoop) {
    useScenario(root(), quietScenario);
    device::SessionRegistry registry(registryOptions());
    repeatWithoutLeaks([&registry] {
        auto session = DeviceSession::open(registry, location(), options(fs::path()));
        ASSERT_TRUE(session) << session.error().message;
        ASSERT_TRUE(device::waitUntilConnected(**session, 20s));
        ASSERT_TRUE((*session)->suspend());
        ASSERT_TRUE(waitFor(
            [&session] { return (*session)->connection().state == ConnectionState::Stopped; }));
        (*session)->close();
    });
}

} // namespace
} // namespace hwio::soak
