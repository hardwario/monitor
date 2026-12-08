#pragma once

// BluezAgent - the app's own BlueZ pairing agent on Linux (plan 0069 F1b, ADR-0471, ADR-0472).
//
// Exports org.bluez.Agent1 at agentPath on the shared system bus connection
// (QDBusConnection::systemBus(), the one Qt Bluetooth's BlueZ backend calls Device1.Pair on) and
// registers it with org.bluez.AgentManager1.RegisterAgent(path, "KeyboardOnly") - as a normal
// agent, never the default one. BlueZ asks the agent of the D-Bus sender that called Pair, so
// only the pairings this process starts reach it; the desktop's agent keeps the others.
//
//  - RequestPasskey(device): answered later (a delayed reply): Handlers::passkey gets the device id
//    and a reply function that sends the passkey (uint32) or, with nullopt,
//    org.bluez.Error.Canceled. The reply function may be called once, on the BLE thread.
//  - Cancel: Handlers::cancel (BlueZ gave up the running request; its reply is no longer read).
//  - RequestConfirmation, RequestPinCode, DisplayPasskey, DisplayPinCode, RequestAuthorization,
//    AuthorizeService: org.bluez.Error.Rejected (CHESTER uses passkey entry).
//  - Release: logged; the agent is no longer registered.
//
// The D-Bus object is a QDBusVirtualObject: QtDBus may call handleMessage() on its own thread, so
// it only copies the message and posts it to this object's thread (the BLE thread), where the
// handlers run. Nothing here throws. The passkey is never logged (ADR-0186).
//
// RAII: create() registers (nullptr and one warning when the system bus, BlueZ or the path is not
// available - the desktop's agent is used then, ADR-0471); the destructor unregisters. One agent
// per process (the object path is fixed). Created, used and destroyed on the BLE thread.

#include "hwio/hw/ble/types.h"

#include <QDBusMessage>
#include <QDBusVirtualObject>
#include <QString>

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string_view>

class QDBusConnection;

namespace hwio::ble::detail {

inline constexpr std::string_view agentPath = "/com/hardwario/monitor/agent";

// "/org/bluez/hci0/dev_F1_22_33_44_55_66" -> "F1:22:33:44:55:66"; nullopt for other paths.
[[nodiscard]] std::optional<BleDeviceId> bluezDeviceId(std::string_view path);

class BluezAgent final : public QDBusVirtualObject {
    Q_OBJECT

    struct Passkey {
        explicit Passkey() = default;
    };

public:
    using PasskeyReply = std::function<void(std::optional<std::uint32_t> passkey)>;
    struct Handlers {
        std::function<void(const BleDeviceId& device, PasskeyReply reply)> passkey;
        std::function<void()> cancel;
    };

    // Registers the agent; nullptr (and a logged warning) when it cannot.
    [[nodiscard]] static std::unique_ptr<BluezAgent> create(Handlers handlers);

    BluezAgent(Passkey key, Handlers handlers);
    ~BluezAgent() override;
    BluezAgent(const BluezAgent&) = delete;
    BluezAgent& operator=(const BluezAgent&) = delete;
    BluezAgent(BluezAgent&&) = delete;
    BluezAgent& operator=(BluezAgent&&) = delete;

    // QDBusVirtualObject (any thread).
    [[nodiscard]] QString introspect(const QString& path) const override;
    bool handleMessage(const QDBusMessage& message, const QDBusConnection& connection) override;

private:
    [[nodiscard]] bool registerAgent();
    void dispatch(const QDBusMessage& message); // BLE thread

    Handlers m_handlers;
    bool m_objectRegistered = false;
    bool m_agentRegistered = false;
};

} // namespace hwio::ble::detail
