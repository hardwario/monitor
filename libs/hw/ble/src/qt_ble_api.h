#pragma once

// QtBleApi - IBleApi on QtBluetooth, the only code that touches QtBluetooth (ADR-0080, ADR-0087,
// plan/features/0011). Lives on the BLE thread: every QtBluetooth object is created, used and
// destroyed there. Controllers (and their service objects, Qt children) are children of this
// object and released with deleteLater() on disconnect (never deleted twice).
//
// Covered by HIL and manual checks only (ADR-0087); the link error mapping is in one function,
// detail::mapLinkError(), so it can be adjusted in one place after HIL (review B7).

#include "controller_closer.h"
#include "hwio/core/error.h"
#include "hwio/core/result.h"
#include "hwio/hw/ble/ble_api.h"
#include "hwio/hw/ble/types.h"
#include "pairing_errors.h"
#include "passkey_requests.h"

#include <QBluetoothDeviceDiscoveryAgent>
#include <QBluetoothDeviceInfo>
#include <QBluetoothLocalDevice>
#include <QLowEnergyCharacteristic>
#include <QLowEnergyController>
#include <QLowEnergyService>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QtCore/qsystemdetection.h>

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace hwio::ble {

#ifdef Q_OS_LINUX
namespace detail {
class BluezAgent;
class BluezPairing;
} // namespace detail
#endif

// The mapping of QtBluetooth results (plan 0011; kept here so that HIL findings change one
// place, and unit-tested for the legacy defects).
namespace detail {
// A bit test of the RX properties (legacy bug: equality): write-without-response whenever the
// characteristic allows it, also when it allows both.
[[nodiscard]] WriteMode writeModeFor(QLowEnergyCharacteristic::PropertyTypes properties);
enum class LinkPhase : std::uint8_t {
    Connecting,     // connect, service and characteristic discovery
    PairingPending, // the CCCD write is pending (an unbonded link pairs now)
    Ready,          // TX notifications enabled; RX writes
};
// A QtBluetooth error of a link: from the controller or from the NUS service object.
struct QtLinkError {
    std::optional<QLowEnergyController::Error> controller;
    std::optional<QLowEnergyService::ServiceError> service;
    LinkPhase phase = LinkPhase::Connecting;
    // The system has a bond with the device (IBleApi::isPaired) when the error came.
    bool bonded = true;
};
// ble.not_paired only with the platform's authentication/encryption detail (ADR-0084, review B7),
// or for a failed CCCD write while an unbonded link pairs (HIL 2026-11-03 H11: BlueZ ends a
// passkey request that is never answered after ~25 s with a descriptor write error).
[[nodiscard]] Error mapLinkError(const QtLinkError& error);

// ble.pairing_failed: detail::pairingFailed() in pairing_errors.h (shared with NusLink and the
// fake backend).
// A pairing request failed (HIL H1): on Linux a PairingError within noAgentWindow of the request
// is ble.no_pairing_agent (BlueZ cancels at once without an agent), otherwise ble.pairing_failed;
// MissingPermissionsError is ble.permission_denied. The one place of that rule.
inline constexpr std::chrono::milliseconds noAgentWindow{2000};
[[nodiscard]] Error pairingFailure(QBluetoothLocalDevice::Error error,
                                   std::chrono::milliseconds sinceRequest);
[[nodiscard]] Error mapDiscoveryError(QBluetoothDeviceDiscoveryAgent::Error error,
                                      const QString& text);
} // namespace detail

class QtBleApi final : public QObject, public IBleApi {
    Q_OBJECT

public:
    // Devices remembered from scans (their QBluetoothDeviceInfo is needed to connect, e.g. the
    // CoreBluetooth UUID on macOS).
    static constexpr std::size_t maxKnownDevices = 256;
    // HIL 2026-11-03 H13: how long a connect scans for a device the system does not know (bond
    // just removed, an unbonded device whose cache entry expired, an absent device) before it
    // ends with ble.device_not_found.
    static constexpr std::chrono::milliseconds resolveTimeout{10000};

    QtBleApi();
    ~QtBleApi() override;
    QtBleApi(const QtBleApi&) = delete;
    QtBleApi& operator=(const QtBleApi&) = delete;
    QtBleApi(QtBleApi&&) = delete;
    QtBleApi& operator=(QtBleApi&&) = delete;

    void setListener(IBleListener* listener) override;
    [[nodiscard]] AdapterInfo adapter() override;
    [[nodiscard]] Status startScan(std::chrono::milliseconds duration) override;
    void stopScan() override;
    [[nodiscard]] Result<LinkId> connect(const BleDeviceId& device, const NusUuids& uuids) override;
    [[nodiscard]] Status write(LinkId id, std::span<const std::byte> chunk, WriteMode mode,
                               std::uint64_t token) override;
    void disconnect(LinkId id) override;
    [[nodiscard]] Status requestPairing(const BleDeviceId& device) override;
    [[nodiscard]] bool isPaired(const BleDeviceId& device) override;
    void providePasskey(const BleDeviceId& device, std::uint64_t request,
                        std::optional<std::uint32_t> passkey) override;

private:
    struct Link {
        BleDeviceId device;
        QBluetoothDeviceInfo info;
        NusUuids uuids;
        QPointer<QLowEnergyController> controller; // child of this; deleteLater on disconnect
        QPointer<QLowEnergyService> service;       // child of the controller
        QLowEnergyCharacteristic rx;
        QLowEnergyCharacteristic tx;
        WriteMode mode = WriteMode::WithResponse;
        bool cccdPending = false;
        bool ready = false;
        bool resolving = false; // H13: scanning for the device before the controller starts
        bool resolved = false;  // H13: at most one such scan per link
        // Plan 0069 F1b (Linux, own agent): the unbonded device pairs explicitly before the CCCD
        // write, which follows the successful pairing.
        bool pairFirst = false;
        std::deque<std::uint64_t> writes; // with-response tokens in write order
    };

    void remember(const QBluetoothDeviceInfo& info);
    void advertisement(const QBluetoothDeviceInfo& info);
    void servicesDiscovered(LinkId id);
    void detailsDiscovered(LinkId id);
    void serviceError(LinkId id, QLowEnergyService::ServiceError error);
    void lost(LinkId id, Error error);
    void startController(LinkId id);
    void resolve(LinkId id);
    void stopResolveScan();
    void ensureAgent();
    // ADR-0471: registers the own BlueZ agent once (Linux); afterwards ownAgent() tells whether
    // it is active.
    void ensureOwnAgent();
    [[nodiscard]] bool ownAgent() const;
    [[nodiscard]] Status startPairing(const BleDeviceId& device);
    // A pairing ended: closes its passkey requests, continues or fails the links that paired
    // first and reports it to the listener (event loop only).
    void finishPairing(const BleDeviceId& device, const Status& status);
    [[nodiscard]] Error pairingError(const BleDeviceId& device,
                                     std::optional<QBluetoothLocalDevice::Error> error,
                                     std::chrono::milliseconds sinceRequest) const;
    // `text`: the detail of the error. `error` and `sinceRequest` decide "no agent"
    // (detail::pairingFailure); `timedOut`: the Pair call got no reply in time.
    [[nodiscard]] Error pairingError(const BleDeviceId& device, const std::string& text,
                                     std::optional<QBluetoothLocalDevice::Error> error,
                                     std::chrono::milliseconds sinceRequest,
                                     bool timedOut = false) const;
#ifdef Q_OS_LINUX
    // Plan 0069 S2a (U7): Device1.Pair called by the app with passkeyTimeout (own agent only).
    void startBluezPairing(const BleDeviceId& device, std::uint64_t token);
#endif
    void writeCccd(LinkId id);
    // Cancels the passkey requests of `device` and reports that from the event loop.
    void cancelPasskeys(const BleDeviceId& device);
    [[nodiscard]] static detail::LinkPhase phaseOf(const Link& link);
    void release(Link& link);
    [[nodiscard]] Link* find(LinkId id);
    [[nodiscard]] QBluetoothLocalDevice& local();

    IBleListener* m_listener = nullptr;
    std::unique_ptr<QBluetoothLocalDevice> m_local;
    std::unique_ptr<QBluetoothDeviceDiscoveryAgent> m_agent;
    bool m_scanning = false;
    bool m_resolveScan = false; // H13: the agent runs (also) for resolving links
    std::map<BleDeviceId, QBluetoothDeviceInfo> m_known; // <= maxKnownDevices
    std::deque<BleDeviceId> m_knownOrder;                // oldest first
    std::map<LinkId, Link> m_links;
    // H2: released controllers are deleted only when unconnected (bounded); declared after the
    // links, destroyed before them is irrelevant: the destructor waits for it explicitly.
    ControllerCloser m_closer;
    // Review N5: a lost link's error until its deferred report (bounded by the links): a write()
    // in between returns it instead of hiding it behind ble.write_failed.
    std::map<LinkId, Error> m_pendingLoss;
    struct PendingPairing {
        BleDeviceId device;
        std::chrono::steady_clock::time_point requested;
        std::uint64_t token = 0; // S2a: a late Pair reply finishes only its own request
    };
    std::vector<PendingPairing> m_pairing; // pairing requests in progress (bounded: the worker's)
    LinkId m_nextLink = 1;
    std::uint64_t m_nextPairing = 1;
    // Plan 0069 F1b: the passkey requests of the own agent (delayed D-Bus replies).
    detail::PasskeyRequests m_passkeys;
#ifdef Q_OS_LINUX
    std::unique_ptr<detail::BluezAgent> m_ownAgent; // destroyed (unregistered) before m_passkeys
    bool m_ownAgentTried = false;
    // S2a: the app's own Device1.Pair calls (with the own agent); destroyed first in the
    // destructor, so that no reply arrives while the links are released.
    std::unique_ptr<detail::BluezPairing> m_bluezPairing;
#endif
};

// The BleDeviceId of a discovered device (address, or the CoreBluetooth UUID on macOS).
[[nodiscard]] BleDeviceId deviceIdOf(const QBluetoothDeviceInfo& info);

} // namespace hwio::ble
