#pragma once

// NfcService - the application's PC/SC access for the GUI
// (plan/features/0042-sticker-nfc-gui-core.md, ADR-0348, ADR-0341).
//
// Owns the PC/SC backend (IPcscApi) and the one ReaderMonitor of the application. Both are created
// on the first acquire() (an NFC picker became visible, a STICKER tab holds a session), so users
// who never use NFC never load the PC/SC library or start the monitor thread - as BleService (plan
// 0012). The monitor runs while at least one reference is held; its events are drained on the GUI
// thread (a queued call from the monitor thread's wake function) and the last snapshot is kept.
//
// Bounds: the monitor queue holds ReaderMonitor::eventCapacity events (older ones are dropped,
// only the newest snapshot matters); readers() holds at most hw::pcsc::maxReaders entries.
//
// Ownership: AppViewModel (a std::unique_ptr member destroyed after the tabs, before the session
// registry). GUI thread only.

#include "hwio/core/error.h"
#include "hwio/core/result.h"
#include "hwio/hw/pcsc/pcsc_api.h"
#include "hwio/hw/pcsc/reader_monitor.h"
#include "hwio/hw/pcsc/types.h"

#include <QObject>

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace hwio::gui {

class NfcService : public QObject {
    Q_OBJECT

public:
    // Creates the backend: device::createPcscApi() in the application (the scenario backend in
    // builds with HWIO_TEST_OVERRIDES); tests pass a FakePcscApi.
    using ApiFactory = std::function<Result<std::shared_ptr<hw::pcsc::IPcscApi>>()>;

    explicit NfcService(ApiFactory factory, QObject* parent = nullptr);
    ~NfcService() override; // stops the monitor (joins its thread)
    NfcService(const NfcService&) = delete;
    NfcService& operator=(const NfcService&) = delete;
    NfcService(NfcService&&) = delete;
    NfcService& operator=(NfcService&&) = delete;

    // A visible picker or a STICKER tab with a session holds one reference; the monitor runs while
    // at least one is held.
    void acquire();
    void release();
    [[nodiscard]] int references() const noexcept { return m_references; }

    // The backend, created on the first call (nullptr while it cannot be created: error()).
    [[nodiscard]] std::shared_ptr<hw::pcsc::IPcscApi> api();
    // The readers of the last snapshot (sorted by name).
    [[nodiscard]] const std::vector<hw::pcsc::ReaderInfo>& readers() const noexcept {
        return m_readers;
    }
    // A snapshot arrived since the monitor started (the empty state may show); readers() is
    // empty while no reference is held.
    [[nodiscard]] bool scanned() const noexcept { return m_scanned; }
    // Why PC/SC cannot be used now (dependency.pcsc_not_found, ...); nullopt: usable or not known.
    [[nodiscard]] const std::optional<Error>& error() const noexcept { return m_error; }
    // The reader of that name in the last snapshot (nullptr when it is not connected).
    [[nodiscard]] const hw::pcsc::ReaderInfo* reader(const std::string& name) const;
    // Reads the reader list again at once (the monitor is restarted).
    void refresh();

    // Stops the monitor (AppViewModel, after the tabs closed their sessions). Idempotent.
    void stop();

signals:
    // readers(), scanned() or error() changed.
    void changed();

private:
    Q_INVOKABLE void drain();
    void startMonitor();
    void stopMonitor();

    ApiFactory m_factory;
    std::shared_ptr<hw::pcsc::IPcscApi> m_api;
    std::unique_ptr<hw::pcsc::ReaderMonitor> m_monitor;
    std::vector<hw::pcsc::ReaderInfo> m_readers;
    std::optional<Error> m_error;
    int m_references = 0;
    bool m_scanned = false;
    bool m_stopped = false;
};

} // namespace hwio::gui
