#pragma once

// ReaderWorker - the one owner thread of a reader with an open session (plan 0041, ADR-0341).
// It owns the PC/SC context and the card connection (Iso15693Link); every PC/SC call for that
// reader runs on it. Jobs are posted through a bounded queue (queueCapacity; full ->
// internal.queue_full) and run in order with a Session, which hands out the tag link
// (ITagLinkProvider): acquire() waits for a tag (SCardGetStatusChange, cancelled by stop()),
// connects exclusively and starts the transparent session.
//
// Tag loss: after a link error the job releases the link and acquires it again; acquire() waits
// up to the given time for the tag to be detected again (plan 0041: ≤ 3 s before nfc.tag_lost).
//
// stop(): request stop, close the queue (jobs not yet started are dropped: their callers see the
// queue closed through their own promises), SCardCancel, join with the ADR-0130 warning.
// requestStop() (plan 0041 note 2026-12-01): the same without the join; it returns at once and the
// thread ends by itself (onExit still runs); stop() or the destructor joins it later.
// Thread safety: post()/requestStop()/stop() from any thread.

#include "hwio/core/bounded_queue.h"
#include "hwio/core/result.h"
#include "hwio/hw/pcsc/iso15693_link.h"
#include "hwio/hw/pcsc/pcsc_api.h"
#include "hwio/hw/pcsc/tag_link.h"
#include "hwio/hw/pcsc/types.h"

#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <stop_token>
#include <string>
#include <thread>

namespace hwio::hw::pcsc {

class ReaderWorker {
public:
    static constexpr std::size_t queueCapacity = 16;
    static constexpr std::chrono::milliseconds stopWarningAfter{3000};

    // What a job gets: the stop token and the tag link of the reader.
    class Session final : public ITagLinkProvider {
    public:
        [[nodiscard]] std::stop_token stopToken() const noexcept { return m_stop; }
        [[nodiscard]] const std::string& reader() const noexcept { return m_reader; }
        // Errors: nfc.no_tag (no tag within `wait`), cancelled (stop), nfc.reader_in_use,
        // nfc.reader_unsupported, those of the PC/SC calls.
        [[nodiscard]] Result<ITagLink*> acquire(std::chrono::milliseconds wait) override;
        void release(Disposition disposition) noexcept override;

    private:
        friend class ReaderWorker;
        Session(ReaderWorker& worker, std::stop_token stop, std::string reader)
            : m_worker(worker), m_stop(std::move(stop)), m_reader(std::move(reader)) {}

        ReaderWorker& m_worker;
        std::stop_token m_stop;
        std::string m_reader;
    };

    using Job = std::function<void(Session&)>;

    struct Options {
        Iso15693Link::Sleeper sleeper;             // default: std::this_thread::sleep_for
        std::chrono::milliseconds statusPoll{250}; // wait granularity while waiting for a tag
        // Runs on the worker thread after the last job, while the link is still held (also when
        // stop() dropped the jobs not yet started): the owner's last words to the tag, e.g. the
        // STICKER session clearing MB_EN (plan 0041 addition 2026-11-24). Must not throw.
        Job onExit;
    };

    ReaderWorker(std::shared_ptr<IPcscApi> api, std::string reader);
    ReaderWorker(std::shared_ptr<IPcscApi> api, std::string reader, Options options);
    ~ReaderWorker();
    ReaderWorker(const ReaderWorker&) = delete;
    ReaderWorker& operator=(const ReaderWorker&) = delete;
    ReaderWorker(ReaderWorker&&) = delete;
    ReaderWorker& operator=(ReaderWorker&&) = delete;

    [[nodiscard]] const std::string& reader() const noexcept { return m_reader; }

    // Errors: internal.queue_full (queueCapacity jobs pending), cancelled (stopped).
    [[nodiscard]] Status post(Job job);
    // Non-blocking: asks the thread to end (idempotent). Jobs not yet started are dropped.
    void requestStop();
    // requestStop() and join.
    void stop();
    // The thread has ended (after onExit, the card released).
    [[nodiscard]] bool finished() const noexcept {
        return m_finished.load(std::memory_order_acquire);
    }

private:
    void run(const std::stop_token& stop);
    [[nodiscard]] Result<ITagLink*> acquireLink(const std::stop_token& stop,
                                                std::chrono::milliseconds wait);
    void releaseLink(Disposition disposition) noexcept;
    // Waits (≤ statusPoll, until `deadline`) for a change of the reader's state. Errors: timeout
    // (deadline passed), cancelled.
    [[nodiscard]] Status waitForCard(const std::stop_token& stop,
                                     std::chrono::steady_clock::time_point deadline,
                                     std::uint32_t& known);
    [[nodiscard]] Status ensureContext();

    std::shared_ptr<IPcscApi> m_api;
    std::string m_reader;
    Options m_options;
    BoundedQueue<Job> m_jobs{queueCapacity, OverflowPolicy::Reject};

    // Worker-thread state.
    Context m_context;
    std::unique_ptr<Iso15693Link> m_link;

    std::mutex m_cancelMutex;
    std::optional<RawHandle> m_cancelHandle; // guarded by m_cancelMutex
    std::atomic<bool> m_finished{false};
    std::mutex m_stopMutex;
    bool m_stopRequested = false; // guarded by m_stopMutex
    bool m_joined = false;        // guarded by m_stopMutex
    std::jthread m_thread;
};

} // namespace hwio::hw::pcsc
