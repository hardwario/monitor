#include "viewmodels/sticker_config_texts.h"

#include "hwio/sticker/config_schema.h"
#include "hwio/sticker/formats/alarm_rules.h"
#include "hwio/sticker/formats/history.h"

#include <QCoreApplication>
#include <QLocale>
#include <QString>
#include <QStringLiteral>
#include <QtCore/qttranslation.h>
#include <QtTypes>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

namespace hwio::gui::sticker_config_texts {

namespace {

constexpr const char* context = "hwio::gui::StickerConfigTexts";

QString translated(const char* source) { return QCoreApplication::translate(context, source); }

QString utf8(std::string_view text) {
    return QString::fromUtf8(text.data(), static_cast<qsizetype>(text.size()));
}

struct Text {
    std::string_view key;
    const char* text;
};

// clang-format off
constexpr std::array settingLabels{
    Text{.key = "calibration", .text = QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Calibration mode")},
    Text{.key = "interval_sample", .text = QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Sample interval")},
    Text{.key = "interval_report", .text = QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Report interval")},
    Text{.key = "history_enable", .text = QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Record history")},
    Text{.key = "history_channels", .text = QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Recorded values")},
    Text{.key = "battery_level", .text = QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Low-battery alarm threshold")},
    Text{.key = "vendor_reset_allow", .text = QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Allow vendor reset")},
    Text{.key = "interval_announce", .text = QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Announce interval")},
    Text{.key = "alarm_limit", .text = QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Minimum time between alarm messages")},
    Text{.key = "lrw_region", .text = QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Region")},
    Text{.key = "radio_mode", .text = QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Radio mode")},
    Text{.key = "lrw_sub_band", .text = QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Sub-band")},
    Text{.key = "lrw_network", .text = QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Network")},
    Text{.key = "lrw_adr", .text = QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Adaptive data rate (ADR)")},
    Text{.key = "lrw_activation", .text = QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Activation")},
    Text{.key = "radio_deveui", .text = QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "DevEUI")},
    Text{.key = "lrw_joineui", .text = QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "JoinEUI")},
    Text{.key = "lrw_nwkkey", .text = QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "NwkKey")},
    Text{.key = "radio_appkey", .text = QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "AppKey")},
    Text{.key = "lrw_devaddr", .text = QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "DevAddr")},
    Text{.key = "lrw_nwkskey", .text = QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "NwkSKey")},
    Text{.key = "lrw_appskey", .text = QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "AppSKey")},
    Text{.key = "lrw_datarate", .text = QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Data rate")},
    Text{.key = "radio_link_check_interval", .text = QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Link check every N reports")},
    Text{.key = "radio_link_check_fail_rejoin", .text = QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Failed link checks before rejoin")},
    Text{.key = "cap_hall_left", .text = QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Hall sensor left")},
    Text{.key = "cap_hall_right", .text = QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Hall sensor right")},
    Text{.key = "cap_light_sensor", .text = QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Light sensor")},
    Text{.key = "cap_barometer", .text = QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Barometer")},
    Text{.key = "cap_sht", .text = QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Temperature and humidity sensor")},
    Text{.key = "cap_w1_sensors", .text = QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "1-Wire sensors")},
    Text{.key = "cap_accelerometer", .text = QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Accelerometer")},
    Text{.key = "cap_gpio_mode", .text = QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "GPIO pins")},
    Text{.key = "cap_gpio_input_a", .text = QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Input A")},
    Text{.key = "cap_gpio_input_b", .text = QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Input B")},
    Text{.key = "alarm_buzzer_mode", .text = QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Buzzer on alarm")},
    Text{.key = "radio_alarm_ack", .text = QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Confirmed alarm messages")},
    Text{.key = "accel_motion_sensitivity", .text = QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Motion sensitivity")},
    Text{.key = "sensor1_rom", .text = QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "1-Wire slot 1 ROM")},
    Text{.key = "sensor1_type", .text = QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "1-Wire slot 1 sensor")},
    Text{.key = "sensor2_rom", .text = QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "1-Wire slot 2 ROM")},
    Text{.key = "sensor2_type", .text = QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "1-Wire slot 2 sensor")},
    Text{.key = "sensor3_rom", .text = QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "1-Wire slot 3 ROM")},
    Text{.key = "sensor3_type", .text = QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "1-Wire slot 3 sensor")},
    Text{.key = "sensor4_rom", .text = QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "1-Wire slot 4 ROM")},
    Text{.key = "sensor4_type", .text = QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "1-Wire slot 4 sensor")},
    Text{.key = "hall_left_counter", .text = QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Count hall left pulses")},
    Text{.key = "hall_right_counter", .text = QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Count hall right pulses")},
    Text{.key = "input_a_counter", .text = QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Count input A pulses")},
    Text{.key = "input_b_counter", .text = QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Count input B pulses")},
};

constexpr std::array settingUnits{
    Text{.key = "interval_sample", .text = QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "s")},
    Text{.key = "interval_report", .text = QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "s")},
    Text{.key = "battery_level", .text = QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "mV")},
    Text{.key = "interval_announce", .text = QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "h")},
    Text{.key = "alarm_limit", .text = QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "s")},
};

constexpr std::array enumTexts{
    Text{.key = "OFF", .text = QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Off")},
    Text{.key = "LORAWAN", .text = QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "LoRaWAN")},
    Text{.key = "P2P", .text = QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "P2P")},
    Text{.key = "PUBLIC", .text = QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Public")},
    Text{.key = "PRIVATE", .text = QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Private")},
    Text{.key = "AUTO", .text = QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Automatic")},
    Text{.key = "LORA", .text = QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "LoRa")},
    Text{.key = "LOW", .text = QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Low")},
    Text{.key = "MEDIUM", .text = QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Medium")},
    Text{.key = "HIGH", .text = QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "High")},
    Text{.key = "NONE", .text = QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Not used")},
    Text{.key = "INPUTS", .text = QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Inputs A and B")},
    Text{.key = "PIR", .text = QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "PIR motion sensor")},
    Text{.key = "BUZZER", .text = QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Buzzer")},
    Text{.key = "DISABLED", .text = QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Not used")},
    Text{.key = "DIGITAL", .text = QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Digital")},
    Text{.key = "ANALOG", .text = QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Analog (0–24 V)")},
    Text{.key = "PULSE", .text = QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Pulse counter")},
    Text{.key = "ONCE", .text = QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Once")},
    Text{.key = "SLOW", .text = QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Repeat every 120 s")},
    Text{.key = "NORMAL", .text = QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Repeat every 30 s")},
    Text{.key = "FAST", .text = QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Repeat every 10 s")},
    Text{.key = "CONTINUOUS", .text = QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Continuous")},
    Text{.key = "RESERVED_6", .text = QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Reserved (as every 30 s)")},
    Text{.key = "RESERVED_7", .text = QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Reserved (as every 30 s)")},
};

// Registry channel labels: "<type>.<channel>".
constexpr std::array channelTexts{
    Text{.key = "motherboard.temperature", .text = QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Temperature (SHT4x)")},
    Text{.key = "motherboard.humidity", .text = QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Relative humidity (SHT4x)")},
    Text{.key = "motherboard.pressure", .text = QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Pressure (MPL3115A2)")},
    Text{.key = "motherboard.illuminance", .text = QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Illuminance (OPT3001)")},
    Text{.key = "motherboard.temperature-baro", .text = QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Temperature (MPL3115A2)")},
    Text{.key = "motherboard.hall-left-state", .text = QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Hall left — state")},
    Text{.key = "motherboard.hall-left-count", .text = QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Hall left — pulse count")},
    Text{.key = "motherboard.hall-right-state", .text = QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Hall right — state")},
    Text{.key = "motherboard.hall-right-count", .text = QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Hall right — pulse count")},
    Text{.key = "motherboard.input-a-state", .text = QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Input A — state")},
    Text{.key = "motherboard.input-a-count", .text = QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Input A — pulse count")},
    Text{.key = "motherboard.input-a-voltage", .text = QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Input A — voltage")},
    Text{.key = "motherboard.input-b-state", .text = QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Input B — state")},
    Text{.key = "motherboard.input-b-count", .text = QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Input B — pulse count")},
    Text{.key = "motherboard.input-b-voltage", .text = QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Input B — voltage")},
    Text{.key = "motherboard.pir-motion", .text = QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "PIR — motion")},
    Text{.key = "motherboard.pir-count", .text = QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "PIR — motion count")},
    Text{.key = "motherboard.accel-motion", .text = QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Accelerometer — motion")},
    Text{.key = "motherboard.accel-count", .text = QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Accelerometer — motion count")},
    Text{.key = "motherboard.accel-orientation", .text = QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Accelerometer — orientation")},
    Text{.key = "motherboard.battery-voltage", .text = QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Battery voltage")},
    Text{.key = "motherboard.altitude", .text = QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Altitude (MPL3115A2)")},
    Text{.key = "dallas.temperature", .text = QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Temperature")},
    Text{.key = "machine-probe.temperature", .text = QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Temperature (SHT)")},
    Text{.key = "machine-probe.humidity", .text = QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Relative humidity (SHT)")},
    Text{.key = "machine-probe.temperature-aux", .text = QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Temperature (TMP112)")},
    Text{.key = "machine-probe.illuminance", .text = QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Illuminance (OPT3001)")},
    Text{.key = "machine-probe.magnetic-field", .text = QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Magnetic field (Si7210)")},
    Text{.key = "machine-probe.tilt", .text = QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Tilt alert (LIS2DH12)")},
    Text{.key = "machine-probe.accel-x", .text = QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Acceleration X (LIS2DH12)")},
    Text{.key = "machine-probe.accel-y", .text = QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Acceleration Y (LIS2DH12)")},
    Text{.key = "machine-probe.accel-z", .text = QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Acceleration Z (LIS2DH12)")},
};
// clang-format on

template <std::size_t N> const char* find(const std::array<Text, N>& table, std::string_view key) {
    const auto it = std::ranges::find(table, key, &Text::key);
    return it == table.end() ? nullptr : it->text;
}

} // namespace

QString settingLabel(const sticker::Setting& setting) {
    const char* text = find(settingLabels, setting.name);
    return text != nullptr ? translated(text) : utf8(setting.name);
}

QString settingUnit(const sticker::Setting& setting) {
    const char* text = find(settingUnits, setting.name);
    return text != nullptr ? translated(text) : QString();
}

QString enumValueText(const sticker::EnumValue& value) {
    const char* text = find(enumTexts, value.name);
    return text != nullptr ? translated(text) : utf8(value.name);
}

QString sensorTypeText(std::uint32_t typeId) {
    switch (typeId) {
    case sticker::formats::sensorTypeNone:
        return translated(QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "None"));
    case sticker::formats::sensorTypeMotherboard:
        return translated(QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Built-in sensors"));
    case 2:
        return translated(
            QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "DS18B20 thermometer"));
    case 3:
        return translated(QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Machine probe"));
    default:
        return QCoreApplication::translate(context, "Sensor type %1").arg(typeId);
    }
}

QString channelText(const sticker::formats::SensorTypeInfo& type,
                    const sticker::formats::SensorChannelInfo& channel) {
    const std::string key = std::string(type.name) + "." + std::string(channel.name);
    const char* text = find(channelTexts, key);
    return text != nullptr ? translated(text) : utf8(channel.label);
}

QString slotText(std::uint32_t slot, std::uint32_t typeId) {
    if (slot == sticker::formats::alarmSlotMotherboard) {
        return sensorTypeText(sticker::formats::sensorTypeMotherboard);
    }
    return QCoreApplication::translate(context, "1-Wire slot %1 · %2")
        .arg(slot)
        .arg(sensorTypeText(typeId));
}

QString unitText(std::string_view registryUnit) {
    return utf8(sticker::formats::unitSymbol(registryUnit));
}

QString kindText(sticker::formats::ChannelKind kind) {
    using sticker::formats::ChannelKind;
    switch (kind) {
    case ChannelKind::Threshold:
        return translated(
            QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Threshold (a value band)"));
    case ChannelKind::State:
        return translated(QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "State (0 or 1)"));
    case ChannelKind::Rate:
        return translated(
            QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Rate (a count increase)"));
    case ChannelKind::None:
        break;
    }
    return {};
}

QString stateModeText(std::uint8_t from, std::uint8_t to, bool momentary) {
    if (momentary) {
        if (from == 1 && to == 1) {
            return translated(
                QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Motion started / ended"));
        }
        if (from == 0 && to == 0) {
            return translated(
                QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "No motion (stillness)"));
        }
        return translated(QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "On each event"));
    }
    if (from == 0 && to == 0) {
        return translated(QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Active on 0"));
    }
    if (from == 1 && to == 1) {
        return translated(QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Active on 1"));
    }
    if (from == 0 && to == 1) {
        return translated(
            QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Rising edge (0 → 1)"));
    }
    if (from == 1 && to == 0) {
        return translated(
            QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Falling edge (1 → 0)"));
    }
    return QStringLiteral("%1 → %2").arg(from).arg(to);
}

QString numberText(float value) {
    if (std::isnan(value)) {
        return QStringLiteral("NaN");
    }
    if (value == std::round(value) && std::fabs(value) < 1e9F) {
        return QString::number(static_cast<qlonglong>(std::llround(value)));
    }
    return QString::number(static_cast<double>(value), 'g', 6);
}

QString alarmTargetText(const sticker::formats::AlarmRule& rule) {
    const QString slot = slotText(rule.slot, rule.sensorType);
    const sticker::formats::SensorTypeInfo* type =
        sticker::formats::findSensorType(rule.sensorType);
    const sticker::formats::SensorChannelInfo* channel =
        type != nullptr ? sticker::formats::findSensorChannel(type->id, rule.channel) : nullptr;
    if (channel == nullptr) {
        return QCoreApplication::translate(context, "%1 · value %2").arg(slot).arg(rule.channel);
    }
    return QStringLiteral("%1 · %2").arg(slot, channelText(*type, *channel));
}

QString alarmConditionText(const sticker::formats::AlarmRule& rule) {
    using sticker::formats::ChannelKind;
    const sticker::formats::SensorChannelInfo* channel =
        sticker::formats::findSensorChannel(rule.sensorType, rule.channel);
    if (channel == nullptr) {
        return {};
    }
    switch (channel->kind) {
    case ChannelKind::Threshold:
        return QStringLiteral("%1–%2 %3")
            .arg(numberText(rule.lo), numberText(rule.hi), unitText(channel->unit))
            .trimmed();
    case ChannelKind::State:
        return stateModeText(rule.fromState, rule.toState, channel->momentary);
    case ChannelKind::Rate:
        if (rule.dwell == 0.0F) {
            return QCoreApplication::translate(context, "≥ %1 per report interval")
                .arg(numberText(rule.hi));
        }
        return QCoreApplication::translate(context, "≥ %1 within %2 s")
            .arg(numberText(rule.hi), numberText(rule.dwell));
    case ChannelKind::None:
        break;
    }
    return {};
}

} // namespace hwio::gui::sticker_config_texts
