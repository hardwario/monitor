#include "linux/bluez_pair.h"

#include "hwio/core/log.h"
#include "hwio/hw/ble/types.h"

#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusError>
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QDBusPendingCall>
#include <QDBusPendingCallWatcher>
#include <QLatin1Char>
#include <QLoggingCategory>
#include <QObject>
#include <QString>
#include <QStringLiteral>
#include <QVariant>
#include <QtCore/qnamespace.h>
#include <QtLogging>

#include <chrono>
#include <format>
#include <functional>
#include <optional>
#include <string>
#include <utility>

namespace hwio::ble::detail {

namespace {

QString bluezService() { return QStringLiteral("org.bluez"); }

std::string errorText(const QDBusError& error) {
    return std::format("{}: {}", error.name().toStdString(), error.message().toStdString());
}

int timeoutMs(std::chrono::milliseconds timeout) { return static_cast<int>(timeout.count()); }

} // namespace

PairReply classifyPairReply(QDBusError::ErrorType type, const QString& name) {
    if (type == QDBusError::NoError || name == QStringLiteral("org.bluez.Error.AlreadyExists")) {
        return PairReply::Paired;
    }
    if (type == QDBusError::NoReply || type == QDBusError::Timeout ||
        type == QDBusError::TimedOut) {
        return PairReply::TimedOut;
    }
    // org.bluez.Error.AuthenticationFailed, AuthenticationCanceled, AuthenticationRejected,
    // AuthenticationTimeout, and every other error (InProgress, Failed, UnknownObject, ...).
    return PairReply::Failed;
}

std::optional<QString> bluezAdapterPath(const BluezObjects& objects,
                                        const QString& adapterAddress) {
    const QString adapterInterface = QStringLiteral("org.bluez.Adapter1");
    // QMap: ordered by path, so the first match is the first adapter by path.
    for (auto it = objects.constBegin(); it != objects.constEnd(); ++it) {
        const auto adapter = it.value().constFind(adapterInterface);
        if (adapter == it.value().constEnd()) {
            continue;
        }
        if (adapterAddress.isEmpty() ||
            adapter->value(QStringLiteral("Address"))
                    .toString()
                    .compare(adapterAddress, Qt::CaseInsensitive) == 0) {
            return it.key().path();
        }
    }
    return std::nullopt;
}

QString bluezDevicePath(const QString& adapterPath, const BleDeviceId& device) {
    if (!isDeviceId(device)) {
        return {};
    }
    QString node = QString::fromStdString(canonicalDeviceId(device));
    node.replace(QLatin1Char(':'), QLatin1Char('_'));
    return adapterPath + QStringLiteral("/dev_") + node;
}

BluezPairing::BluezPairing(QObject* parent) : QObject(parent) {}

// The watchers (children) go with this object: their pending replies are dropped.
BluezPairing::~BluezPairing() = default;

void BluezPairing::watch(const QDBusPendingCall& call,
                         std::function<void(const QDBusPendingCall& finished)> handler) {
    // Qt parent ownership: the watcher is a child of this object and deletes itself (deleteLater)
    // after its one finished signal; destroying this object deletes the ones still pending.
    auto* watcher = new QDBusPendingCallWatcher( // NOLINT(cppcoreguidelines-owning-memory)
        call, this);
    QObject::connect(watcher, &QDBusPendingCallWatcher::finished, this,
                     [handler = std::move(handler)](QDBusPendingCallWatcher* finished) {
                         finished->deleteLater();
                         handler(*finished);
                     });
}

void BluezPairing::start(const QString& adapterAddress, const BleDeviceId& device,
                         std::chrono::milliseconds timeout, Done done) {
    QDBusConnection bus = QDBusConnection::systemBus();
    const QDBusMessage call = QDBusMessage::createMethodCall(
        bluezService(), QStringLiteral("/"), QStringLiteral("org.freedesktop.DBus.ObjectManager"),
        QStringLiteral("GetManagedObjects"));
    // On a disconnected bus the call finishes with an error, reported from the event loop too.
    watch(bus.asyncCall(call, timeoutMs(lookupTimeout)),
          [this, adapterAddress, device, timeout,
           done = std::move(done)](const QDBusPendingCall& finished) mutable {
              const QDBusMessage reply = finished.reply();
              if (reply.type() != QDBusMessage::ReplyMessage || reply.arguments().isEmpty()) {
                  done(Result{.reply = PairReply::NotStarted,
                              .detail =
                                  "BlueZ objects not available: " + errorText(finished.error())});
                  return;
              }
              BluezObjects objects;
              reply.arguments().constFirst().value<QDBusArgument>() >> objects;
              const std::optional<QString> adapterPath = bluezAdapterPath(objects, adapterAddress);
              if (!adapterPath) {
                  done(Result{.reply = PairReply::NotStarted,
                              .detail = std::format("no BlueZ adapter with address '{}'",
                                                    adapterAddress.toStdString())});
                  return;
              }
              const QString devicePath = bluezDevicePath(*adapterPath, device);
              const auto object = objects.constFind(QDBusObjectPath(devicePath));
              if (devicePath.isEmpty() || object == objects.constEnd() ||
                  !object->contains(QStringLiteral("org.bluez.Device1"))) {
                  done(Result{.reply = PairReply::NotStarted,
                              .detail = std::format("BlueZ does not know {} on {}", device,
                                                    adapterPath->toStdString())});
                  return;
              }
              pair(devicePath, timeout, std::move(done));
          });
}

void BluezPairing::pair(const QString& devicePath, std::chrono::milliseconds timeout, Done done) {
    qCInfo(log::lcBle).noquote() << "Pairing through BlueZ:" << devicePath << "(timeout"
                                 << timeout.count() << "ms)";
    const QDBusMessage call = QDBusMessage::createMethodCall(
        bluezService(), devicePath, QStringLiteral("org.bluez.Device1"), QStringLiteral("Pair"));
    watch(QDBusConnection::systemBus().asyncCall(call, timeoutMs(timeout)),
          [done = std::move(done)](const QDBusPendingCall& finished) {
              const QDBusError error = finished.error();
              const PairReply reply = classifyPairReply(error.type(), error.name());
              done(Result{.reply = reply,
                          .detail = error.isValid() ? errorText(error) : std::string()});
          });
}

} // namespace hwio::ble::detail
