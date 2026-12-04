#include "hwio/device/sticker_session.h"

#include "hwio/core/error.h"
#include "hwio/core/log.h"
#include "hwio/core/result.h"
#include "hwio/device/profile.h"
#include "hwio/device/session_key.h"
#include "hwio/device/session_registry.h"
#include "hwio/hw/pcsc/reader_worker.h"
#include "hwio/sticker/clock.h"
#include "hwio/sticker/key_provider.h"
#include "hwio/sticker/mailbox_session.h"
#include "hwio/sticker/proto/messages.h"
#include "hwio/sticker/sticker_client.h"

#include <QLoggingCategory>
#include <QMetaObject>
#include <QPointer>
#include <QString>
#include <QtCore/qnamespace.h>
#include <QtLogging>

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <format>
#include <future>
#include <memory>
#include <mutex>
#include <optional>
#include <qtmetamacros.h>
#include <qtypes.h>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace hwio::device {

sticker::SessionTimings nfcSessionTimings(const NfcProfile& profile) {
    sticker::SessionTimings timings;
    timings.replyTimeout = profile.replyTimeout;
    timings.sampleTimeout = profile.sampleTimeout;
    timings.historyTimeout = profile.historyTimeout;
    // Cycle the field 10 s before the firmware releases the tag (plan 0041: 110 s of 120 s).
    timings.proactiveCycleAfter = profile.sessionMax - std::chrono::milliseconds(10000);
    timings.rebootWait = profile.rebootWait;
    timings.fieldCycleOff = profile.fieldCycleOff;
    timings.configVersions.assign(profile.configVersions.begin(), profile.configVersions.end());
    return timings;
}

Result<std::unique_ptr<StickerSession>> StickerSession::create(SessionRegistry& registry,
                                                               Options options) {
    if (options.profile == nullptr) {
        options.profile = ProfileRegistry::nfcProfile();
    }
    if (options.profile == nullptr || !options.profile->nfc || !options.api) {
        return std::unexpected(makeError(ErrorCode::UsageInvalidArgument, "no NFC device profile"));
    }
    if (auto available = registry.checkAvailable(
            std::optional<SessionKey>(NfcKey{.reader = options.reader, .serial = 0}));
        !available) {
        return std::unexpected(std::move(available).error());
    }
    return std::make_unique<StickerSession>(Passkey{}, registry, std::move(options));
}

StickerSession::StickerSession(Passkey /*key*/, SessionRegistry& registry, Options options)
    : m_registry(&registry), m_options(std::move(options)) {
    // The last job on the worker, also when stop() dropped the close job (a cancelled restart
    // wait): MB_EN cleared while the link is still held (plan 0041 addition 2026-11-24), and the
    // mailbox forgets the link before the worker destroys it.
    hw::pcsc::ReaderWorker::Options workerOptions;
    workerOptions.onExit = [this](hw::pcsc::ReaderWorker::Session& /*session*/) {
        if (m_mailbox) {
            m_mailbox->setStateChangedHandler({});
            m_mailbox->finish();
        }
        if (m_cancelled.load()) {
            publishState(sticker::SessionState::Ended); // cancel() has completed
        }
    };
    m_worker = std::make_unique<hw::pcsc::ReaderWorker>(m_options.api, m_options.reader,
                                                        std::move(workerOptions));
    m_registry->addSticker(this);
}

StickerSession::~StickerSession() { close(); }

NfcKey StickerSession::key() const {
    const std::scoped_lock lock(m_basicMutex);
    return NfcKey{.reader = m_options.reader, .serial = m_basic ? m_basic->serialNumber : 0U};
}

std::optional<sticker::proto::BasicInfo> StickerSession::basicInfo() const {
    const std::scoped_lock lock(m_basicMutex);
    return m_basic;
}

Error StickerSession::notOpenError() {
    return makeError(ErrorCode::NfcTagLost, "the STICKER session is not open");
}

void StickerSession::publishState(sticker::SessionState state) {
    m_state.store(state);
    if (m_options.onStateChanged) {
        m_options.onStateChanged(state);
    }
    pushEvent(StateEvent{.state = state});
}

void StickerSession::pushEvent(Event event) {
    // DropOldestMatching fails only on a closed queue (never closed: it ends with the session).
    if (m_events.push(std::move(event))) {
        wakeUp();
    }
}

void StickerSession::wakeUp() {
    // One coalesced queued call (ADR-0031).
    if (!m_wakePending.exchange(true)) {
        QMetaObject::invokeMethod(this, "drainEvents", Qt::QueuedConnection);
    }
}

void StickerSession::drainEvents() {
    m_wakePending.store(false);
    const std::uint64_t dropped = m_events.droppedCount();
    if (dropped != m_reportedDrops) {
        qCWarning(log::lcSticker) << "STICKER session events dropped (queue full):"
                                  << dropped - m_reportedDrops;
        m_reportedDrops = dropped;
    }
    // A slot may destroy the session (a tab closing): stop at once then.
    const QPointer<StickerSession> self(this);
    // Bounded per call; anything left is drained by the next (rescheduled) call.
    for (std::size_t i = 0; i < eventQueueCapacity; ++i) {
        std::optional<Event> event = m_events.pop({}, std::chrono::milliseconds(0));
        if (!event) {
            return;
        }
        if (auto* state = std::get_if<StateEvent>(&*event)) {
            emit stateChanged(static_cast<int>(state->state));
        } else if (std::holds_alternative<BasicInfoEvent>(*event)) {
            emit basicInfoChanged();
        } else if (auto* finished = std::get_if<FinishedEvent>(&*event)) {
            const std::string_view errorId =
                finished->error ? idOf(*finished->error) : std::string_view();
            emit operationFinished(
                QString::fromStdString(finished->name), !finished->error,
                QString::fromUtf8(errorId.data(), static_cast<qsizetype>(errorId.size())));
        }
        if (self.isNull()) {
            return;
        }
    }
    wakeUp();
}

Status StickerSession::post(std::string name, Job job) {
    if (m_closed || m_cancelled.load()) {
        return std::unexpected(makeError(ErrorCode::Cancelled, "the STICKER session is closed"));
    }
    return m_worker->post([this, name = std::move(name),
                           job = std::move(job)](hw::pcsc::ReaderWorker::Session& /*session*/) {
        const Status status = job(m_client.get());
        pushEvent(FinishedEvent{.name = name,
                                .error = status ? std::nullopt
                                                : std::optional<ErrorCode>(status.error().code)});
    });
}

std::future<Result<sticker::proto::BasicInfo>> StickerSession::open() {
    auto promise = std::make_shared<std::promise<Result<sticker::proto::BasicInfo>>>();
    auto future = promise->get_future();
    if (m_closed || m_cancelled.load()) {
        promise->set_value(std::unexpected(makeError(ErrorCode::Cancelled, "closed")));
        return future;
    }
    const Status posted = m_worker->post([this, promise](hw::pcsc::ReaderWorker::Session& session) {
        if (!m_mailbox) {
            m_clock = std::make_unique<sticker::SystemClock>(session.stopToken());
            m_mailbox = std::make_unique<sticker::MailboxSession>(
                session, *m_clock, nfcSessionTimings(*m_options.profile->nfc));
            m_mailbox->setStateChangedHandler(
                [this](sticker::SessionState state) { publishState(state); });
            m_client = std::make_unique<sticker::StickerClient>(*m_mailbox);
        }
        auto basic = m_mailbox->open(m_options.tagWait);
        if (basic && m_options.expectedSerial && basic->serialNumber != *m_options.expectedSerial) {
            m_mailbox->finish();
            basic = std::unexpected(
                makeError(ErrorCode::NfcTagLost,
                          std::format("STICKER {} is on the reader, not {}", basic->serialNumber,
                                      *m_options.expectedSerial)));
        }
        if (basic) {
            {
                const std::scoped_lock lock(m_basicMutex);
                m_basic = *basic;
            }
            pushEvent(BasicInfoEvent{});
        }
        const std::optional<ErrorCode> error =
            basic ? std::nullopt : std::optional<ErrorCode>(basic.error().code);
        promise->set_value(std::move(basic));
        pushEvent(FinishedEvent{.name = "open", .error = error});
    });
    if (!posted) {
        promise->set_value(std::unexpected(posted.error()));
    }
    return future;
}

std::future<Result<AppliedStickerKeys>> StickerSession::applyKeys(sticker::IKeyProvider& keys) {
    const std::optional<sticker::proto::BasicInfo> basic = basicInfo();
    if (!basic) {
        std::promise<Result<AppliedStickerKeys>> promise;
        promise.set_value(std::unexpected(notOpenError()));
        return promise.get_future();
    }
    // The lookup stays on this thread; the worker gets clones (shared: std::function copies).
    auto device =
        std::make_shared<const std::optional<sticker::DeviceKeys>>(keys.find(basic->serialNumber));
    return run<AppliedStickerKeys>(
        "keys", [device](sticker::StickerClient& client) -> Result<AppliedStickerKeys> {
            AppliedStickerKeys applied;
            if (!*device) {
                return applied;
            }
            const sticker::DeviceKeys& found = **device;
            applied.name = found.name;
            applied.vendorKey = found.vendorKey.has_value();
            if (found.vendorKey) {
                client.setVendorKey(found.vendorKey->clone());
            }
            if (!found.secretKey) {
                return applied;
            }
            applied.secretKey = true;
            client.setOwnerKey(found.secretKey->clone());
            if (found.previousSecretKey) {
                client.setPreviousOwnerKey(found.previousSecretKey->clone());
            }
            auto choice = client.selectOwnerKey();
            if (!choice) {
                return std::unexpected(std::move(choice).error());
            }
            applied.choice = *choice;
            return applied;
        });
}

void StickerSession::close() {
    if (m_closed) {
        return;
    }
    m_closed = true;
    if (m_cancelled.load()) {
        // cancel() stopped the worker already (onExit finished the mailbox): only the join.
        m_worker->stop();
        m_client.reset();
        m_mailbox.reset();
        m_clock.reset();
        m_state.store(sticker::SessionState::Ended);
        m_registry->removeSticker(this);
        return;
    }
    // Finish on the worker (MB_EN cleared, the tag released), then stop and join it.
    std::promise<void> finished;
    std::future<void> done = finished.get_future();
    const Status posted = m_worker->post([this, &finished](hw::pcsc::ReaderWorker::Session&) {
        if (m_mailbox) {
            m_mailbox->setStateChangedHandler({});
            m_mailbox->finish();
        }
        m_client.reset();
        m_mailbox.reset();
        m_clock.reset();
        finished.set_value();
    });
    // A long operation (a restart wait) is cancelled by stop() below after this grace time.
    if (posted && done.wait_for(std::chrono::seconds(5)) != std::future_status::ready) {
        qCWarning(log::lcSticker) << "STICKER operation still running at close; cancelling it";
    }
    m_worker->stop();
    // A job that never ran (queue full) leaves the objects to be destroyed here, after the join.
    m_client.reset();
    m_mailbox.reset();
    m_clock.reset();
    m_state.store(sticker::SessionState::Ended);
    m_registry->removeSticker(this);
}

void StickerSession::cancel() {
    if (m_closed || m_cancelled.exchange(true)) {
        return;
    }
    qCInfo(log::lcSticker) << "STICKER session cancelled";
    m_worker->requestStop(); // returns at once; onExit clears MB_EN and publishes Ended
}

} // namespace hwio::device
