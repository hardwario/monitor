#pragma once

// StickerSession - the QObject facade of one STICKER on one NFC reader (plan 0041, ADR-0345,
// ADR-0053 non-blocking open). It owns the reader's worker thread (hw::pcsc::ReaderWorker,
// ADR-0341) and, on that thread, the sticker::MailboxSession and sticker::StickerClient; all
// STICKER logic is in libs/sticker. It is not a ConsoleSession (no text console). One session per
// reader (the card is opened exclusively); NFC sessions count toward SessionRegistry::maxSessions.
//
// Operations run in order on the worker: run() returns a future with the result (CLI, MCP) and
// operationFinished is emitted (queued) for the GUI. Owner thread only (the thread that created
// it), except run(), which may be called from any thread.
//
// Signals (stateChanged, basicInfoChanged, operationFinished) are produced on the worker as plain
// values in a BoundedQueue (eventQueueCapacity, the oldest state / basic-info event dropped first
// and counted) and emitted on the owner thread by drainEvents(), which the worker wakes with one
// coalesced queued call by name (ADR-0031, like DeviceSession). No Qt value built on the worker
// crosses threads inside a queued functor: Qt's hand-over is uninstrumented, so ThreadSanitizer
// would report it (plan 0041, verification 2026-12-02).

#include "hwio/core/bounded_queue.h"
#include "hwio/core/error.h"
#include "hwio/core/result.h"
#include "hwio/device/profile.h"
#include "hwio/device/session_key.h"
#include "hwio/hw/pcsc/pcsc_api.h"
#include "hwio/hw/pcsc/reader_worker.h"
#include "hwio/sticker/clock.h"
#include "hwio/sticker/key_provider.h"
#include "hwio/sticker/mailbox_session.h"
#include "hwio/sticker/proto/messages.h"
#include "hwio/sticker/sticker_client.h"

#include <QObject>
#include <QString>

#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <future>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <variant>

namespace hwio::device {

class SessionRegistry;

// The session timings of `profile` (MailboxSession).
[[nodiscard]] sticker::SessionTimings nfcSessionTimings(const NfcProfile& profile);

// Plan 0068 A1: what StickerSession::applyKeys() handed to the client.
struct AppliedStickerKeys {
    std::string name;       // from the key provider ("" = none)
    bool secretKey = false; // a secret key was found (the owner channel can be used)
    bool vendorKey = false;
    // With a secret key: the key the STICKER accepted (the previous one while a key change is not
    // confirmed, ADR-0344).
    std::optional<sticker::OwnerKeyChoice> choice;
};

class StickerSession : public QObject {
    Q_OBJECT

public:
    // Bound of the worker -> owner event queue (a few events per operation; reached only when the
    // owner thread runs no event loop for a long time, e.g. a CLI blocking on futures).
    static constexpr std::size_t eventQueueCapacity = 256;

    struct Options {
        std::shared_ptr<hw::pcsc::IPcscApi> api;
        std::string reader;
        const DeviceProfile* profile = nullptr; // default: ProfileRegistry::nfcProfile()
        std::chrono::milliseconds tagWait{25000};
        std::optional<std::uint32_t> expectedSerial; // refuse another STICKER (CLI --serial)
        // Called on the session's worker thread on every state change, before stateChanged is
        // queued (the CLI prints "Lift the STICKER and place it back." on AwaitingReplace while it
        // blocks on a result; ADR-0412). Must be thread-safe towards the caller and not throw.
        std::function<void(sticker::SessionState)> onStateChanged;
    };

    // Errors: usage.invalid_argument (no NFC profile, no api), internal.session_limit,
    // nfc.reader_in_use (the reader is used by another session of this process).
    [[nodiscard]] static Result<std::unique_ptr<StickerSession>> create(SessionRegistry& registry,
                                                                        Options options);
    ~StickerSession() override;
    StickerSession(const StickerSession&) = delete;
    StickerSession& operator=(const StickerSession&) = delete;
    StickerSession(StickerSession&&) = delete;
    StickerSession& operator=(StickerSession&&) = delete;

    [[nodiscard]] NfcKey key() const;
    [[nodiscard]] const DeviceProfile& profile() const noexcept { return *m_options.profile; }
    [[nodiscard]] sticker::SessionState state() const noexcept { return m_state.load(); }
    [[nodiscard]] std::optional<sticker::proto::BasicInfo> basicInfo() const;

    // Non-blocking: waits for a tag (tagWait) and bootstraps on the worker. The future (and
    // operationFinished("open", ...)) gets the basic info. Errors: those of MailboxSession::open,
    // nfc.tag_lost (expectedSerial set and another STICKER is on the reader).
    std::future<Result<sticker::proto::BasicInfo>> open();

    // Runs `operation` with the client on the worker (after open()). Error of the future:
    // internal.queue_full, cancelled (closed), nfc.tag_lost (not open).
    template <class T>
    std::future<Result<T>> run(std::string name,
                               std::function<Result<T>(sticker::StickerClient&)> operation) {
        auto promise = std::make_shared<std::promise<Result<T>>>();
        std::future<Result<T>> future = promise->get_future();
        const Status posted = post(
            std::move(name), [promise, op = std::move(operation)](sticker::StickerClient* client) {
                if (client == nullptr) {
                    promise->set_value(std::unexpected(notOpenError()));
                    return Status{};
                }
                Result<T> result = op(*client);
                Status status = result ? Status{} : Status(std::unexpected(result.error()));
                promise->set_value(std::move(result));
                return status;
            });
        if (!posted) {
            promise->set_value(std::unexpected(posted.error()));
        }
        return future;
    }

    // Plan 0068 A1: looks the opened STICKER up in `keys` on the calling thread (the owner of the
    // provider, which is not thread-safe) and hands clones of its secret, previous and vendor key
    // to the client on the worker; with a secret key the owner key is selected
    // (StickerClient::selectOwnerKey). Without a secret key nothing is sent. Errors of the
    // future: nfc.tag_lost (not open), sticker.rejected (neither key accepted), those of run().
    std::future<Result<AppliedStickerKeys>> applyKeys(sticker::IKeyProvider& keys);

    // Finishes the mailbox session (MB_EN cleared), releases the reader and stops the worker.
    // Idempotent; the destructor calls it. Blocks: waits up to 5 s for a running operation, then
    // cancels it and joins the worker (CLI, MCP, destructor).
    void close();
    // Non-blocking cancel (plan 0041 note 2026-12-01; the GUI thread never blocks on hardware):
    // asks the worker to end and returns at once. The running operation is cancelled (its future
    // gets `cancelled`), jobs not yet started are dropped (broken promise), no new ones are taken.
    // The worker then clears MB_EN (ReaderWorker onExit) and reports completion with state Ended
    // (stateChanged, queued). The session stays registered until close() / the destructor, which
    // then only joins the ended worker. Idempotent; nothing after close().
    void cancel();

signals:
    void stateChanged(int state); // sticker::SessionState
    void basicInfoChanged();
    void operationFinished(const QString& name, bool ok, const QString& errorId);

private:
    struct Passkey {
        explicit Passkey() = default;
    };

public:
    StickerSession(Passkey key, SessionRegistry& registry, Options options);

private:
    // Worker -> owner events (plain values; the QStrings are built by drainEvents()).
    struct StateEvent {
        sticker::SessionState state;
    };
    struct BasicInfoEvent {};
    struct FinishedEvent {
        std::string name;
        std::optional<ErrorCode> error; // empty: ok
    };
    using Event = std::variant<StateEvent, BasicInfoEvent, FinishedEvent>;

    // Owner thread: invoked (queued, by name) by wakeUp(); emits the queued events in order.
    Q_INVOKABLE void drainEvents();
    // Worker thread: queues `event` and wakes the owner thread.
    void pushEvent(Event event);
    // Worker thread. Queues drainEvents() by name, so the queued call object is created and
    // consumed inside Qt (its own locking), not in a functor of ours that ThreadSanitizer would
    // see crossing threads without the uninstrumented Qt mutex.
    void wakeUp();

    using Job = std::function<Status(sticker::StickerClient* client)>;
    [[nodiscard]] Status post(std::string name, Job job);
    [[nodiscard]] static Error notOpenError();
    void publishState(sticker::SessionState state);

    SessionRegistry* m_registry; // non-owning; outlives the session
    Options m_options;
    // Declared before m_worker: the worker pushes into it until it is joined.
    BoundedQueue<Event> m_events{eventQueueCapacity, [](const Event& event) {
                                     return !std::holds_alternative<FinishedEvent>(event);
                                 }};
    std::atomic<bool> m_wakePending{false}; // a drainEvents() call is queued
    std::uint64_t m_reportedDrops = 0;      // owner thread
    std::unique_ptr<hw::pcsc::ReaderWorker> m_worker;

    // Worker-thread state (created and destroyed by jobs on the worker).
    std::unique_ptr<sticker::SystemClock> m_clock;
    std::unique_ptr<sticker::MailboxSession> m_mailbox;
    std::unique_ptr<sticker::StickerClient> m_client;

    std::atomic<sticker::SessionState> m_state{sticker::SessionState::Idle};
    mutable std::mutex m_basicMutex;
    std::optional<sticker::proto::BasicInfo> m_basic; // guarded by m_basicMutex
    bool m_closed = false;                            // owner thread
    std::atomic<bool> m_cancelled{false};             // cancel(): read on the worker (onExit)
};

} // namespace hwio::device
