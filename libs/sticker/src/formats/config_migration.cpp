#include "hwio/sticker/formats/config_migration.h"

#include "format_util.h"
#include "hwio/sticker/formats/history.h"
#include "hwio/sticker/proto/wire.h"

#include <QCoreApplication>
#include <QJsonObject>
#include <QJsonValue>
#include <QLatin1String>
#include <QRegularExpression>
#include <QString>
#include <QStringLiteral>
#include <QtTypes>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace hwio::sticker::formats {

namespace {

// AppConfigMessage sub-message tags.
constexpr std::uint32_t tagApplication = 6;
constexpr std::uint32_t tagSensors = 7;
constexpr std::uint32_t tagAlarms = 8;

// Sensors (v1 bools, reserved in v2) and their v2 replacements.
constexpr std::uint32_t tagCapInputA = 3;
constexpr std::uint32_t tagCapInputB = 4;
constexpr std::uint32_t tagCapPir = 7;
constexpr std::uint32_t tagCapBuzzer = 19;
constexpr std::uint32_t tagGpioMode = 27;
constexpr std::uint32_t tagGpioInputA = 28;
constexpr std::uint32_t tagGpioInputB = 29;

// Application.
constexpr std::uint32_t tagHistorySensors = 5;
constexpr std::uint32_t tagHistoryChannels = 9;

// Alarms: alarm_0..alarm_15 are tags 3..18; a v1 rule is 17 bytes, a v2 rule 18.
constexpr std::uint32_t tagAlarmFirst = 3;
constexpr std::uint32_t tagAlarmLast = 18;
constexpr std::size_t v1AlarmBlobLength = 17;

constexpr std::array<std::string_view, 4> gpioModeNames{"NONE", "INPUTS", "PIR", "BUZZER"};
constexpr std::array<std::string_view, 4> gpioInputNames{"DISABLED", "DIGITAL", "ANALOG", "PULSE"};
constexpr std::uint32_t gpioModeNone = 0;
constexpr std::uint32_t gpioModeInputs = 1;
constexpr std::uint32_t gpioModePir = 2;
constexpr std::uint32_t gpioModeBuzzer = 3;
constexpr std::uint32_t gpioInputDisabled = 0;
constexpr std::uint32_t gpioInputDigital = 1;

constexpr std::array<std::string_view, 9> noteIds{
    "gpioConverted",           "gpioBuzzerDroppedForPir",       "gpioInputsInactive",
    "gpioOwnerUnknown",        "historySensorsDropped",         "alarmRulesDropped",
    "historySensorsConverted", "historySensorsPartlyConverted", "unknownFieldIgnored",
};

// ---- GPIO rule ----------------------------------------------------------------------------------

struct Gpio {
    std::optional<std::uint32_t> mode;
    std::optional<std::uint32_t> inputA;
    std::optional<std::uint32_t> inputB;
};

std::optional<Gpio> convertGpio(std::optional<bool> inputA, std::optional<bool> inputB,
                                std::optional<bool> pir, std::optional<bool> buzzer,
                                std::vector<ConfigNote>& notes) {
    if (!inputA && !inputB && !pir && !buzzer) {
        return std::nullopt;
    }
    addConfigNote(notes, {.kind = ConfigNoteKind::GpioConverted, .field = {}});
    const bool anyInput = inputA.value_or(false) || inputB.value_or(false);
    Gpio out;
    if (pir.value_or(false)) {
        out.mode = gpioModePir;
    } else if (buzzer.value_or(false)) {
        out.mode = gpioModeBuzzer;
    } else if (anyInput) {
        out.mode = gpioModeInputs;
    } else if (inputA && inputB && pir && buzzer) {
        out.mode = gpioModeNone;
    }
    const auto input = [](std::optional<bool> on) -> std::optional<std::uint32_t> {
        if (!on) {
            return std::nullopt;
        }
        return *on ? gpioInputDigital : gpioInputDisabled;
    };
    out.inputA = input(inputA);
    out.inputB = input(inputB);
    if (pir.value_or(false) && buzzer.value_or(false)) {
        addConfigNote(notes, {.kind = ConfigNoteKind::GpioBuzzerDroppedForPir, .field = {}});
    }
    if (anyInput && (out.mode == gpioModePir || out.mode == gpioModeBuzzer)) {
        addConfigNote(notes, {.kind = ConfigNoteKind::GpioInputsInactive, .field = {}});
    }
    if (!out.mode) {
        addConfigNote(notes, {.kind = ConfigNoteKind::GpioOwnerUnknown, .field = {}});
    }
    return out;
}

// The v2 history_channels of a v1 mask, with its note; nullopt (dropped) for no valid mask.
std::optional<proto::Bytes> convertHistorySensors(std::optional<std::uint64_t> mask,
                                                  std::vector<ConfigNote>& notes) {
    if (!mask || *mask > 0xFFFFFFFFULL) {
        addConfigNote(notes, {.kind = ConfigNoteKind::HistorySensorsDropped, .field = {}});
        return std::nullopt;
    }
    V1HistoryMigration migration = historyChannelsFromV1Mask(static_cast<std::uint32_t>(*mask));
    addConfigNote(notes, {.kind = migration.droppedBits == 0
                                      ? ConfigNoteKind::HistorySensorsConverted
                                      : ConfigNoteKind::HistorySensorsPartlyConverted,
                          .field = {}});
    return std::move(migration.channels);
}

// ---- binary payload -----------------------------------------------------------------------------

struct WireField {
    std::uint32_t number = 0;
    proto::WireType type = proto::WireType::Varint;
    std::uint64_t varint = 0;
    proto::Bytes bytes;

    static WireField makeVarint(std::uint32_t number, std::uint64_t value) {
        return {.number = number, .type = proto::WireType::Varint, .varint = value, .bytes = {}};
    }
    static WireField makeBytes(std::uint32_t number, proto::Bytes value) {
        return {.number = number,
                .type = proto::WireType::LengthDelimited,
                .varint = 0,
                .bytes = std::move(value)};
    }
};

std::optional<std::vector<WireField>> parseFields(std::span<const std::byte> data) {
    std::vector<WireField> out;
    proto::Reader reader(data);
    while (true) {
        auto field = reader.next();
        if (!field) {
            return std::nullopt;
        }
        if (!*field) {
            return out;
        }
        if ((*field)->number == 0) {
            return std::nullopt;
        }
        out.push_back(WireField{.number = (*field)->number,
                                .type = (*field)->type,
                                .varint = (*field)->varint,
                                .bytes = (*field)->copy()});
    }
}

proto::Bytes writeFields(const std::vector<WireField>& fields) {
    proto::Writer writer;
    for (const WireField& f : fields) {
        if (f.type == proto::WireType::Varint) {
            writer.varint(f.number, f.varint);
        } else if (f.type == proto::WireType::LengthDelimited) {
            writer.bytes(f.number, f.bytes);
        }
        // Fixed32 / Fixed64 fields are not part of the schema; they are dropped.
    }
    return writer.take();
}

bool hasAny(const std::vector<WireField>& fields, std::initializer_list<std::uint32_t> tags) {
    return std::ranges::any_of(fields, [&](const WireField& f) {
        return std::ranges::find(tags, f.number) != tags.end();
    });
}

std::optional<std::vector<WireField>> migrateSensors(const std::vector<WireField>& fields,
                                                     std::vector<ConfigNote>& notes) {
    const auto isOld = [](const WireField& f) {
        return f.number == tagCapInputA || f.number == tagCapInputB || f.number == tagCapPir ||
               f.number == tagCapBuzzer;
    };
    if (!std::ranges::any_of(fields, isOld)) {
        return std::nullopt;
    }
    std::vector<WireField> kept;
    for (const WireField& f : fields) {
        if (!isOld(f)) {
            kept.push_back(f);
        }
    }
    if (hasAny(kept, {tagGpioMode, tagGpioInputA, tagGpioInputB})) {
        return kept;
    }
    const auto flag = [&](std::uint32_t tag) -> std::optional<bool> {
        std::optional<bool> value;
        for (const WireField& f : fields) {
            if (f.number == tag && f.type == proto::WireType::Varint) {
                value = f.varint != 0;
            }
        }
        return value;
    };
    if (auto gpio = convertGpio(flag(tagCapInputA), flag(tagCapInputB), flag(tagCapPir),
                                flag(tagCapBuzzer), notes)) {
        if (gpio->mode) {
            kept.push_back(WireField::makeVarint(tagGpioMode, *gpio->mode));
        }
        if (gpio->inputA) {
            kept.push_back(WireField::makeVarint(tagGpioInputA, *gpio->inputA));
        }
        if (gpio->inputB) {
            kept.push_back(WireField::makeVarint(tagGpioInputB, *gpio->inputB));
        }
    }
    return kept;
}

std::optional<std::vector<WireField>> migrateApplication(const std::vector<WireField>& fields,
                                                         std::vector<ConfigNote>& notes) {
    const WireField* old = nullptr;
    std::vector<WireField> kept;
    for (const WireField& f : fields) {
        if (f.number == tagHistorySensors) {
            old = &f;
        } else {
            kept.push_back(f);
        }
    }
    if (old == nullptr) {
        return std::nullopt;
    }
    if (hasAny(kept, {tagHistoryChannels})) {
        return kept;
    }
    std::optional<std::uint64_t> mask;
    if (old->type == proto::WireType::Varint) {
        mask = old->varint;
    }
    if (auto channels = convertHistorySensors(mask, notes)) {
        kept.push_back(WireField::makeBytes(tagHistoryChannels, std::move(*channels)));
    }
    return kept;
}

std::optional<std::vector<WireField>> migrateAlarms(const std::vector<WireField>& fields,
                                                    std::vector<ConfigNote>& notes) {
    const auto isV1Rule = [](const WireField& f) {
        return f.number >= tagAlarmFirst && f.number <= tagAlarmLast &&
               f.type == proto::WireType::LengthDelimited && f.bytes.size() == v1AlarmBlobLength;
    };
    if (!std::ranges::any_of(fields, isV1Rule)) {
        return std::nullopt;
    }
    std::vector<WireField> out;
    for (const WireField& f : fields) {
        if (isV1Rule(f)) {
            // A v1 rule names a (source, quantity) pair, a v2 rule a (slot, channel) that depends
            // on the device's 1-Wire slots: it is never guessed (Manager convertV1AlarmRule).
            addConfigNote(notes, {.kind = ConfigNoteKind::AlarmRulesDropped, .field = {}});
        } else {
            out.push_back(f);
        }
    }
    return out;
}

// ---- proto3 JSON --------------------------------------------------------------------------------

std::optional<bool> jsonFlag(const QJsonObject& m, std::initializer_list<const char*> names) {
    for (const char* name : names) {
        const QJsonValue v = m.value(QLatin1String(name));
        if (v.isBool()) {
            return v.toBool();
        }
    }
    return std::nullopt;
}

bool jsonHasAny(const QJsonObject& m, std::initializer_list<const char*> names) {
    return std::ranges::any_of(names,
                               [&](const char* name) { return m.contains(QLatin1String(name)); });
}

QJsonObject migrateSensorsJson(const QJsonObject& m, std::vector<ConfigNote>& notes) {
    static constexpr std::array<std::string_view, 8> old{
        "capInputA",      "cap_input_a",      "capInputB", "cap_input_b",
        "capPirDetector", "cap_pir_detector", "capBuzzer", "cap_buzzer",
    };
    QJsonObject out;
    for (auto it = m.begin(); it != m.end(); ++it) {
        if (std::ranges::find(old, it.key().toStdString()) == old.end()) {
            out.insert(it.key(), it.value());
        }
    }
    if (out.size() == m.size()) {
        return out;
    }
    if (jsonHasAny(out, {"capGpioMode", "cap_gpio_mode", "capGpioInputA", "cap_gpio_input_a",
                         "capGpioInputB", "cap_gpio_input_b"})) {
        return out;
    }
    if (auto gpio = convertGpio(jsonFlag(m, {"capInputA", "cap_input_a"}),
                                jsonFlag(m, {"capInputB", "cap_input_b"}),
                                jsonFlag(m, {"capPirDetector", "cap_pir_detector"}),
                                jsonFlag(m, {"capBuzzer", "cap_buzzer"}), notes)) {
        const auto name = [](std::string_view n) {
            return QString::fromLatin1(n.data(), static_cast<qsizetype>(n.size()));
        };
        if (gpio->mode) {
            out.insert(QStringLiteral("capGpioMode"), name(gpioModeNames.at(*gpio->mode)));
        }
        if (gpio->inputA) {
            out.insert(QStringLiteral("capGpioInputA"), name(gpioInputNames.at(*gpio->inputA)));
        }
        if (gpio->inputB) {
            out.insert(QStringLiteral("capGpioInputB"), name(gpioInputNames.at(*gpio->inputB)));
        }
    }
    return out;
}

QJsonObject migrateApplicationJson(const QJsonObject& m, std::vector<ConfigNote>& notes) {
    std::optional<QJsonValue> mask;
    QJsonObject out;
    for (auto it = m.begin(); it != m.end(); ++it) {
        if (it.key() == QLatin1String("historySensors") ||
            it.key() == QLatin1String("history_sensors")) {
            mask = it.value();
        } else {
            out.insert(it.key(), it.value());
        }
    }
    if (!mask) {
        return out;
    }
    if (jsonHasAny(out, {"historyChannels", "history_channels"})) {
        return out;
    }
    std::optional<std::uint64_t> bitmask;
    if (mask->isDouble()) {
        const double d = mask->toDouble();
        if (d >= 0 && d <= 4294967295.0 &&
            d == static_cast<double>(static_cast<std::uint64_t>(d))) {
            bitmask = static_cast<std::uint64_t>(d);
        }
    } else if (mask->isString()) {
        bool ok = false;
        const qulonglong v = mask->toString().toULongLong(&ok);
        if (ok) {
            bitmask = v;
        }
    }
    if (auto channels = convertHistorySensors(bitmask, notes)) {
        out.insert(QStringLiteral("historyChannels"),
                   QString::fromStdString(detail::toBase64(*channels)));
    }
    return out;
}

QJsonObject migrateAlarmsJson(const QJsonObject& m, std::vector<ConfigNote>& notes) {
    static const QRegularExpression alarmName(QStringLiteral("^alarm_?(\\d+)$"));
    QJsonObject out;
    for (auto it = m.begin(); it != m.end(); ++it) {
        const auto match = alarmName.match(it.key());
        bool v1 = false;
        if (match.hasMatch() && it.value().isString()) {
            const int index = match.captured(1).toInt();
            if (index >= 0 && std::cmp_less_equal(index, tagAlarmLast - tagAlarmFirst)) {
                const auto blob = detail::fromBase64(it.value().toString().toStdString());
                v1 = blob && blob->size() == v1AlarmBlobLength;
            }
        }
        if (v1) {
            addConfigNote(notes, {.kind = ConfigNoteKind::AlarmRulesDropped, .field = {}});
        } else {
            out.insert(it.key(), it.value());
        }
    }
    return out;
}

QJsonObject renameLorawanJson(const QJsonObject& m) {
    static const std::array<std::pair<const char*, const char*>, 3> renames{{
        {"mode", "radioMode"},
        {"linkCheckInterval", "radioLinkCheckInterval"},
        {"linkCheckFailRejoin", "radioLinkCheckFailRejoin"},
    }};
    QJsonObject out;
    for (auto it = m.begin(); it != m.end(); ++it) {
        // NOLINTNEXTLINE(readability-qualified-auto): an iterator, not a pointer, in the MSVC STL
        const auto rename = std::ranges::find_if(
            renames, [&](const auto& r) { return it.key() == QLatin1String(r.first); });
        if (rename == renames.end()) {
            out.insert(it.key(), it.value());
        } else if (!m.contains(QLatin1String(rename->second))) {
            // Keep the newer key when a record carries both.
            out.insert(QLatin1String(rename->second), it.value());
        }
    }
    return out;
}

} // namespace

std::string_view configNoteId(ConfigNoteKind kind) noexcept {
    return noteIds.at(static_cast<std::size_t>(kind));
}

std::optional<ConfigNoteKind> configNoteFromId(std::string_view id) noexcept {
    // NOLINTNEXTLINE(readability-qualified-auto): an iterator, not a pointer, in the MSVC STL
    const auto it = std::ranges::find(noteIds, id);
    if (it == noteIds.end()) {
        return std::nullopt;
    }
    return static_cast<ConfigNoteKind>(it - noteIds.begin());
}

std::string configNoteText(const ConfigNote& note) {
    QString text;
    switch (note.kind) {
    case ConfigNoteKind::GpioConverted:
        text = QCoreApplication::translate(
            "hwio::sticker",
            "The old GPIO settings (inputs, PIR, buzzer) were converted to the GPIO mode and "
            "input modes of firmware 2.0.");
        break;
    case ConfigNoteKind::GpioBuzzerDroppedForPir:
        text = QCoreApplication::translate(
            "hwio::sticker",
            "PIR and buzzer were both on; PIR keeps the pins and the buzzer is turned off.");
        break;
    case ConfigNoteKind::GpioInputsInactive:
        text = QCoreApplication::translate(
            "hwio::sticker",
            "An input was on together with PIR or the buzzer. Its mode is kept but stays "
            "inactive until the pins are given to the inputs.");
        break;
    case ConfigNoteKind::GpioOwnerUnknown:
        text = QCoreApplication::translate(
            "hwio::sticker",
            "Only some of the old GPIO settings were stored and all were off, so the GPIO mode "
            "is not set.");
        break;
    case ConfigNoteKind::HistorySensorsDropped:
        text = QCoreApplication::translate(
            "hwio::sticker",
            "The old history sensor selection could not be read; select the history channels "
            "again.");
        break;
    case ConfigNoteKind::AlarmRulesDropped:
        text = QCoreApplication::translate(
            "hwio::sticker",
            "The alarm rules of firmware 1.4 cannot be converted and were removed; set them up "
            "again.");
        break;
    case ConfigNoteKind::HistorySensorsConverted:
        text = QCoreApplication::translate(
            "hwio::sticker", "The old history sensor selection was converted to history channels.");
        break;
    case ConfigNoteKind::HistorySensorsPartlyConverted:
        text = QCoreApplication::translate(
            "hwio::sticker",
            "The old history sensor selection was converted to history channels; entries that "
            "named no sensor were left out.");
        break;
    case ConfigNoteKind::UnknownFieldIgnored:
        text = QCoreApplication::translate("hwio::sticker",
                                           "%1 is not a setting of firmware 2.0 and was ignored.")
                   .arg(QString::fromStdString(note.field));
        break;
    }
    return text.toStdString();
}

void addConfigNote(std::vector<ConfigNote>& notes, ConfigNote note) {
    if (std::ranges::find(notes, note) == notes.end()) {
        notes.push_back(std::move(note));
    }
}

proto::Bytes migrateConfigPayload(std::span<const std::byte> payload,
                                  std::vector<ConfigNote>& notes) {
    proto::Bytes unchanged(payload.begin(), payload.end());
    auto root = parseFields(payload);
    if (!root) {
        return unchanged;
    }
    std::vector<ConfigNote> found;
    bool changed = false;
    std::vector<WireField> out;
    for (const WireField& f : *root) {
        std::optional<std::vector<WireField>> migrated;
        if (f.type == proto::WireType::LengthDelimited &&
            (f.number == tagSensors || f.number == tagApplication || f.number == tagAlarms)) {
            if (auto inner = parseFields(f.bytes)) {
                if (f.number == tagSensors) {
                    migrated = migrateSensors(*inner, found);
                } else if (f.number == tagApplication) {
                    migrated = migrateApplication(*inner, found);
                } else {
                    migrated = migrateAlarms(*inner, found);
                }
            }
        }
        if (!migrated) {
            out.push_back(f);
            continue;
        }
        changed = true;
        if (!migrated->empty()) {
            out.push_back(WireField::makeBytes(f.number, writeFields(*migrated)));
        }
    }
    if (!changed) {
        return unchanged;
    }
    for (ConfigNote& note : found) {
        addConfigNote(notes, std::move(note));
    }
    return writeFields(out);
}

QJsonObject migrateConfigJson(const QJsonObject& config, std::vector<ConfigNote>& notes) {
    QJsonObject out;
    for (auto it = config.begin(); it != config.end(); ++it) {
        if (!it.value().isObject()) {
            out.insert(it.key(), it.value());
            continue;
        }
        const QJsonObject group = it.value().toObject();
        QJsonObject migrated = group;
        if (it.key() == QLatin1String("lorawan")) {
            migrated = renameLorawanJson(group);
        } else if (it.key() == QLatin1String("sensors")) {
            migrated = migrateSensorsJson(group, notes);
        } else if (it.key() == QLatin1String("application")) {
            migrated = migrateApplicationJson(group, notes);
        } else if (it.key() == QLatin1String("alarms")) {
            migrated = migrateAlarmsJson(group, notes);
        }
        // A section the rewrite emptied is dropped, as the binary path does.
        if (migrated.isEmpty() && !group.isEmpty()) {
            continue;
        }
        out.insert(it.key(), migrated);
    }
    return out;
}

} // namespace hwio::sticker::formats
