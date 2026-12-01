#include "viewmodels/sticker_config_texts.h"

#include "hwio/sticker/config_schema.h"
#include "hwio/sticker/formats/alarm_rules.h"
#include "hwio/sticker/formats/history.h"

#include <QCoreApplication>
#include <QLocale>
#include <QString>
#include <QtCore/qttranslation.h>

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
    Text{"calibration", QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Calibration mode")},
    Text{"interval_sample", QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Sample interval")},
    Text{"interval_report", QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Report interval")},
    Text{"history_enable", QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Record history")},
    Text{"history_channels", QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Recorded values")},
    Text{"battery_level", QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Low-battery alarm threshold")},
    Text{"vendor_reset_allow", QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Allow vendor reset")},
    Text{"interval_announce", QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Announce interval")},
    Text{"alarm_limit", QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Minimum time between alarm messages")},
    Text{"lrw_region", QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Region")},
    Text{"radio_mode", QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Radio mode")},
    Text{"lrw_sub_band", QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Sub-band")},
    Text{"lrw_network", QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Network")},
    Text{"lrw_adr", QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Adaptive data rate (ADR)")},
    Text{"lrw_activation", QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Activation")},
    Text{"radio_deveui", QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "DevEUI")},
    Text{"lrw_joineui", QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "JoinEUI")},
    Text{"lrw_nwkkey", QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "NwkKey")},
    Text{"radio_appkey", QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "AppKey")},
    Text{"lrw_devaddr", QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "DevAddr")},
    Text{"lrw_nwkskey", QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "NwkSKey")},
    Text{"lrw_appskey", QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "AppSKey")},
    Text{"lrw_datarate", QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Data rate")},
    Text{"radio_link_check_interval", QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Link check every N reports")},
    Text{"radio_link_check_fail_rejoin", QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Failed link checks before rejoin")},
    Text{"cap_hall_left", QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Hall sensor left")},
    Text{"cap_hall_right", QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Hall sensor right")},
    Text{"cap_light_sensor", QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Light sensor")},
    Text{"cap_barometer", QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Barometer")},
    Text{"cap_sht", QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Temperature and humidity sensor")},
    Text{"cap_w1_sensors", QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "1-Wire sensors")},
    Text{"cap_accelerometer", QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Accelerometer")},
    Text{"cap_gpio_mode", QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "GPIO pins")},
    Text{"cap_gpio_input_a", QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Input A")},
    Text{"cap_gpio_input_b", QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Input B")},
    Text{"alarm_buzzer_mode", QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Buzzer on alarm")},
    Text{"radio_alarm_ack", QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Confirmed alarm messages")},
    Text{"accel_motion_sensitivity", QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Motion sensitivity")},
    Text{"sensor1_rom", QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "1-Wire slot 1 ROM")},
    Text{"sensor1_type", QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "1-Wire slot 1 sensor")},
    Text{"sensor2_rom", QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "1-Wire slot 2 ROM")},
    Text{"sensor2_type", QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "1-Wire slot 2 sensor")},
    Text{"sensor3_rom", QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "1-Wire slot 3 ROM")},
    Text{"sensor3_type", QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "1-Wire slot 3 sensor")},
    Text{"sensor4_rom", QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "1-Wire slot 4 ROM")},
    Text{"sensor4_type", QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "1-Wire slot 4 sensor")},
    Text{"hall_left_counter", QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Count hall left pulses")},
    Text{"hall_right_counter", QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Count hall right pulses")},
    Text{"input_a_counter", QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Count input A pulses")},
    Text{"input_b_counter", QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Count input B pulses")},
};

constexpr std::array settingUnits{
    Text{"interval_sample", QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "s")},
    Text{"interval_report", QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "s")},
    Text{"battery_level", QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "mV")},
    Text{"interval_announce", QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "h")},
    Text{"alarm_limit", QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "s")},
};

constexpr std::array enumTexts{
    Text{"OFF", QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Off")},
    Text{"LORAWAN", QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "LoRaWAN")},
    Text{"P2P", QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "P2P")},
    Text{"PUBLIC", QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Public")},
    Text{"PRIVATE", QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Private")},
    Text{"AUTO", QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Automatic")},
    Text{"LORA", QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "LoRa")},
    Text{"LOW", QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Low")},
    Text{"MEDIUM", QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Medium")},
    Text{"HIGH", QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "High")},
    Text{"NONE", QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Not used")},
    Text{"INPUTS", QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Inputs A and B")},
    Text{"PIR", QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "PIR motion sensor")},
    Text{"BUZZER", QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Buzzer")},
    Text{"DISABLED", QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Not used")},
    Text{"DIGITAL", QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Digital")},
    Text{"ANALOG", QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Analog (0–24 V)")},
    Text{"PULSE", QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Pulse counter")},
    Text{"ONCE", QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Once")},
    Text{"SLOW", QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Repeat every 120 s")},
    Text{"NORMAL", QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Repeat every 30 s")},
    Text{"FAST", QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Repeat every 10 s")},
    Text{"CONTINUOUS", QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Continuous")},
    Text{"RESERVED_6", QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Reserved (as every 30 s)")},
    Text{"RESERVED_7", QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Reserved (as every 30 s)")},
};

// Registry channel labels: "<type>.<channel>".
constexpr std::array channelTexts{
    Text{"motherboard.temperature", QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Temperature (SHT4x)")},
    Text{"motherboard.humidity", QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Relative humidity (SHT4x)")},
    Text{"motherboard.pressure", QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Pressure (MPL3115A2)")},
    Text{"motherboard.illuminance", QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Illuminance (OPT3001)")},
    Text{"motherboard.temperature-baro", QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Temperature (MPL3115A2)")},
    Text{"motherboard.hall-left-state", QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Hall left — state")},
    Text{"motherboard.hall-left-count", QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Hall left — pulse count")},
    Text{"motherboard.hall-right-state", QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Hall right — state")},
    Text{"motherboard.hall-right-count", QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Hall right — pulse count")},
    Text{"motherboard.input-a-state", QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Input A — state")},
    Text{"motherboard.input-a-count", QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Input A — pulse count")},
    Text{"motherboard.input-a-voltage", QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Input A — voltage")},
    Text{"motherboard.input-b-state", QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Input B — state")},
    Text{"motherboard.input-b-count", QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Input B — pulse count")},
    Text{"motherboard.input-b-voltage", QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Input B — voltage")},
    Text{"motherboard.pir-motion", QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "PIR — motion")},
    Text{"motherboard.pir-count", QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "PIR — motion count")},
    Text{"motherboard.accel-motion", QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Accelerometer — motion")},
    Text{"motherboard.accel-count", QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Accelerometer — motion count")},
    Text{"motherboard.accel-orientation", QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Accelerometer — orientation")},
    Text{"motherboard.battery-voltage", QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Battery voltage")},
    Text{"motherboard.altitude", QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Altitude (MPL3115A2)")},
    Text{"dallas.temperature", QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Temperature")},
    Text{"machine-probe.temperature", QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Temperature (SHT)")},
    Text{"machine-probe.humidity", QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Relative humidity (SHT)")},
    Text{"machine-probe.temperature-aux", QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Temperature (TMP112)")},
    Text{"machine-probe.illuminance", QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Illuminance (OPT3001)")},
    Text{"machine-probe.magnetic-field", QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Magnetic field (Si7210)")},
    Text{"machine-probe.tilt", QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Tilt alert (LIS2DH12)")},
    Text{"machine-probe.accel-x", QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Acceleration X (LIS2DH12)")},
    Text{"machine-probe.accel-y", QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Acceleration Y (LIS2DH12)")},
    Text{"machine-probe.accel-z", QT_TRANSLATE_NOOP("hwio::gui::StickerConfigTexts", "Acceleration Z (LIS2DH12)")},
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
