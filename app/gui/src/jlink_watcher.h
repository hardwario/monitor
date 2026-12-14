#pragma once

// JLinkWatcher - the J-Link auto-detect watcher while J-Link use is off
// (plan/features/0078-first-start-jlink-question.md § Auto-detect, D18, D19; ADR-0508, ADR-0514).
//
// While JLinkUseController::detectionWanted() (J-Link off, ui/offerJLink true, no offer made in
// this run) it
//   - runs the `jlink-presence` check (file-system lookup of J-Link Software + USB scan, never
//     loads the library) on the application's DiagWorker with the StartupCheck's requester: when
//     detection becomes wanted (the start, J-Link turned off) and whenever the main window becomes
//     active (AppViewModel::windowActivated). At most one request is in flight: an activation
//     while one runs is ignored; a request the worker drops (requestDropped) is submitted again.
//     StartupCheck runs no check of its own while J-Link is off, so the DiagWorker queue
//     (maxQueued = 12) keeps its size and no wizard's request is dropped because of the watcher.
//   - listens to the OS USB hot-plug notification (IUsbHotplugMonitor, AppViewModel::
//     makeUsbHotplugMonitor): a SEGGER device that arrives raises the offer. The monitor is
//     started only while detection is wanted and stopped as soon as it is not (J-Link turned on,
//     "Don't ask again", an offer made). A start() that fails (a sandbox without netlink, an
//     unsupported OS) falls back to the check alone, silently (logged once at debug level), and
//     is not retried in this run.
// Results: J-Link Software found -> the offer "J-Link Software is installed…", else a SEGGER USB
// device -> "A J-Link probe is connected…" (JLinkUseController::reportDetected, once per run).
// Nothing runs while J-Link use is on.
//
// Ownership: a child of StartupCheck (Qt parent, created in its constructor); owns the hot-plug
// monitor (std::unique_ptr, created on first use, kept until the destructor, which stops it - RAII;
// it is never destroyed inside its own signal). GUI thread only.

#include "hwio/diag/check.h"
#include "hwio/diag/environment.h"

#include <QObject>
#include <QtTypes>

#include <cstdint>
#include <memory>
#include <vector>

namespace hwio::diag {
class IUsbHotplugMonitor;
} // namespace hwio::diag

namespace hwio::gui {

class AppViewModel;

class JLinkWatcher : public QObject {
    Q_OBJECT

public:
    // `requester`: the StartupCheck's DiagWorker requester (ADR-0394).
    JLinkWatcher(AppViewModel& app, std::uint64_t requester, QObject* parent);
    ~JLinkWatcher() override;
    JLinkWatcher(const JLinkWatcher&) = delete;
    JLinkWatcher& operator=(const JLinkWatcher&) = delete;
    JLinkWatcher(JLinkWatcher&&) = delete;
    JLinkWatcher& operator=(JLinkWatcher&&) = delete;

    // From now on follows JLinkUseController::detectionWanted() (StartupCheck::run). Idempotent.
    void begin();

    // Tests.
    [[nodiscard]] bool watching() const noexcept { return m_wanted; }
    [[nodiscard]] bool checkInFlight() const noexcept { return m_generation != 0; }
    [[nodiscard]] bool monitorRunning() const noexcept;
    [[nodiscard]] int checksRequested() const noexcept { return m_checksRequested; }

signals:
    // A `jlink-presence` result arrived (tests).
    void checked();

private:
    void update();
    void startMonitor();
    void requestCheck();
    void onFinished(quint64 generation, const std::vector<diag::CheckResult>& results);

    AppViewModel& m_app;
    std::uint64_t m_requester;
    std::unique_ptr<diag::IUsbHotplugMonitor> m_monitor; // owned, GUI thread; null until needed
    std::shared_ptr<diag::EnvironmentFacts> m_facts;     // of the request in flight
    std::uint64_t m_generation = 0;                      // the request in flight (0 = none)
    int m_checksRequested = 0;
    bool m_begun = false;
    bool m_wanted = false;        // detection runs (monitor started, checks on activation)
    bool m_monitorFailed = false; // start() failed once: the check alone for this run
};

} // namespace hwio::gui
