#pragma once

// BluezPairing - the app's own org.bluez.Device1.Pair call on Linux (plan 0069 S2a, decision U7,
// ADR-0471, ADR-0472).
//
// Qt's QBluetoothLocalDevice::requestPairing calls Device1.Pair with the default D-Bus timeout
// (~25 s), too short for a user typing the passkey. With the own BluezAgent registered, QtBleApi
// pairs through this class instead: an asynchronous Pair call with the given timeout (the
// passkeyTimeout, 60 s) on QDBusConnection::systemBus(), the connection BluezAgent is registered
// on, so BlueZ asks that agent for the passkey.
//
//  1. org.freedesktop.DBus.ObjectManager.GetManagedObjects on org.bluez (lookupTimeout): the
//     adapter Qt uses (the org.bluez.Adapter1 whose Address is QBluetoothLocalDevice's address;
//     the first adapter by path when that address is unknown, as Qt's default adapter) and the
//     device object below it (bluezDevicePath, the inverse of bluezDeviceId).
//  2. org.bluez.Device1.Pair on that object; the reply is classified by classifyPairReply().
//
// Both calls are QDBusPendingCallWatcher children of this object (Qt parent ownership), so
// destroying it drops the replies still pending: `done` is then never called. `done` runs on this
// object's thread (the BLE thread), always from the event loop, never inside start(). No
// blocking call. Nothing here throws; no passkey passes through it.

#include "hwio/hw/ble/types.h"

#include <QDBusError>
#include <QDBusObjectPath>
#include <QDBusPendingCall>
#include <QMap>
#include <QObject>
#include <QString>
#include <QVariant>

#include <chrono>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>

namespace hwio::ble::detail {

// How a Device1.Pair attempt ended.
enum class PairReply : std::uint8_t {
    Paired,     // success, or org.bluez.Error.AlreadyExists
    Failed,     // org.bluez.Error.Authentication* and every other error
    TimedOut,   // no reply within the timeout (org.freedesktop.DBus.Error.NoReply)
    NotStarted, // Pair was not called: BlueZ, the adapter or the device object not found
};

// The result of the Pair call: `type` is QDBusError::NoError on success.
[[nodiscard]] PairReply classifyPairReply(QDBusError::ErrorType type, const QString& name);

// GetManagedObjects' a{oa{sa{sv}}}: object path -> interface -> property -> value.
using BluezObjects = QMap<QDBusObjectPath, QMap<QString, QVariantMap>>;

// The path of the org.bluez.Adapter1 with `adapterAddress` (case-insensitive); with an empty
// address the first adapter by path (Qt's default adapter). nullopt when there is none.
[[nodiscard]] std::optional<QString> bluezAdapterPath(const BluezObjects& objects,
                                                      const QString& adapterAddress);

// "/org/bluez/hci0" + "F1:22:33:44:55:66" -> "/org/bluez/hci0/dev_F1_22_33_44_55_66" (the inverse
// of bluezDeviceId). Empty for a device id that is not a Bluetooth address.
[[nodiscard]] QString bluezDevicePath(const QString& adapterPath, const BleDeviceId& device);

class BluezPairing final : public QObject {
    Q_OBJECT

public:
    // The GetManagedObjects call (BlueZ answers it at once).
    static constexpr std::chrono::milliseconds lookupTimeout{5000};

    struct Result {
        PairReply reply = PairReply::Failed;
        std::string detail; // D-Bus error name and message, for the log and the error detail
    };
    using Done = std::function<void(Result result)>;

    explicit BluezPairing(QObject* parent = nullptr);
    ~BluezPairing() override;
    BluezPairing(const BluezPairing&) = delete;
    BluezPairing& operator=(const BluezPairing&) = delete;
    BluezPairing(BluezPairing&&) = delete;
    BluezPairing& operator=(BluezPairing&&) = delete;

    // Pairs `device` on the adapter with `adapterAddress` (empty: the default adapter); the Pair
    // call waits up to `timeout`. `done` is called once, later, from the event loop.
    void start(const QString& adapterAddress, const BleDeviceId& device,
               std::chrono::milliseconds timeout, Done done);

private:
    void pair(const QString& devicePath, std::chrono::milliseconds timeout, Done done);
    // Watches `call`: a QDBusPendingCallWatcher child of this object runs `handler` once the call
    // finished (from the event loop) and is deleted later.
    void watch(const QDBusPendingCall& call,
               std::function<void(const QDBusPendingCall& finished)> handler);
};

} // namespace hwio::ble::detail
