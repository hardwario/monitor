// ReaderMonitor and ReaderWorker on the simulated PC/SC service (plan 0041 step 2; run under
// TSan by the linux-tsan preset).

#include "hwio/core/error.h"
#include "hwio/core/result.h"
#include "hwio/hw/pcsc/fake_pcsc_api.h"
#include "hwio/hw/pcsc/iso15693_link.h"
#include "hwio/hw/pcsc/reader_monitor.h"
#include "hwio/hw/pcsc/reader_worker.h"
#include "hwio/hw/pcsc/tag_link.h"
#include "hwio/hw/pcsc/types.h"
#include "mock_pcsc_api.h"

#include <gtest/gtest.h>

#include <atomic>
#include <chrono>
#include <cstddef>
#include <expected>
#include <future>
#include <memory>
#include <optional>
#include <span>
#include <stop_token>
#include <string>
#include <thread>
#include <utility>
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

// The owner's last words to the tag run on the worker with the link still held, also when stop()
// dropped the jobs not yet started (plan 0041 addition 2026-11-24: MB_EN cleared on cancel).
TEST(ReaderWorker, OnExitRunsWithTheLinkHeld) {
    auto fake = fakeWithReader();
    fake->setTag(readerName, std::make_shared<EchoTag>());
    std::atomic<bool> sent{false};
    ReaderWorker::Options options;
    options.onExit = [&sent](ReaderWorker::Session& session) {
        auto link = session.acquire(0ms);
        if (link) {
            const std::vector<std::byte> frame = bytesOf("02 AE 02 0D 00");
            sent = static_cast<bool>((*link)->transceive(frame, 200ms));
        }
    };
    {
        ReaderWorker worker(fake, readerName, std::move(options));
        std::promise<bool> acquired;
        ASSERT_TRUE(worker.post([&acquired](ReaderWorker::Session& session) {
            acquired.set_value(session.acquire(1s).has_value());
        }));
        EXPECT_TRUE(acquired.get_future().get());
        worker.stop();
    }
    EXPECT_TRUE(sent);
    EXPECT_EQ(fake->openCards(), 0);
}

// ---- field recovery per reader (plan 0041 addition 2026-11-24, ADR-0412) ---------------------

constexpr const char* acr1581Name =
    "ACS ACR1581 1S Dual Reader [ACR1581 1S Dual Reader PICC] 00 00";

// A reader that dies on RF off/on like the ACR1581 of 2026-11-23, with a simulated user who lifts
// the STICKER whenever the card is released and places it back after `absent`.
std::shared_ptr<FakePcscApi> fakeAcr1581(std::chrono::milliseconds absent) {
    auto fake = std::make_shared<FakePcscApi>();
    fake->addReader(acr1581Name);
    fake->setTag(acr1581Name, std::make_shared<EchoTag>());
    fake->setRfKillsReader(acr1581Name, true);
    fake->setUserReplaces(acr1581Name, absent);
    return fake;
}

TEST(FieldRecovery, Acr1581WaitsForTheUserAndNeverSendsRfOffOn) {
    auto fake = fakeAcr1581(150ms);
    auto context = fake->establish();
    ASSERT_TRUE(context);
    Iso15693Link link(*fake, *context, acr1581Name);
    ASSERT_EQ(link.fieldRecovery(), FieldRecovery::AskUser);
    ASSERT_TRUE(link.open());
    for (int i = 0; i < 3; ++i) {
        const auto cycled = link.cycleField(300ms, 5s);
        ASSERT_TRUE(cycled) << cycled.error().detail;
        ASSERT_TRUE(link.isOpen());
        const std::vector<std::byte> frame = bytesOf("02 AD 02 0D");
        EXPECT_TRUE(link.transceive(frame, 200ms));
    }
    EXPECT_EQ(fake->rfObjectCount(), 0);
    EXPECT_EQ(fake->userLifts(), 3);
}

TEST(FieldRecovery, NotLiftedIsATimeoutNotAnRfCycle) {
    auto fake = fakeAcr1581(0ms); // nobody lifts the STICKER
    auto context = fake->establish();
    ASSERT_TRUE(context);
    Iso15693Link link(*fake, *context, acr1581Name);
    ASSERT_TRUE(link.open());
    const auto cycled = link.cycleField(300ms, 600ms);
    ASSERT_FALSE(cycled);
    EXPECT_EQ(cycled.error().code, ErrorCode::Timeout);
    EXPECT_EQ(fake->rfObjectCount(), 0);
}

TEST(FieldRecovery, LiftedButNotBackIsTagLost) {
    auto fake = fakeAcr1581(10s); // lifted, not placed back in time
    auto context = fake->establish();
    ASSERT_TRUE(context);
    Iso15693Link link(*fake, *context, acr1581Name);
    ASSERT_TRUE(link.open());
    const auto cycled = link.cycleField(300ms, 600ms);
    ASSERT_FALSE(cycled);
    EXPECT_EQ(cycled.error().code, ErrorCode::NfcTagLost);
    EXPECT_FALSE(link.isOpen());
}

TEST(FieldRecovery, StopEndsTheWaitForTheUser) {
    auto fake = fakeAcr1581(0ms);
    std::stop_source stop;
    auto context = fake->establish();
    ASSERT_TRUE(context);
    Iso15693Link link(*fake, *context, acr1581Name, {}, stop.get_token());
    ASSERT_TRUE(link.open());
    std::jthread stopper([&stop] {
        std::this_thread::sleep_for(100ms);
        stop.request_stop();
    });
    const auto before = std::chrono::steady_clock::now();
    const auto cycled = link.cycleField(300ms, 30s);
    ASSERT_FALSE(cycled);
    EXPECT_EQ(cycled.error().code, ErrorCode::Cancelled);
    EXPECT_LT(std::chrono::steady_clock::now() - before, 2s);
}

// The fake's model of the defect: RF off/on kills the reader until it is re-plugged.
TEST(FieldRecovery, FakeReaderKilledByRfOffOnNeedsAReplug) {
    auto fake = std::make_shared<FakePcscApi>();
    const char* const name = "ACS ACR1552 1S CL Reader PICC 00 00"; // RF off/on by its quirks
    fake->addReader(name);
    fake->setTag(name, std::make_shared<EchoTag>());
    fake->setRfKillsReader(name, true);
    auto context = fake->establish();
    ASSERT_TRUE(context);
    Iso15693Link link(*fake, *context, name, [](std::chrono::milliseconds) {});
    ASSERT_TRUE(link.open());
    EXPECT_FALSE(
        link.cycleField(300ms, 0ms)); // RF off kills it; the unpower fallback finds no card
    EXPECT_EQ(fake->rfObjectCount(), 1);
    EXPECT_FALSE(link.open());
    fake->replug(name);
    EXPECT_TRUE(link.open());
}

} // namespace
} // namespace hwio::hw::pcsc
