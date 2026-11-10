// ReaderMonitor and ReaderWorker on the simulated PC/SC service (plan 0041 step 2; run under
// TSan by the linux-tsan preset).

#include "hwio/core/error.h"
#include "hwio/core/result.h"
#include "hwio/hw/pcsc/fake_pcsc_api.h"
#include "hwio/hw/pcsc/reader_monitor.h"
#include "hwio/hw/pcsc/reader_worker.h"
#include "hwio/hw/pcsc/tag_link.h"
#include "hwio/hw/pcsc/types.h"
#include "mock_pcsc_api.h"

#include <gtest/gtest.h>

#include <chrono>
#include <cstddef>
#include <expected>
#include <future>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <thread>
#include <vector>

namespace hwio::hw::pcsc {
namespace {

using namespace std::chrono_literals;
using test::bytesOf;

constexpr const char* readerName = "ACS ACR1552 1S CL Reader PICC 00 00";

// Answers every frame with 00 + the frame's command byte.
class EchoTag final : public IFakeTag {
public:
    std::optional<std::vector<std::byte>> transceive(std::span<const std::byte> frame) override {
        return std::vector<std::byte>{std::byte{0x00}, frame.size() > 1 ? frame[1] : std::byte{}};
    }
    void field(bool /*on*/) override {}
    [[nodiscard]] TagId uid() const override { return bytesOf("D5 DE 5F 92 67 25 02 E0"); }
};

std::shared_ptr<FakePcscApi> fakeWithReader() {
    auto fake = std::make_shared<FakePcscApi>();
    fake->addReader(readerName);
    return fake;
}

TEST(EnumerateReaders, ListsTagPresence) {
    auto fake = fakeWithReader();
    fake->addReader("Other Reader 01 00");
    fake->setTag(readerName, std::make_shared<EchoTag>());
    auto readers = enumerateReaders(*fake);
    ASSERT_TRUE(readers) << readers.error().detail;
    ASSERT_EQ(readers->size(), 2U);
    EXPECT_EQ((*readers)[0].name, readerName);
    EXPECT_TRUE((*readers)[0].tagPresent);
    EXPECT_FALSE((*readers)[0].atr.empty());
    EXPECT_FALSE((*readers)[1].tagPresent);
    EXPECT_EQ(fake->openContexts(), 0);
}

TEST(EnumerateReaders, NoServiceIsADependencyError) {
    auto fake = fakeWithReader();
    fake->setServiceError(ErrorCode::DependencyPcscNotFound);
    auto readers = enumerateReaders(*fake);
    ASSERT_FALSE(readers);
    EXPECT_EQ(readers.error().code, ErrorCode::DependencyPcscNotFound);
}

std::optional<MonitorEvent> waitFor(ReaderMonitor& monitor, bool tagPresent) {
    for (int i = 0; i < 50; ++i) {
        std::optional<MonitorEvent> event = monitor.wait(100ms);
        if (event && !event->readers.empty() && event->readers[0].tagPresent == tagPresent) {
            return event;
        }
    }
    return std::nullopt;
}

TEST(ReaderMonitor, PublishesReaderAndTagChanges) {
    auto fake = fakeWithReader();
    ReaderMonitor monitor(fake);
    monitor.start();
    ASSERT_TRUE(waitFor(monitor, false));
    fake->setTag(readerName, std::make_shared<EchoTag>());
    ASSERT_TRUE(waitFor(monitor, true));
    fake->setTag(readerName, nullptr);
    ASSERT_TRUE(waitFor(monitor, false));
    const auto before = std::chrono::steady_clock::now();
    monitor.stop();
    EXPECT_LT(std::chrono::steady_clock::now() - before, 2s);
    EXPECT_EQ(fake->openContexts(), 0);
}

TEST(ReaderMonitor, ReportsAMissingService) {
    auto fake = fakeWithReader();
    fake->setServiceError(ErrorCode::DependencyPcscNotFound);
    ReaderMonitor monitor(fake);
    monitor.start();
    const std::optional<MonitorEvent> event = monitor.wait(2s);
    ASSERT_TRUE(event.has_value());
    const MonitorEvent reported = event.value_or(MonitorEvent{});
    ASSERT_TRUE(reported.error.has_value());
    EXPECT_EQ(reported.error.value_or(Error{}).code, ErrorCode::DependencyPcscNotFound);
    monitor.stop();
}

Result<std::vector<std::byte>> runTransceive(ReaderWorker& worker, std::chrono::milliseconds wait) {
    std::promise<Result<std::vector<std::byte>>> promise;
    auto future = promise.get_future();
    const Status posted = worker.post([&promise, wait](ReaderWorker::Session& session) {
        auto link = session.acquire(wait);
        if (!link) {
            promise.set_value(std::unexpected(link.error()));
            return;
        }
        promise.set_value((*link)->transceive(bytesOf("02 AD 02 02"), 100ms));
    });
    if (!posted) {
        return std::unexpected(posted.error());
    }
    return future.get();
}

TEST(ReaderWorker, RunsJobsWithTheTagLink) {
    auto fake = fakeWithReader();
    fake->setTag(readerName, std::make_shared<EchoTag>());
    ReaderWorker worker(fake, readerName);
    auto response = runTransceive(worker, 1s);
    ASSERT_TRUE(response) << response.error().detail;
    EXPECT_EQ(*response, bytesOf("00 AD"));
    EXPECT_EQ(fake->openCards(), 1);
    worker.stop();
    EXPECT_EQ(fake->openCards(), 0);
    EXPECT_EQ(fake->openContexts(), 0);
}

TEST(ReaderWorker, NoTagWithinTheWaitIsReported) {
    auto fake = fakeWithReader();
    ReaderWorker worker(fake, readerName);
    auto response = runTransceive(worker, 200ms);
    ASSERT_FALSE(response);
    EXPECT_EQ(response.error().code, ErrorCode::NfcNoTag);
}

TEST(ReaderWorker, WaitsForATagPlacedLater) {
    auto fake = fakeWithReader();
    ReaderWorker worker(fake, readerName);
    std::jthread placer([fake] {
        std::this_thread::sleep_for(150ms);
        fake->setTag(readerName, std::make_shared<EchoTag>());
    });
    auto response = runTransceive(worker, 3s);
    ASSERT_TRUE(response) << response.error().detail;
}

TEST(ReaderWorker, ReacquiresAfterATagLoss) {
    auto fake = fakeWithReader();
    fake->setTag(readerName, std::make_shared<EchoTag>());
    fake->loseTagAfter(readerName, 0, 200ms);
    ReaderWorker worker(fake, readerName);
    std::promise<int> done;
    auto future = done.get_future();
    ASSERT_TRUE(worker.post([&done](ReaderWorker::Session& session) {
        auto link = session.acquire(1s);
        auto first = (*link)->transceive(bytesOf("02 AD 02 02"), 100ms);
        const int firstCode = first ? 0 : static_cast<int>(first.error().code);
        session.release(Disposition::Leave);
        auto again = session.acquire(3s);
        auto second = again ? (*again)->transceive(bytesOf("02 AD 02 02"), 100ms)
                            : Result<std::vector<std::byte>>(std::unexpected(again.error()));
        done.set_value(second && firstCode == static_cast<int>(ErrorCode::NfcTagLost) ? 1 : 0);
    }));
    EXPECT_EQ(future.get(), 1);
}

TEST(ReaderWorker, StopCancelsAWaitingJob) {
    auto fake = fakeWithReader();
    auto worker = std::make_unique<ReaderWorker>(fake, readerName);
    std::promise<ErrorCode> code;
    auto future = code.get_future();
    ASSERT_TRUE(worker->post([&code](ReaderWorker::Session& session) {
        auto link = session.acquire(30s);
        code.set_value(link ? ErrorCode::InternalUnexpected : link.error().code);
    }));
    std::this_thread::sleep_for(100ms);
    const auto before = std::chrono::steady_clock::now();
    worker->stop();
    EXPECT_LT(std::chrono::steady_clock::now() - before, 2s);
    EXPECT_EQ(future.get(), ErrorCode::Cancelled);
    EXPECT_FALSE(worker->post([](ReaderWorker::Session&) {}));
}

TEST(ReaderWorker, QueueIsBounded) {
    auto fake = fakeWithReader();
    ReaderWorker worker(fake, readerName);
    std::promise<void> release;
    std::shared_future<void> gate = release.get_future().share();
    ASSERT_TRUE(worker.post([gate](ReaderWorker::Session&) { gate.wait(); }));
    std::this_thread::sleep_for(50ms);
    int accepted = 0;
    Error lastError;
    for (std::size_t i = 0; i < ReaderWorker::queueCapacity + 2; ++i) {
        const Status posted = worker.post([](ReaderWorker::Session&) {});
        if (posted) {
            ++accepted;
        } else {
            lastError = posted.error();
        }
    }
    EXPECT_EQ(accepted, static_cast<int>(ReaderWorker::queueCapacity));
    EXPECT_EQ(lastError.code, ErrorCode::InternalQueueFull);
    release.set_value();
}

} // namespace
} // namespace hwio::hw::pcsc
