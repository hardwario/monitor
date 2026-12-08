#include "hwio/device/session_registry.h"

#include "hwio/core/error.h"
#include "hwio/core/json.h"
#include "hwio/core/localized_text.h"
#include "hwio/core/result.h"
#include "hwio/device/ble_lock.h"
#include "hwio/device/console_file_sink.h"
#include "hwio/device/console_session.h"
#include "hwio/device/device_session.h"
#include "hwio/device/probe_lock.h"
#include "hwio/device/session_events.h"
#include "hwio/device/session_key.h"
#include "hwio/device/sticker_session.h"
#include "hwio/hw/ble/types.h"
#include "hwio/hw/jlink/jlink_library.h"
#include "hwio/hw/jlink/library_locator.h"
#include "hwio/hw/jlink/probe_enumerator.h"
#include "hwio/hw/jlink/types.h"
#include "no_probe.h"
#include "session_internal.h"

#include <QCoreApplication>
#include <QtTranslation>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <format>
#include <optional>
#include <qobject.h>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace hwio::device {

RegistryOptions RegistryOptions::defaults() {
    return RegistryOptions{.instanceRoot = jlink::JLinkLibrary::defaultInstanceRoot(),
                           .lockDirectory = ProbeLock::defaultDirectory(),
                           .consoleDirectory = ConsoleFileSink::defaultDirectory(),
                           .usbScanner = nullptr,
                           .usbSysfsRoot = "/sys",
                           .usbDevRoot = "/dev"};
}

Error refineNoProbeError(const RegistryOptions& options, const Error& error) {
    return detail::explainProbeError(
        error, false, [] { return true; },
        detail::usbRoots(options.usbSysfsRoot, options.usbDevRoot), options.usbScanner);
}

SessionRegistry::SessionRegistry(RegistryOptions options) : m_options(std::move(options)) {
    jlink::JLinkLibrary::cleanupStaleInstances(m_options.instanceRoot);
}

SessionRegistry::~SessionRegistry() {
    // close() removes the session from m_sessions.
    while (!m_sessions.empty()) {
        m_sessions.back()->close();
    }
}

Result<ProbeStatusList>
SessionRegistry::enumerateProbes(const jlink::LibraryLocation& location) const {
    auto enumeration = jlink::enumerateProbes(location, m_options.instanceRoot);
    if (!enumeration) {
        return std::unexpected(std::move(enumeration).error());
    }
    ProbeStatusList list;
    list.libraryVersion = enumeration->libraryVersion;
    for (jlink::ProbeInfo& probe : enumeration->probes) {
        ProbeStatus status;
        status.usedBySession = sessionForProbe(probe.serialNumber);
        if (status.usedBySession == nullptr) {
            status.usedByOtherProcess =
                ProbeLock::owner(probe.serialNumber, m_options.lockDirectory);
        }
        status.probe = std::move(probe);
        list.probes.push_back(std::move(status));
    }
    return list;
}

Result<std::vector<ProbeStatus>>
SessionRegistry::listProbes(const jlink::LibraryLocation& location) const {
    auto list = enumerateProbes(location);
    if (!list) {
        return std::unexpected(std::move(list).error());
    }
    return std::move(list->probes);
}

const DeviceSession* SessionRegistry::sessionForProbe(std::uint32_t serialNumber) const {
    return qobject_cast<const DeviceSession*>(sessionFor(ProbeKey{.sn = serialNumber}));
}

const ConsoleSession* SessionRegistry::sessionFor(const SessionKey& key) const {
    const auto it = std::ranges::find_if(m_sessions, [&key](const ConsoleSession* session) {
        if (const auto* probe = std::get_if<ProbeKey>(&key)) {
            const auto* device = qobject_cast<const DeviceSession*>(session);
            return device != nullptr &&
                   (device->probe().serialNumber == probe->sn ||
                    detail::SessionInternals::requestedSerial(*device) == probe->sn);
        }
        const auto* ble = std::get_if<BleKey>(&key);
        if (ble == nullptr) {
            return false; // NFC sessions are not console sessions (stickerSessionFor)
        }
        const SessionIdentity identity = session->identity();
        return identity.transport == Transport::Ble && identity.id == ble->id;
    });
    return it == m_sessions.end() ? nullptr : *it;
}

BleUse SessionRegistry::bleInUse(const ble::BleDeviceId& id) const {
    BleUse use;
    use.session = sessionFor(BleKey{.id = id});
    if (use.session == nullptr) {
        use.otherProcess = BleLock::owner(id, m_options.lockDirectory);
    }
    return use;
}

Status SessionRegistry::checkAvailable(std::optional<std::uint32_t> serialNumber) const {
    return checkAvailable(serialNumber ? std::optional<SessionKey>(ProbeKey{.sn = *serialNumber})
                                       : std::nullopt);
}

Status SessionRegistry::checkAvailable(const std::optional<SessionKey>& key) const {
    const std::size_t open = m_sessions.size() + m_stickerSessions.size();
    if (open >= maxSessions) {
        return std::unexpected(
            makeError(ErrorCode::InternalSessionLimit,
                      std::format("{} of {} sessions are open", open, maxSessions)));
    }
    if (const NfcKey* nfc = key ? std::get_if<NfcKey>(&*key) : nullptr;
        nfc != nullptr && stickerSessionFor(nfc->reader) != nullptr) {
        Error error = makeError(ErrorCode::NfcReaderInUse,
                                "the reader is used by another session of this process");
        error.message =
            QCoreApplication::translate("hwio::device",
                                        "The NFC reader %1 is already used by this application.")
                .arg(toQString(nfc->reader))
                .toStdString();
        return std::unexpected(std::move(error));
    }
    if (key && std::holds_alternative<BleKey>(*key) && sessionFor(*key) != nullptr) {
        const ble::BleDeviceId& id = std::get<BleKey>(*key).id;
        Error error = makeError(ErrorCode::BleInUseByOtherProcess,
                                "the device is used by another session of this process");
        setText(
            error, ErrorText::Message, "hwio::device",
            QT_TRANSLATE_NOOP("hwio::device", "The device %1 is already used by this application."),
            {toQString(id)});
        return std::unexpected(std::move(error));
    }
    const std::optional<std::uint32_t> serialNumber =
        key && std::holds_alternative<ProbeKey>(*key)
            ? std::optional<std::uint32_t>(std::get<ProbeKey>(*key).sn)
            : std::nullopt;
    if (serialNumber && reserved(*serialNumber)) {
        Error error =
            makeError(ErrorCode::ProbeOpenFailed,
                      std::format("J-Link {} is reserved for a firmware update by this process",
                                  *serialNumber));
        setText(
            error, ErrorText::Message, "hwio::device",
            QT_TRANSLATE_NOOP("hwio::device", "The firmware of the J-Link %1 is being updated."),
            {*serialNumber});
        return std::unexpected(std::move(error));
    }
    if (serialNumber && sessionForProbe(*serialNumber) != nullptr) {
        Error error = makeError(
            ErrorCode::ProbeOpenFailed,
            std::format("J-Link {} is used by another session of this process", *serialNumber));
        setText(
            error, ErrorText::Message, "hwio::device",
            QT_TRANSLATE_NOOP("hwio::device", "The J-Link %1 is already used by this application."),
            {*serialNumber});
        return std::unexpected(std::move(error));
    }
    return {};
}

ProbeReservation SessionRegistry::reserve(std::uint32_t serialNumber) {
    if (reserved(serialNumber) || m_reserved.size() >= maxReservations) {
        return {};
    }
    m_reserved.push_back(serialNumber);
    return {*this, serialNumber};
}

bool SessionRegistry::reserved(std::uint32_t serialNumber) const {
    return std::ranges::find(m_reserved, serialNumber) != m_reserved.end();
}

ProbeReservation::ProbeReservation(ProbeReservation&& other) noexcept
    : m_registry(std::exchange(other.m_registry, nullptr)),
      m_serialNumber(std::exchange(other.m_serialNumber, 0)) {}

ProbeReservation& ProbeReservation::operator=(ProbeReservation&& other) noexcept {
    if (this != &other) {
        release();
        m_registry = std::exchange(other.m_registry, nullptr);
        m_serialNumber = std::exchange(other.m_serialNumber, 0);
    }
    return *this;
}

void ProbeReservation::release() noexcept {
    if (m_registry != nullptr) {
        std::erase(m_registry->m_reserved, m_serialNumber);
        m_registry = nullptr;
        m_serialNumber = 0;
    }
}

void SessionRegistry::add(ConsoleSession* session) { m_sessions.push_back(session); }

const StickerSession* SessionRegistry::stickerSessionFor(std::string_view reader) const {
    const auto it =
        std::ranges::find_if(m_stickerSessions, [reader](const StickerSession* session) {
            return session->key().reader == reader;
        });
    return it == m_stickerSessions.end() ? nullptr : *it;
}

void SessionRegistry::addSticker(const StickerSession* session) {
    m_stickerSessions.push_back(session);
}

void SessionRegistry::removeSticker(const StickerSession* session) noexcept {
    std::erase(m_stickerSessions, session);
}

void SessionRegistry::remove(ConsoleSession* session) noexcept { std::erase(m_sessions, session); }

} // namespace hwio::device
