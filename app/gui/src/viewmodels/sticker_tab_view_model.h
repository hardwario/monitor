#pragma once

// StickerTabViewModel - the STICKER of a device tab with transport "nfc"
// (plan/features/0042-sticker-nfc-gui-core.md; ADR-0345, ADR-0348; amendment 2026-12-01 point 3).
//
// Owns the tab's device::StickerSession (one per reader, the card is held exclusively; never a
// ConsoleSession), its state, the basic info, the key lookup in the database of saved STICKERs
// (StickerDatabaseService, plan 0068: asynchronous - "Reading STICKER…" until it answered) and the
// hand-over of the keys to the session's worker thread. Every successful bootstrap is recorded in
// the database (ADR-0466). The keys never leave C++: they go from the database to the worker as
// sticker::DeviceKeys (SecretKey clones) in a shared_ptr and are set on the StickerClient there.
//
// Lifecycle:
// - openOn(reader): a new session waits for the tag and bootstraps ("Reading STICKER…"); the
//   basic info goes to the `identified` hook - the tab keeps the session (accept()) or hands it to
//   the tab of that serial (takeSession(), adopt()).
// - The tag's presence comes from the NfcService reader snapshots: when the STICKER leaves the
//   reader while no operation runs the state is Absent ("Not on the reader — place it back to
//   continue"); the last read data stays (read-only). When a tag is placed again it is read (basic
//   info): the same STICKER → Ready again (resumed()); another STICKER → this session is closed and
//   a new one reads it, which goes to the `identified` hook (another tab).
// - The session states RebootWait and AwaitingReplace show in statusText ("Lift the STICKER and
//   place it back.", ADR-0412).
// - Automatic re-read (amendment 2026-12-01 point 7, ADR-0459): while the tab has its STICKER but
//   no session (Absent after the session was handed to another tab, Stopped after Cancel or an
//   error) it watches its reader (holding an NfcService reference): once the reader was seen
//   without a tag and a tag is placed again, a new session reads it - unless another tab holds a
//   session on that reader (Hooks::readerBusy: its running operation is never interrupted; that
//   tab reads the tag itself). The same serial continues in this tab; another STICKER goes to its
//   own tab (`identified`). A cancelled session's worker is waited for first.
//
// Operations for the pages: submit() runs a function with the StickerClient on the worker; its
// result is delivered on the GUI thread (operationFinished of the session, or at once when it could
// not be posted). Pending operations are bounded by the worker's queue
// (hw::pcsc::ReaderWorker::queueCapacity). cancelOperations() stops the session without blocking
// (StickerSession::cancel(), plan 0041 note 2026-12-01): pending operations end with `cancelled` at
// once; the stopped session is kept ("stopping") until its worker reports Ended, then destroyed.
//
// Ownership: child of its DeviceTabViewModel (Qt parent). GUI thread only.

#include "hwio/core/error.h"
#include "hwio/core/result.h"
#include "hwio/device/sticker_session.h"
#include "hwio/sticker/mailbox_session.h"
#include "hwio/sticker/proto/messages.h"
#include "hwio/sticker/sticker_client.h"
#include "viewmodels/error_info.h"

#include <QObject>
#include <QString>
#include <QUrl>
#include <QVariantMap>
#include <QtQmlIntegration>
#include <QtTypes>

#include <chrono>
#include <cstdint>
#include <expected>
#include <functional>
#include <future>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace hwio::device {
class SessionRegistry;
} // namespace hwio::device

namespace hwio::gui {

class NfcService;
class StickerDatabaseService;

class StickerTabViewModel : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Owned by DeviceTabViewModel")

    Q_PROPERTY(State state READ state NOTIFY changed)
    Q_PROPERTY(QString reader READ reader NOTIFY changed)
    Q_PROPERTY(QString serialText READ serialText NOTIFY changed) // "2162190413", "" = unknown
    Q_PROPERTY(QString name READ name NOTIFY changed)             // from the key file, "" = none
    Q_PROPERTY(QString firmware READ firmware NOTIFY changed)     // "2.0.0"
    Q_PROPERTY(int configVersion READ configVersion NOTIFY changed)
    // No key of the serial is saved (or the database cannot be used): the unknown-device view.
    Q_PROPERTY(bool unknownDevice READ unknownDevice NOTIFY changed)
    // Owner-channel commands can be sent now (Ready, keys known, no operation running).
    Q_PROPERTY(bool canRun READ canRun NOTIFY changed)
    // ADR-0459: the device bar's [Read again] can run now.
    Q_PROPERTY(bool canReadAgain READ canReadAgain NOTIFY changed)
    Q_PROPERTY(bool operationRunning READ operationRunning NOTIFY changed)
    // The tab's status line (device bar).
    Q_PROPERTY(QString statusText READ statusText NOTIFY changed)
    // For StateDot: idle | connecting | connected | busy | error.
    Q_PROPERTY(QString stateKind READ stateKind NOTIFY changed)
    // The session states of 0041 shown to the user: RebootWait, AwaitingReplace.
    Q_PROPERTY(bool awaitingReplace READ awaitingReplace NOTIFY changed)
    Q_PROPERTY(bool rebootWait READ rebootWait NOTIFY changed)
    // Why reading or the last session-level step failed (invalid: none).
    Q_PROPERTY(hwio::gui::ErrorInfo error READ error NOTIFY changed)
    // Plan 0058 (C4): the custom action of the error panel - "Update over J-Link…" for
    // sticker.legacy_firmware ("" = none); DeviceTabViewModel::updateStickerOverJLink runs it.
    Q_PROPERTY(QString errorActionText READ errorActionText NOTIFY changed)
    // Unknown device: get_claim_info (plain channel) - {available, claimed, token}.
    Q_PROPERTY(QVariantMap claimInfo READ claimInfo NOTIFY changed)

public:
    // Unscoped: QML compares StickerTabViewModel.Ready etc.
    enum State : quint8 { // NOLINT(cppcoreguidelines-use-enum-class)
        Idle,             // no STICKER (the tab chooses a device)
        Reading,          // a session opens (waits for the tag, bootstraps)
        Ready,            // the session is open and the STICKER on the reader
        Absent,           // the STICKER left the reader (the data stays, read-only)
        Stopped,          // the session was closed (an error, Cancel): "Read again"
    };
    Q_ENUM(State)

    // The text of AwaitingReplace (amendment 2026-12-01 point 3; ADR-0412).
    [[nodiscard]] static QString liftAndReplaceText();
    // The reboot window (plan 0042, Commands).
    [[nodiscard]] static QString rebootWaitText();

    struct Hooks {
        device::SessionRegistry* registry = nullptr; // outlives the tabs
        NfcService* nfc = nullptr;                   // outlives the tabs; may be null
        StickerDatabaseService* keys = nullptr;      // outlives the tabs; may be null
        // A session opened by openOn() read this STICKER: the tab keeps it (accept()) or hands it
        // on (takeSession()). Called on the GUI thread.
        std::function<void(const sticker::proto::BasicInfo& basic)> identified;
        // Opening failed (picker: show the error).
        std::function<void(const Error& error)> openFailed;
        // Test seam: the time a new session waits for the tag (default 25 s, as the CLI).
        std::chrono::milliseconds tagWait{25000};
        // ADR-0459: another tab holds a session on this reader (the automatic re-read waits).
        std::function<bool(const QString& reader)> readerBusy;
        // Plan 0043 (merge 2026-12-02): a tab's tool (batch scan, raw NFC console) holds this
        // reader: the watch pauses (no reference, not armed) until refreshWatch() after the hold
        // ends; it re-arms only after the reader was seen without a tag.
        std::function<bool(const QString& reader)> readerHeld;
        // Plan 0043 (merge 2026-12-02): false = this instance never watches its reader (the batch
        // scan's engine: it reads only while the scan runs).
        bool watch = true;
        // Plan 0068 A3: the STICKER accepted neither key of the provider (sticker.rejected, set
        // as error() too); the Batch tool makes it a failed row.
        std::function<void(const Error& error)> keysRefused;
        // Plan 0068: the key lookup found no secret key (nullopt) or the database failed (its
        // error, set as error() too); the Batch tool makes it a failed row.
        std::function<void(const std::optional<Error>& error)> noKeys;
    };

    StickerTabViewModel(Hooks hooks, QObject* parent);
    ~StickerTabViewModel() override; // closes the session
    StickerTabViewModel(const StickerTabViewModel&) = delete;
    StickerTabViewModel& operator=(const StickerTabViewModel&) = delete;
    StickerTabViewModel(StickerTabViewModel&&) = delete;
    StickerTabViewModel& operator=(StickerTabViewModel&&) = delete;

    [[nodiscard]] State state() const noexcept { return m_state; }
    [[nodiscard]] QString reader() const { return m_reader; }
    [[nodiscard]] std::optional<std::uint32_t> serial() const;
    [[nodiscard]] QString serialText() const;
    [[nodiscard]] QString name() const { return m_name; }
    [[nodiscard]] QString firmware() const;
    [[nodiscard]] int configVersion() const;
    [[nodiscard]] const std::optional<sticker::proto::BasicInfo>& basicInfo() const noexcept {
        return m_basic;
    }
    [[nodiscard]] bool unknownDevice() const noexcept { return m_unknown; }
    [[nodiscard]] bool canRun() const;
    [[nodiscard]] bool canReadAgain() const;
    // ADR-0459: the tab watches its reader for its STICKER (no session, Absent or Stopped; not
    // while a tool holds the reader, Hooks::readerHeld).
    [[nodiscard]] bool watching() const;
    // Plan 0043 (merge 2026-12-02): a tool's hold on the reader began or ended (Hooks::readerHeld).
    void refreshWatch();
    [[nodiscard]] bool operationRunning() const noexcept { return !m_pending.empty(); }
    [[nodiscard]] QString statusText() const;
    [[nodiscard]] QString stateKind() const;
    [[nodiscard]] bool awaitingReplace() const noexcept {
        return m_sessionState == sticker::SessionState::AwaitingReplace;
    }
    [[nodiscard]] bool rebootWait() const noexcept {
        return m_sessionState == sticker::SessionState::RebootWait;
    }
    [[nodiscard]] ErrorInfo error() const { return m_error; }
    [[nodiscard]] QString errorActionText() const { return legacyActionText(m_error); }
    // Plan 0058 (C4): "Update over J-Link…" for sticker.legacy_firmware, else "".
    [[nodiscard]] static QString legacyActionText(const ErrorInfo& error);
    [[nodiscard]] QVariantMap claimInfo() const { return m_claim; }
    [[nodiscard]] bool hasSession() const noexcept { return static_cast<bool>(m_session); }
    // A cancelled session's worker is still ending (cancelOperations()); no new session yet.
    [[nodiscard]] bool stopping() const noexcept { return static_cast<bool>(m_retiring); }
    // The reader of the open session ("" = none): another tab cannot use it.
    [[nodiscard]] QString sessionReader() const { return m_session ? m_reader : QString(); }
    // Plan 0043 (batch scan): the services this STICKER uses, for a second reader of the same
    // services (StickerBatchViewModel reads one STICKER after another with its own instance).
    [[nodiscard]] const Hooks& hooks() const noexcept { return m_hooks; }

    // Opens a session on `reader` (state Reading). False when the backend or the registry refuse
    // (the error is set and openFailed called; `automatic` (ADR-0459): only logged, and a tag that
    // left again during the read is no error).
    bool openOn(const QString& reader, bool automatic = false);
    // The tab keeps the session that read `basic`: keys are looked up and handed to the worker.
    void accept(const sticker::proto::BasicInfo& basic);
    // Hands the open session to another tab (state Idle, or Absent when this tab had a STICKER).
    [[nodiscard]] std::unique_ptr<device::StickerSession> takeSession();
    // Takes a session another tab opened for this STICKER, and accept()s it.
    void adopt(std::unique_ptr<device::StickerSession> session,
               const sticker::proto::BasicInfo& basic);
    // Reads the STICKER again: a new session on the same reader when none is open, else the basic
    // info and the keys again.
    Q_INVOKABLE void readAgain();
    Q_INVOKABLE void dismissError();
    // Stops the session without blocking (Cancel of a running operation): pending operations end
    // with `cancelled`; the state is Stopped.
    void cancelOperations();
    // Closes the session and forgets the STICKER (the tab goes back to choosing). Pending
    // operations end with `cancelled`.
    void reset();
    // Tab close / quit: closes the session; pending operations are dropped without a call.
    void shutdown();
    void retranslate();

    // Runs `operation` with the client on the session's worker; `done` gets the result on the GUI
    // thread (never when this object was destroyed first). False (and `done` not called) when no
    // session is open.
    template <class T>
    bool submit(const QString& name, std::function<Result<T>(sticker::StickerClient&)> operation,
                std::function<void(Result<T>)> done) {
        if (!m_session) {
            return false;
        }
        track<T>(m_session->run<T>(name.toStdString(), std::move(operation)), std::move(done));
        return true;
    }

signals:
    void changed();
    // The keys were handed to the client (owner channel usable): the pages read.
    void ready();
    // The same STICKER is back on the reader after it was Absent.
    void resumed();
    // A restarting command finished (the pages read again).
    void restarted();

private:
    // Delivers the result when it is ready (or `cancelled` with force); true when delivered.
    using Deliver = std::function<bool(bool force)>;
    struct Pending {
        std::uint64_t generation = 0; // the session it was submitted to
        Deliver deliver;
    };

    template <class T>
    void track(std::future<Result<T>> future, std::function<void(Result<T>)> done) {
        auto shared = std::make_shared<std::future<Result<T>>>(std::move(future));
        m_pending.push_back(Pending{
            .generation = m_generation, .deliver = [shared, done = std::move(done)](bool force) {
                if (shared->wait_for(std::chrono::seconds(0)) != std::future_status::ready) {
                    if (!force) {
                        return false;
                    }
                    if (done) {
                        done(std::unexpected(cancelledError()));
                    }
                    return true;
                }
                Result<T> result = takeResult(*shared);
                if (done) {
                    done(std::move(result));
                }
                return true;
            }});
        changed(); // signal: operationRunning
        scheduleDelivery();
    }

    template <class T> [[nodiscard]] static Result<T> takeResult(std::future<Result<T>>& future) {
        try {
            return future.get();
        } catch (const std::future_error&) { // the job was dropped by a close
            return std::unexpected(cancelledError());
        }
    }

    [[nodiscard]] static Error cancelledError();
    void scheduleDelivery();
    void deliverReady();
    void connectSession();
    // The bootstrap of a session opened by openOn() finished.
    void onOpened(const Result<sticker::proto::BasicInfo>& basic, bool automatic);
    void dropSession(bool deliver);
    void releaseSessionState();
    // The session's NfcService reference: kept for the watch, or released.
    void keepNfcForWatch();
    void retireSession();
    void onSessionState(int state);
    void onReaders();
    // ADR-0459: the watch (NfcService reference, arming) follows watching(); a read starts when
    // armed and the tag is there.
    void updateWatch();
    void tryAutomaticRead();
    void releaseNfc();
    void readClaimInfo();
    void lookUpKeysAgain();
    // The key lookup of accept() answered.
    void onKeys(std::uint32_t serial, Result<std::optional<sticker::DeviceKeys>> found);
    void recheck();
    void setState(State state);
    void setError(std::optional<Error> error);

    Hooks m_hooks;
    std::unique_ptr<device::StickerSession> m_session;
    // Cancelled, its worker still ending (at most one; a second cancel joins the first).
    std::unique_ptr<device::StickerSession> m_retiring;
    std::vector<Pending> m_pending; // bounded by the worker queue (ReaderWorker::queueCapacity)
    std::uint64_t m_generation = 0; // of the current session (counted up per session)
    std::uint64_t m_closedGeneration = 0; // sessions up to this one are closed: force delivery
    State m_state = Idle;
    sticker::SessionState m_sessionState = sticker::SessionState::Idle;
    QString m_reader;
    std::optional<sticker::proto::BasicInfo> m_basic;
    QString m_name;
    bool m_unknown = false;
    bool m_keyed = false;       // the keys were handed to the client
    bool m_nfcHeld = false;     // a reference of the NfcService is held (the session's)
    bool m_watchHeld = false;   // ADR-0459: a reference held for the watch
    bool m_armed = false;       // ADR-0459: the reader was seen without a tag since the watch began
    bool m_rechecking = false;  // the tag came back: reading its basic info
    bool m_keysChanged = false; // keys were added while the STICKER is unknown
    bool m_lookingUp = false;   // a key lookup of the database runs
    std::uint64_t m_lookup = 0; // the current key lookup (a newer one replaces it)
    bool m_delivering = false;
    bool m_deliverAgain = false; // a delivery was asked for while one ran
    bool m_deliveryScheduled = false;
    ErrorInfo m_error;
    QVariantMap m_claim;
};

} // namespace hwio::gui
