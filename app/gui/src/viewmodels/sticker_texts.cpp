#include "viewmodels/sticker_texts.h"

#include "hwio/sticker/proto/messages.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QLatin1Char>
#include <QLocale>
#include <QString>
#include <QStringList>
#include <QStringLiteral>
#include <QTimeZone>
#include <QVariantList>
#include <QVariantMap>
#include <QtContainerFwd>
#include <QtCore/qttranslation.h>
#include <QtTypes>

#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <span>

namespace hwio::gui::sticker_texts {

namespace {

QString translated(const char* source) {
    return QCoreApplication::translate("hwio::gui::StickerTexts", source);
}

QVariantMap row(const QString& label, const QString& value) {
    return {{QStringLiteral("label"), label}, {QStringLiteral("value"), value}};
}

struct Flag {
    unsigned bit;
    const char* id;
    const char* text;
    bool warning;
};

// Info.device_status bits (Manager docs/mailbox.md §6.4, FW >= 1.5; as `hwio sticker info`).
constexpr std::array<Flag, 15> flags{{
    {.bit = 0,
     .id = "alarm",
     .text = QT_TRANSLATE_NOOP("hwio::gui::StickerTexts", "Alarm"),
     .warning = true},
    {.bit = 1,
     .id = "alarm-threshold",
     .text = QT_TRANSLATE_NOOP("hwio::gui::StickerTexts", "Threshold alarm"),
     .warning = true},
    {.bit = 2,
     .id = "alarm-state",
     .text = QT_TRANSLATE_NOOP("hwio::gui::StickerTexts", "State alarm"),
     .warning = true},
    {.bit = 3,
     .id = "alarm-rate",
     .text = QT_TRANSLATE_NOOP("hwio::gui::StickerTexts", "Rate alarm"),
     .warning = true},
    {.bit = 4,
     .id = "alarm-no-data",
     .text = QT_TRANSLATE_NOOP("hwio::gui::StickerTexts", "No-data alarm"),
     .warning = true},
    {.bit = 5,
     .id = "alarm-low-battery",
     .text = QT_TRANSLATE_NOOP("hwio::gui::StickerTexts", "Low battery"),
     .warning = true},
    {.bit = 8,
     .id = "radio-off",
     .text = QT_TRANSLATE_NOOP("hwio::gui::StickerTexts", "Radio off"),
     .warning = false},
    {.bit = 9,
     .id = "lrw-disabled",
     .text = QT_TRANSLATE_NOOP("hwio::gui::StickerTexts", "LoRaWAN disabled"),
     .warning = false},
    {.bit = 10,
     .id = "radio-link-down",
     .text = QT_TRANSLATE_NOOP("hwio::gui::StickerTexts", "Radio link down"),
     .warning = true},
    {.bit = 12,
     .id = "nfc-down",
     .text = QT_TRANSLATE_NOOP("hwio::gui::StickerTexts", "NFC fault"),
     .warning = true},
    {.bit = 13,
     .id = "mailbox-down",
     .text = QT_TRANSLATE_NOOP("hwio::gui::StickerTexts", "Mailbox fault"),
     .warning = true},
    {.bit = 14,
     .id = "i2c-wedged",
     .text = QT_TRANSLATE_NOOP("hwio::gui::StickerTexts", "Sensor bus fault"),
     .warning = true},
    {.bit = 15,
     .id = "history-down",
     .text = QT_TRANSLATE_NOOP("hwio::gui::StickerTexts", "History fault"),
     .warning = true},
    {.bit = 16,
     .id = "time-unsynced",
     .text = QT_TRANSLATE_NOOP("hwio::gui::StickerTexts", "Time not set"),
     .warning = true},
    {.bit = 17,
     .id = "claim-active",
     .text = QT_TRANSLATE_NOOP("hwio::gui::StickerTexts", "Open for claiming"),
     .warning = false},
}};

constexpr unsigned claimActiveBit = 17;

// How a scalar is shown.
enum class Unit : std::uint8_t {
    Count,      // the number
    Volts50,    // raw / 50 -> V
    Celsius100, // raw / 100 -> °C
    Humidity2,  // raw / 2 -> %RH
    Pressure10, // raw / 10 -> hPa
    Altitude10, // raw / 10 -> m
    Lux2,       // raw * 2 -> lx
    Millivolts, // mV
    Dbm,
    Db,
    Seconds,
    Milliseconds,
    UnixTime,
    Hex32,
};

struct Field {
    std::uint32_t number;
    const char* label;
    Unit unit;
};

// Telemetry fields (proto::telemetryFields()).
constexpr std::array<Field, 20> telemetryTable{{
    {.number = 1,
     .label = QT_TRANSLATE_NOOP("hwio::gui::StickerTexts", "Supply voltage"),
     .unit = Unit::Volts50},
    {.number = 2,
     .label = QT_TRANSLATE_NOOP("hwio::gui::StickerTexts", "System flags"),
     .unit = Unit::Hex32},
    {.number = 3,
     .label = QT_TRANSLATE_NOOP("hwio::gui::StickerTexts", "Temperature"),
     .unit = Unit::Celsius100},
    {.number = 4,
     .label = QT_TRANSLATE_NOOP("hwio::gui::StickerTexts", "Humidity"),
     .unit = Unit::Humidity2},
    {.number = 5,
     .label = QT_TRANSLATE_NOOP("hwio::gui::StickerTexts", "Pressure"),
     .unit = Unit::Pressure10},
    {.number = 6,
     .label = QT_TRANSLATE_NOOP("hwio::gui::StickerTexts", "Altitude"),
     .unit = Unit::Altitude10},
    {.number = 7,
     .label = QT_TRANSLATE_NOOP("hwio::gui::StickerTexts", "Illuminance"),
     .unit = Unit::Lux2},
    {.number = 8,
     .label = QT_TRANSLATE_NOOP("hwio::gui::StickerTexts", "Orientation"),
     .unit = Unit::Count},
    {.number = 9,
     .label = QT_TRANSLATE_NOOP("hwio::gui::StickerTexts", "Motion count"),
     .unit = Unit::Count},
    {.number = 18,
     .label = QT_TRANSLATE_NOOP("hwio::gui::StickerTexts", "Hall left count"),
     .unit = Unit::Count},
    {.number = 19,
     .label = QT_TRANSLATE_NOOP("hwio::gui::StickerTexts", "Hall left flags"),
     .unit = Unit::Hex32},
    {.number = 20,
     .label = QT_TRANSLATE_NOOP("hwio::gui::StickerTexts", "Hall right count"),
     .unit = Unit::Count},
    {.number = 21,
     .label = QT_TRANSLATE_NOOP("hwio::gui::StickerTexts", "Hall right flags"),
     .unit = Unit::Hex32},
    {.number = 22,
     .label = QT_TRANSLATE_NOOP("hwio::gui::StickerTexts", "Input A count"),
     .unit = Unit::Count},
    {.number = 23,
     .label = QT_TRANSLATE_NOOP("hwio::gui::StickerTexts", "Input A flags"),
     .unit = Unit::Hex32},
    {.number = 24,
     .label = QT_TRANSLATE_NOOP("hwio::gui::StickerTexts", "Input B count"),
     .unit = Unit::Count},
    {.number = 25,
     .label = QT_TRANSLATE_NOOP("hwio::gui::StickerTexts", "Input B flags"),
     .unit = Unit::Hex32},
    {.number = 26,
     .label = QT_TRANSLATE_NOOP("hwio::gui::StickerTexts", "Accelerometer motion count"),
     .unit = Unit::Count},
    {.number = 30,
     .label = QT_TRANSLATE_NOOP("hwio::gui::StickerTexts", "Input A voltage"),
     .unit = Unit::Millivolts},
    {.number = 31,
     .label = QT_TRANSLATE_NOOP("hwio::gui::StickerTexts", "Input B voltage"),
     .unit = Unit::Millivolts},
}};

// RadioState fields (proto::radioStateFields()).
constexpr std::array<Field, 25> radioTable{{
    {.number = 1,
     .label = QT_TRANSLATE_NOOP("hwio::gui::StickerTexts", "Join state"),
     .unit = Unit::Count},
    {.number = 2,
     .label = QT_TRANSLATE_NOOP("hwio::gui::StickerTexts", "Spreading factor"),
     .unit = Unit::Count},
    {.number = 3,
     .label = QT_TRANSLATE_NOOP("hwio::gui::StickerTexts", "Data rate"),
     .unit = Unit::Count},
    {.number = 4,
     .label = QT_TRANSLATE_NOOP("hwio::gui::StickerTexts", "Transmit power"),
     .unit = Unit::Dbm},
    {.number = 5,
     .label = QT_TRANSLATE_NOOP("hwio::gui::StickerTexts", "Downlink RSSI"),
     .unit = Unit::Dbm},
    {.number = 6,
     .label = QT_TRANSLATE_NOOP("hwio::gui::StickerTexts", "Downlink SNR"),
     .unit = Unit::Db},
    {.number = 7,
     .label = QT_TRANSLATE_NOOP("hwio::gui::StickerTexts", "Last downlink"),
     .unit = Unit::Seconds},
    {.number = 8,
     .label = QT_TRANSLATE_NOOP("hwio::gui::StickerTexts", "Last downlink time"),
     .unit = Unit::UnixTime},
    {.number = 9,
     .label = QT_TRANSLATE_NOOP("hwio::gui::StickerTexts", "Link check RSSI"),
     .unit = Unit::Dbm},
    {.number = 10,
     .label = QT_TRANSLATE_NOOP("hwio::gui::StickerTexts", "Link check SNR"),
     .unit = Unit::Db},
    {.number = 11,
     .label = QT_TRANSLATE_NOOP("hwio::gui::StickerTexts", "Link check margin"),
     .unit = Unit::Db},
    {.number = 12,
     .label = QT_TRANSLATE_NOOP("hwio::gui::StickerTexts", "Gateways"),
     .unit = Unit::Count},
    {.number = 13,
     .label = QT_TRANSLATE_NOOP("hwio::gui::StickerTexts", "Device address"),
     .unit = Unit::Hex32},
    {.number = 14,
     .label = QT_TRANSLATE_NOOP("hwio::gui::StickerTexts", "Uplink frame counter"),
     .unit = Unit::Count},
    {.number = 15,
     .label = QT_TRANSLATE_NOOP("hwio::gui::StickerTexts", "Failures in a row"),
     .unit = Unit::Count},
    {.number = 16,
     .label = QT_TRANSLATE_NOOP("hwio::gui::StickerTexts", "Join attempts"),
     .unit = Unit::Count},
    {.number = 17,
     .label = QT_TRANSLATE_NOOP("hwio::gui::StickerTexts", "Blocked by duty cycle"),
     .unit = Unit::Seconds},
    {.number = 18,
     .label = QT_TRANSLATE_NOOP("hwio::gui::StickerTexts", "Airtime in the last hour"),
     .unit = Unit::Milliseconds},
    {.number = 19,
     .label = QT_TRANSLATE_NOOP("hwio::gui::StickerTexts", "Radio uptime"),
     .unit = Unit::Seconds},
    {.number = 20,
     .label = QT_TRANSLATE_NOOP("hwio::gui::StickerTexts", "Transmissions"),
     .unit = Unit::Count},
    {.number = 21,
     .label = QT_TRANSLATE_NOOP("hwio::gui::StickerTexts", "Receptions"),
     .unit = Unit::Count},
    {.number = 22,
     .label = QT_TRANSLATE_NOOP("hwio::gui::StickerTexts", "Retries"),
     .unit = Unit::Count},
    {.number = 23,
     .label = QT_TRANSLATE_NOOP("hwio::gui::StickerTexts", "Failed transmissions"),
     .unit = Unit::Count},
    {.number = 24,
     .label = QT_TRANSLATE_NOOP("hwio::gui::StickerTexts", "Transmit errors"),
     .unit = Unit::Count},
    {.number = 25,
     .label = QT_TRANSLATE_NOOP("hwio::gui::StickerTexts", "Joins"),
     .unit = Unit::Count},
}};

QString decimal(std::int64_t raw, int divisor, int decimals) {
    return QLocale().toString(static_cast<double>(raw) / divisor, 'f', decimals);
}

QString valueText(std::int64_t raw, Unit unit) {
    switch (unit) {
    case Unit::Count:
        return QLocale().toString(static_cast<qlonglong>(raw));
    case Unit::Volts50:
        return decimal(raw, 50, 2) + QStringLiteral(" V");
    case Unit::Celsius100:
        return decimal(raw, 100, 1) + QStringLiteral(" °C");
    case Unit::Humidity2:
        return decimal(raw, 2, 1) + QStringLiteral(" %");
    case Unit::Pressure10:
        return decimal(raw, 10, 1) + QStringLiteral(" hPa");
    case Unit::Altitude10:
        return decimal(raw, 10, 1) + QStringLiteral(" m");
    case Unit::Lux2:
        return QLocale().toString(static_cast<qlonglong>(raw) * 2) + QStringLiteral(" lx");
    case Unit::Millivolts:
        return QLocale().toString(static_cast<qlonglong>(raw)) + QStringLiteral(" mV");
    case Unit::Dbm:
        return QLocale().toString(static_cast<qlonglong>(raw)) + QStringLiteral(" dBm");
    case Unit::Db:
        return QLocale().toString(static_cast<qlonglong>(raw)) + QStringLiteral(" dB");
    case Unit::Seconds:
        return durationText(raw < 0 ? 0 : static_cast<std::uint64_t>(raw));
    case Unit::Milliseconds:
        return QLocale().toString(static_cast<qlonglong>(raw)) + QStringLiteral(" ms");
    case Unit::UnixTime:
        return raw <= 0 ? QStringLiteral("–") : utcText(static_cast<std::uint32_t>(raw));
    case Unit::Hex32:
        return QStringLiteral("0x%1").arg(static_cast<quint32>(raw), 8, 16, QLatin1Char('0'));
    }
    return {};
}

template <std::size_t N>
QVariantList rowsOf(const std::array<Field, N>& table,
                    const std::map<std::uint32_t, std::int64_t>& values) {
    QVariantList rows;
    for (const Field& field : table) {
        if (const auto it = values.find(field.number); it != values.end()) {
            rows.append(row(translated(field.label), valueText(it->second, field.unit)));
        }
    }
    return rows;
}

} // namespace

QVariantList statusFlags(std::uint32_t status) {
    QVariantList list;
    for (const Flag& flag : flags) {
        if ((status & (1U << flag.bit)) != 0) {
            list.append(QVariantMap{{QStringLiteral("id"), QString::fromLatin1(flag.id)},
                                    {QStringLiteral("text"), translated(flag.text)},
                                    {QStringLiteral("warning"), flag.warning}});
        }
    }
    return list;
}

bool claimActive(std::uint32_t status) noexcept { return (status & (1U << claimActiveBit)) != 0; }

QVariantList telemetryRows(const sticker::proto::Telemetry& telemetry) {
    QVariantList rows = rowsOf(telemetryTable, telemetry.scalars);
    for (const sticker::proto::SensorReading& reading : telemetry.w1Sensors) {
        QStringList values;
        for (const std::int32_t value : reading.values) {
            values.append(QLocale().toString(value));
        }
        rows.append(row(QCoreApplication::translate("hwio::gui::StickerTexts", "1-Wire sensor %1")
                            .arg(reading.slot),
                        values.join(QStringLiteral(", "))));
    }
    return rows;
}

QVariantList radioRows(const sticker::proto::RadioState& state) {
    return rowsOf(radioTable, state.fields);
}

QString firmwareText(const sticker::proto::BasicInfo& basic) {
    return QStringLiteral("%1.%2.%3").arg(basic.fwMajor).arg(basic.fwMinor).arg(basic.fwPatch);
}

QString hexText(std::span<const std::byte> bytes) {
    QString text;
    text.reserve(static_cast<qsizetype>(bytes.size()) * 2);
    for (const std::byte b : bytes) {
        text += QStringLiteral("%1").arg(std::to_integer<unsigned>(b), 2, 16, QLatin1Char('0'));
    }
    return text;
}

QString voltsText(std::uint32_t millivolts) {
    return QLocale().toString(static_cast<double>(millivolts) / 1000.0, 'f', 2) +
           QStringLiteral(" V");
}

QString durationText(std::uint64_t seconds) {
    constexpr std::uint64_t minute = 60;
    constexpr std::uint64_t hour = 60 * minute;
    constexpr std::uint64_t day = 24 * hour;
    if (seconds >= day) {
        return QCoreApplication::translate("hwio::gui::StickerTexts", "%1 d %2 h")
            .arg(seconds / day)
            .arg((seconds % day) / hour);
    }
    if (seconds >= hour) {
        return QCoreApplication::translate("hwio::gui::StickerTexts", "%1 h %2 min")
            .arg(seconds / hour)
            .arg((seconds % hour) / minute);
    }
    if (seconds >= minute) {
        return QCoreApplication::translate("hwio::gui::StickerTexts", "%1 min %2 s")
            .arg(seconds / minute)
            .arg(seconds % minute);
    }
    return QCoreApplication::translate("hwio::gui::StickerTexts", "%1 s").arg(seconds);
}

QString utcText(std::uint32_t unixTime) {
    return QDateTime::fromSecsSinceEpoch(unixTime, QTimeZone::UTC)
               .toString(QStringLiteral("yyyy-MM-dd HH:mm:ss")) +
           QStringLiteral(" UTC");
}

} // namespace hwio::gui::sticker_texts
