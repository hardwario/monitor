#include "linux/bluez_agent.h"

#include "hwio/core/json.h"
#include "hwio/core/log.h"
#include "hwio/hw/ble/types.h"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QDBusVirtualObject>
#include <QList>
#include <QLoggingCategory>
#include <QMetaObject>
#include <QString>
#include <QStringLiteral>
#include <QVariant>
#include <QtCore/qnamespace.h>
#include <QtLogging>
#include <QtTypes>

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace hwio::ble::detail {

namespace {

constexpr int registerTimeoutMs = 3000;

// NOLINTNEXTLINE(cppcoreguidelines-avoid-non-const-global-variables): one agent per process
std::atomic<bool> agentExists{false};

QString agentPathText() {
    return QString::fromLatin1(agentPath.data(), static_cast<qsizetype>(agentPath.size()));
}

QString agentInterface() { return QStringLiteral("org.bluez.Agent1"); }

void sendReply(const QDBusMessage& reply) {
    if (!QDBusConnection::systemBus().send(reply)) {
        qCWarning(log::lcBle) << "Pairing agent: could not send a reply to BlueZ";
    }
}

void reject(const QDBusMessage& message) {
    sendReply(message.createErrorReply(QStringLiteral("org.bluez.Error.Rejected"),
                                       QStringLiteral("Only passkey entry is supported")));
}

void cancelled(const QDBusMessage& message) {
    sendReply(message.createErrorReply(QStringLiteral("org.bluez.Error.Canceled"),
                                       QStringLiteral("The passkey was not entered")));
}

} // namespace

std::optional<BleDeviceId> bluezDeviceId(std::string_view path) {
    const std::size_t slash = path.rfind('/');
    if (slash == std::string_view::npos) {
        return std::nullopt;
    }
    std::string_view node = path.substr(slash + 1);
    constexpr std::string_view prefix = "dev_";
    constexpr std::size_t addressLength = 17; // XX_XX_XX_XX_XX_XX
    if (!node.starts_with(prefix) || node.size() != prefix.size() + addressLength) {
        return std::nullopt;
    }
    node.remove_prefix(prefix.size());
    std::string address(node);
    for (char& c : address) {
        if (c == '_') {
            c = ':';
        }
    }
    if (!isDeviceId(address)) {
        return std::nullopt;
    }
    return canonicalDeviceId(address);
}

std::unique_ptr<BluezAgent> BluezAgent::create(Handlers handlers) {
    if (agentExists.exchange(true)) {
        qCDebug(log::lcBle) << "Pairing agent: one exists already in this process";
        return nullptr;
    }
    auto agent = std::make_unique<BluezAgent>(Passkey{}, std::move(handlers));
    if (!agent->registerAgent()) {
        return nullptr; // the destructor clears agentExists
    }
    return agent;
}

BluezAgent::BluezAgent(Passkey /*key*/, Handlers handlers) : m_handlers(std::move(handlers)) {}

BluezAgent::~BluezAgent() {
    QDBusConnection bus = QDBusConnection::systemBus();
    if (m_agentRegistered && bus.isConnected()) {
        QDBusMessage call = QDBusMessage::createMethodCall(
            QStringLiteral("org.bluez"), QStringLiteral("/org/bluez"),
            QStringLiteral("org.bluez.AgentManager1"), QStringLiteral("UnregisterAgent"));
        call << QVariant::fromValue(QDBusObjectPath(agentPathText()));
        // Not waited for: BlueZ also drops the agent when this process leaves the bus.
        static_cast<void>(bus.send(call));
    }
    if (m_objectRegistered) {
        // QtDBus calls handleMessage() under its lock: none runs after this returns.
        bus.unregisterObject(agentPathText());
    }
    agentExists.store(false);
}

bool BluezAgent::registerAgent() {
    QDBusConnection bus = QDBusConnection::systemBus();
    if (!bus.isConnected()) {
        qCWarning(log::lcBle).noquote()
            << "Pairing agent not available (no system bus): the desktop's agent asks for the "
               "passkey."
            << bus.lastError().message();
        return false;
    }
    if (!bus.registerVirtualObject(agentPathText(), this, QDBusConnection::SingleNode)) {
        qCWarning(log::lcBle).noquote()
            << "Pairing agent not available (D-Bus path in use): the desktop's agent asks for "
               "the passkey.";
        return false;
    }
    m_objectRegistered = true;
    QDBusMessage call = QDBusMessage::createMethodCall(
        QStringLiteral("org.bluez"), QStringLiteral("/org/bluez"),
        QStringLiteral("org.bluez.AgentManager1"), QStringLiteral("RegisterAgent"));
    call << QVariant::fromValue(QDBusObjectPath(agentPathText())) << QStringLiteral("KeyboardOnly");
    const QDBusMessage reply = bus.call(call, QDBus::Block, registerTimeoutMs);
    if (reply.type() == QDBusMessage::ErrorMessage) {
        qCWarning(log::lcBle).noquote()
            << "Pairing agent not registered with BlueZ: the desktop's agent asks for the "
               "passkey."
            << reply.errorName() << reply.errorMessage();
        return false;
    }
    m_agentRegistered = true;
    qCInfo(log::lcBle).noquote() << "Pairing agent registered:" << agentPathText();
    return true;
}

QString BluezAgent::introspect(const QString& /*path*/) const {
    return QStringLiteral(
        "<interface name=\"org.bluez.Agent1\">"
        "<method name=\"Release\"/>"
        "<method name=\"RequestPinCode\"><arg type=\"o\" direction=\"in\"/>"
        "<arg type=\"s\" direction=\"out\"/></method>"
        "<method name=\"DisplayPinCode\"><arg type=\"o\" direction=\"in\"/>"
        "<arg type=\"s\" direction=\"in\"/></method>"
        "<method name=\"RequestPasskey\"><arg type=\"o\" direction=\"in\"/>"
        "<arg type=\"u\" direction=\"out\"/></method>"
        "<method name=\"DisplayPasskey\"><arg type=\"o\" direction=\"in\"/>"
        "<arg type=\"u\" direction=\"in\"/><arg type=\"q\" direction=\"in\"/></method>"
        "<method name=\"RequestConfirmation\"><arg type=\"o\" direction=\"in\"/>"
        "<arg type=\"u\" direction=\"in\"/></method>"
        "<method name=\"RequestAuthorization\"><arg type=\"o\" direction=\"in\"/></method>"
        "<method name=\"AuthorizeService\"><arg type=\"o\" direction=\"in\"/>"
        "<arg type=\"s\" direction=\"in\"/></method>"
        "<method name=\"Cancel\"/>"
        "</interface>");
}

bool BluezAgent::handleMessage(const QDBusMessage& message, const QDBusConnection& /*connection*/) {
    if (message.type() != QDBusMessage::MethodCallMessage ||
        message.interface() != agentInterface()) {
        return false; // Introspectable and the rest: QtDBus (introspect())
    }
    // Possibly on QtDBus's thread: run the handlers on the BLE thread.
    QMetaObject::invokeMethod(this, [this, message] { dispatch(message); }, Qt::QueuedConnection);
    return true;
}

void BluezAgent::dispatch(const QDBusMessage& message) {
    const QString member = message.member();
    const QList<QVariant> args = message.arguments();
    const auto device = [&args]() -> std::optional<BleDeviceId> {
        if (args.isEmpty()) {
            return std::nullopt;
        }
        return bluezDeviceId(args.front().value<QDBusObjectPath>().path().toStdString());
    };
    if (member == QStringLiteral("RequestPasskey")) {
        const std::optional<BleDeviceId> id = device();
        if (!id || !m_handlers.passkey) {
            cancelled(message);
            return;
        }
        qCInfo(log::lcBle) << "Pairing agent: passkey requested for" << toQString(*id);
        m_handlers.passkey(*id, [message](std::optional<std::uint32_t> passkey) {
            if (!passkey || *passkey > maxPasskey) {
                cancelled(message);
                return;
            }
            sendReply(message.createReply(QVariant::fromValue(static_cast<quint32>(*passkey))));
        });
        return;
    }
    if (member == QStringLiteral("Cancel")) {
        qCInfo(log::lcBle) << "Pairing agent: BlueZ cancelled the request";
        sendReply(message.createReply());
        if (m_handlers.cancel) {
            m_handlers.cancel();
        }
        return;
    }
    if (member == QStringLiteral("Release")) {
        qCInfo(log::lcBle) << "Pairing agent released by BlueZ";
        m_agentRegistered = false;
        sendReply(message.createReply());
        return;
    }
    // RequestConfirmation, RequestPinCode, DisplayPasskey (its value is not logged),
    // DisplayPinCode, RequestAuthorization, AuthorizeService.
    qCInfo(log::lcBle).noquote() << "Pairing agent: rejected" << member;
    reject(message);
}

} // namespace hwio::ble::detail
