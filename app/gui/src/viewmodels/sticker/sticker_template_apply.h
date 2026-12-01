#pragma once

// Applying a configuration template to a STICKER (plan/features/0043-sticker-nfc-gui-tools.md,
// steps 2 and 3; ADR-0350): the differences between the device's configuration and the template
// (the review step of the "Apply template" wizard) and the write itself, shared by the wizard and
// the batch's "apply template to each". As `hwio sticker template apply --save`: one set_param
// write of the template's fields with `save` (the STICKER restarts); a template with alarms
// rewrites the whole alarm table (alarm_replace, Manager config_sections.dart), so the device's
// rules the template does not have are listed as removed.

#include "hwio/core/result.h"
#include "hwio/sticker/config_schema.h"
#include "hwio/sticker/formats/template.h"
#include "hwio/sticker/proto/messages.h"
#include "hwio/sticker/sticker_client.h"

#include <QString>
#include <QVariantList>

#include <cstddef>
#include <vector>

namespace hwio::gui::sticker_template_apply {

struct Difference {
    QString setting;     // translated label ("Report interval", "Alarm 3")
    QString deviceValue; // "900 s", "Not set"
    QString newValue;    // the template's value; "Removed" for an alarm the template clears
    bool changed = false;
};

// Bounded: one row per template field and per alarm rule (≤ 75 + 16).
inline constexpr std::size_t maxDifferences = 128;

[[nodiscard]] std::vector<Difference> differences(const sticker::proto::ConfigValues& device,
                                                  const sticker::proto::ConfigValues& templ);
// [{setting, device, value, changed}] for QML, changed rows first.
[[nodiscard]] QVariantList differenceRows(const std::vector<Difference>& rows);
[[nodiscard]] std::size_t changedCount(const std::vector<Difference>& rows);

// The template rewrites the alarm table (it has the alarms section).
[[nodiscard]] bool replacesAlarms(const sticker::proto::ConfigValues& templ);
// On the session's worker: writes the template with `save` (the STICKER restarts).
[[nodiscard]] Result<sticker::SetParamResult> apply(sticker::StickerClient& client,
                                                    const sticker::proto::ConfigValues& templ);

// A setting value as the form shows it ("900 s", "On", "EU868"); never a secret (templates carry
// none).
[[nodiscard]] QString valueText(const sticker::Setting& setting,
                                const sticker::proto::FieldValue* value);

} // namespace hwio::gui::sticker_template_apply
