#include "hwio/hw/ble/types.h"

#include "hwio/core/error.h"

#include <QBluetoothAddress>
#include <QString>
#include <QUuid>
#include <QtTypes>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace hwio::ble {

std::optional<Error> adapterError(const AdapterInfo& adapter) {
    switch (adapter.state) {
    case AdapterState::Ready:
    case AdapterState::PermissionUndetermined:
        return std::nullopt;
    case AdapterState::NotFound:
        return makeError(ErrorCode::BleAdapterNotFound);
    case AdapterState::PoweredOff:
        return makeError(ErrorCode::BleAdapterOff, adapter.name);
    case AdapterState::PermissionDenied:
        return makeError(ErrorCode::BlePermissionDenied);
    case AdapterState::StackUnavailable:
        return makeError(ErrorCode::BleStackUnavailable);
    }
    return makeError(ErrorCode::BleAdapterNotFound);
}

BleDeviceId canonicalDeviceId(std::string_view id) {
    const QString text = QString::fromUtf8(id.data(), static_cast<qsizetype>(id.size())).trimmed();
    if (const QBluetoothAddress address(text); !address.isNull()) {
        return address.toString().toUpper().toStdString();
    }
    if (const QUuid uuid = QUuid::fromString(text); !uuid.isNull()) {
        return uuid.toString(QUuid::WithoutBraces).toStdString();
    }
    return text.toStdString();
}

bool isDeviceId(std::string_view id) {
    const QString text = QString::fromUtf8(id.data(), static_cast<qsizetype>(id.size())).trimmed();
    return !QBluetoothAddress(text).isNull() || !QUuid::fromString(text).isNull();
}

bool sameDeviceId(std::string_view a, std::string_view b) {
    return a.size() == b.size() && toLowerAscii(a) == toLowerAscii(b);
}

std::optional<std::uint32_t> parsePasskey(std::string_view text) {
    while (!text.empty() && (text.front() == ' ' || text.front() == '\t')) {
        text.remove_prefix(1);
    }
    while (!text.empty() && (text.back() == ' ' || text.back() == '\t' || text.back() == '\r' ||
                             text.back() == '\n')) {
        text.remove_suffix(1);
    }
    constexpr std::size_t maxDigits = 6;
    if (text.empty() || text.size() > maxDigits) {
        return std::nullopt;
    }
    std::uint32_t value = 0;
    for (const char c : text) {
        if (c < '0' || c > '9') {
            return std::nullopt;
        }
        value = (value * 10U) + static_cast<std::uint32_t>(c - '0');
    }
    return value; // <= 999999 (six digits)
}

std::string toLowerAscii(std::string_view text) {
    std::string lower(text);
    for (char& c : lower) {
        if (c >= 'A' && c <= 'Z') {
            c = static_cast<char>(c - 'A' + 'a');
        }
    }
    return lower;
}

} // namespace hwio::ble
