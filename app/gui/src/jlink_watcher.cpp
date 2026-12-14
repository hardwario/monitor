#include "jlink_watcher.h"

#include "gui_log.h"
#include "hwio/core/json.h"
#include "hwio/core/result.h"
#include "hwio/core/usb_hotplug_monitor.h"
#include "hwio/diag/check.h"
#include "hwio/diag/environment.h"
#include "viewmodels/app_view_model.h"
#include "viewmodels/jlink_use_controller.h"
#include "workers/diag_worker.h"

#include <QLoggingCategory>
#include <QObject>
#include <QtTypes>

#include <cstdint>
#include <memory>
#include <utility>
#include <vector>

namespace hwio::gui {

JLinkWatcher::JLinkWatcher(AppViewModel& app, std::uint64_t requester, QObject* parent)
    : QObject(parent), m_app(app), m_requester(requester) {}

JLinkWatcher::~JLinkWatcher() = default; // m_monitor's destructor stops it (RAII)

bool JLinkWatcher::monitorRunning() const noexcept {
    return m_monitor != nullptr && m_monitor->isRunning();
}

void JLinkWatcher::begin() {
    if (m_begun) {
        return;
    }
    m_begun = true;
    connect(m_app.jlinkUse(), &JLinkUseController::detectionWantedChanged, this,
            &JLinkWatcher::update);
    connect(&m_app, &AppViewModel::windowActivated, this, [this] {
        if (m_wanted) {
            requestCheck(); // J-Link Software has no event of its own (D18)
        }
    });
    connect(&m_app.diagWorker(), &DiagWorker::checksFinished, this, &JLinkWatcher::onFinished);
    // Review 0009 F7: a dropped request is submitted again while detection is wanted.
    connect(&m_app.diagWorker(), &DiagWorker::requestDropped, this, [this](quint64 generation) {
        if (generation != 0 && generation == m_generation) {
            m_generation = 0;
            m_facts.reset();
            if (m_wanted) {
                requestCheck();
            }
        }
    });
    update(); // the state at the start (detectionWantedChanged came before)
}

void JLinkWatcher::update() {
    const bool wanted = m_begun && m_app.jlinkUse()->detectionWanted();
    if (wanted == m_wanted) {
        return;
    }
    m_wanted = wanted;
    if (!wanted) {
        // J-Link turned on, "Don't ask again" or the offer made. May run inside the monitor's own
        // seggerDeviceArrived (stop() is allowed there). A check in flight finishes; its result
        // is ignored by JLinkUseController::reportDetected.
        if (m_monitor != nullptr) {
            m_monitor->stop();
        }
        qCDebug(lcGui) << "J-Link watcher: stopped";
        return;
    }
    qCDebug(lcGui) << "J-Link watcher: started";
    startMonitor();
    requestCheck(); // present at start counts as "appeared"
}

void JLinkWatcher::startMonitor() {
    if (m_monitorFailed) {
        return;
    }
    if (m_monitor == nullptr) {
        m_monitor = m_app.makeUsbHotplugMonitor();
        if (m_monitor == nullptr) {
            m_monitorFailed = true;
            return;
        }
        connect(m_monitor.get(), &diag::IUsbHotplugMonitor::seggerDeviceArrived, this, [this] {
            m_app.jlinkUse()->reportDetected(JLinkUseController::DetectionSource::UsbDevice);
        });
    }
    if (const Status started = m_monitor->start(); !started) {
        // Not a user error (ADR-0508): the start / activation check still runs.
        m_monitorFailed = true;
        qCDebug(lcGui) << "J-Link watcher: no USB hot-plug notifications -"
                       << toQString(started.error().detail);
    }
}

void JLinkWatcher::requestCheck() {
    if (m_generation != 0) {
        return; // one request in flight; this activation is covered by it
    }
    diag::EnvironmentContext context = m_app.jlinkPresenceEnvironment();
    m_facts = std::make_shared<diag::EnvironmentFacts>();
    context.facts = m_facts;
    ++m_checksRequested;
    m_generation = m_app.diagWorker().runChecks(DiagWorker::ChecksRequest{
        .context = std::move(context), .ids = {"jlink-presence"}, .requester = m_requester});
}

void JLinkWatcher::onFinished(quint64 generation,
                              const std::vector<diag::CheckResult>& /*results*/) {
    if (generation == 0 || generation != m_generation) {
        return;
    }
    m_generation = 0;
    const std::shared_ptr<diag::EnvironmentFacts> facts = std::move(m_facts);
    m_facts.reset();
    if (facts != nullptr && facts->jlinkPresence.has_value()) {
        const diag::JLinkPresence& presence = *facts->jlinkPresence;
        if (presence.softwareFound) {
            m_app.jlinkUse()->reportDetected(JLinkUseController::DetectionSource::Software);
        } else if (presence.usbDevices > 0) {
            m_app.jlinkUse()->reportDetected(JLinkUseController::DetectionSource::UsbDevice);
        }
    }
    checked(); // signal
}

} // namespace hwio::gui
