#include "workers/nfc_service.h"

#include "gui_log.h"
#include "hwio/core/error.h"
#include "hwio/core/json.h"
#include "hwio/hw/pcsc/pcsc_api.h"
#include "hwio/hw/pcsc/reader_monitor.h"
#include "hwio/hw/pcsc/types.h"

#include <QLoggingCategory>
#include <QMetaObject>
#include <QObject>
#include <QtCore/qnamespace.h>

#include <algorithm>
#include <memory>
#include <optional>
#include <string>
#include <utility>

namespace hwio::gui {

NfcService::NfcService(ApiFactory factory, QObject* parent)
    : QObject(parent), m_factory(std::move(factory)) {}

NfcService::~NfcService() { stop(); }

std::shared_ptr<hw::pcsc::IPcscApi> NfcService::api() {
    if (!m_api && !m_stopped && m_factory) {
        auto created = m_factory();
        if (created) {
            qCInfo(lcGui) << "NFC: PC/SC backend loaded";
            m_api = std::move(*created);
        } else {
            qCInfo(lcGui) << "NFC: PC/SC not available:" << toQString(idOf(created.error().code));
            const bool changedNow = !m_error || m_error->code != created.error().code;
            m_error = std::move(created).error();
            if (changedNow) {
                changed(); // signal
            }
        }
    }
    return m_api;
}

void NfcService::acquire() {
    if (m_stopped) {
        return;
    }
    ++m_references;
    if (m_references == 1) {
        startMonitor();
    }
}

void NfcService::release() {
    if (m_references == 0) {
        return;
    }
    --m_references;
    if (m_references == 0) {
        stopMonitor();
        // Not watched any more: the last snapshot would be stale when the monitor starts again
        // (a tag shown as present that left meanwhile).
        if (!m_readers.empty() || m_scanned) {
            m_readers.clear();
            m_scanned = false;
            changed(); // signal
        }
    }
}

const hw::pcsc::ReaderInfo* NfcService::reader(const std::string& name) const {
    const auto it = std::ranges::find(m_readers, name, &hw::pcsc::ReaderInfo::name);
    return it != m_readers.end() ? &*it : nullptr;
}

void NfcService::refresh() {
    if (m_references == 0 || m_stopped) {
        return;
    }
    stopMonitor();
    startMonitor();
}

void NfcService::startMonitor() {
    if (m_monitor || m_stopped) {
        return;
    }
    const std::shared_ptr<hw::pcsc::IPcscApi> backend = api();
    if (!backend) {
        m_scanned = true; // the error is the result
        changed();        // signal
        return;
    }
    // The wake function runs on the monitor thread: one queued drain (Qt drops it with this
    // object; the monitor is joined before this object goes away).
    m_monitor = std::make_unique<hw::pcsc::ReaderMonitor>(
        backend, [this] { QMetaObject::invokeMethod(this, "drain", Qt::QueuedConnection); });
    m_monitor->start();
}

void NfcService::stopMonitor() {
    if (m_monitor) {
        m_monitor->stop();
        m_monitor.reset();
    }
}

void NfcService::drain() {
    if (!m_monitor) {
        return;
    }
    std::optional<hw::pcsc::MonitorEvent> last;
    while (auto event = m_monitor->pop()) {
        last = std::move(event);
    }
    if (!last) {
        return;
    }
    if (last->readers.size() > hw::pcsc::maxReaders) {
        last->readers.resize(hw::pcsc::maxReaders);
    }
    const bool errorChanged = last->error.has_value() != m_error.has_value() ||
                              (last->error && m_error && last->error->code != m_error->code);
    if (last->readers == m_readers && !errorChanged && m_scanned) {
        return;
    }
    m_readers = std::move(last->readers);
    m_error = std::move(last->error);
    m_scanned = true;
    changed(); // signal
}

void NfcService::stop() {
    if (m_stopped) {
        return;
    }
    m_stopped = true;
    stopMonitor();
    m_references = 0;
}

} // namespace hwio::gui
