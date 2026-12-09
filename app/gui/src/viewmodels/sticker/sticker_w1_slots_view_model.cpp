#include "viewmodels/sticker/sticker_w1_slots_view_model.h"

#include "gui_log.h"
#include "hwio/core/result.h"
#include "hwio/sticker/config_schema.h"
#include "hwio/sticker/proto/messages.h"
#include "hwio/sticker/proto/wire.h"
#include "hwio/sticker/sticker_client.h"
#include "viewmodels/device_tab_view_model.h"
#include "viewmodels/error_info.h"
#include "viewmodels/sticker_tab_view_model.h"

#include <QLatin1String>
#include <QLoggingCategory>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QStringLiteral>
#include <QVariantList>
#include <QVariantMap>
#include <QtContainerFwd>
#include <QtCore/qtmetamacros.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <format>
#include <optional>
#include <utility>
#include <variant>
#include <vector>

namespace hwio::gui {

namespace {

using sticker::proto::ConfigGroup;

// sensors.sensor1_rom .. sensor4_rom (fields 11..14).
const sticker::Setting* romSetting(std::size_t slot) {
    return sticker::findSetting(std::format("sensor{}_rom", slot + 1));
}

} // namespace

StickerW1SlotsViewModel::StickerW1SlotsViewModel(DeviceTabViewModel* tab, QString busyPage,
                                                 QObject* parent)
    : QObject(parent), m_tab(tab), m_sticker(tab != nullptr ? tab->sticker() : nullptr),
      m_busyPage(std::move(busyPage)) {
    if (!m_sticker.isNull()) {
        connect(m_sticker, &StickerTabViewModel::changed, this, [this] {
            // Merge 2026-12-02: the tab chooses another device (ADR-0459 device bar): the slots of
            // the previous STICKER go, as the configuration form does (never saved to another).
            if (m_sticker->state() == StickerTabViewModel::Idle && !m_busy &&
                (m_read || m_scannedOnce)) {
                m_read.reset();
                m_form = {};
                m_scanned.clear();
                m_scannedOnce = false;
                m_status.clear();
                m_error = ErrorInfo();
            }
            emit changed();
        });
    }
    if (!m_tab.isNull()) {
        connect(m_tab, &DeviceTabViewModel::busyChanged, this, &StickerW1SlotsViewModel::changed);
    }
}

QString StickerW1SlotsViewModel::romText(const Rom& rom) {
    if (isEmpty(rom)) {
        return {};
    }
    QString text;
    for (const std::byte b : rom) {
        text +=
            QStringLiteral("%1").arg(std::to_integer<int>(b), 2, 16, QLatin1Char('0')).toUpper();
    }
    return text;
}

bool StickerW1SlotsViewModel::isEmpty(const Rom& rom) {
    return std::ranges::all_of(rom, [](std::byte b) { return b == std::byte{0}; });
}

QVariantList StickerW1SlotsViewModel::slotRows() const {
    QVariantList rows;
    if (!m_read) {
        return rows;
    }
    for (std::size_t i = 0; i < slotCount; ++i) {
        rows.append(QVariantMap{{QStringLiteral("slot"), static_cast<int>(i + 1)},
                                {QStringLiteral("rom"), romText(m_form.at(i))},
                                {QStringLiteral("readRom"), romText(m_read->at(i))},
                                {QStringLiteral("empty"), isEmpty(m_form.at(i))},
                                {QStringLiteral("changed"), m_form.at(i) != m_read->at(i)}});
    }
    return rows;
}

QVariantList StickerW1SlotsViewModel::scanned() const {
    QVariantList rows;
    for (const Rom& rom : m_scanned) {
        int slot = 0;
        for (std::size_t i = 0; i < slotCount; ++i) {
            if (m_form.at(i) == rom) {
                slot = static_cast<int>(i + 1);
            }
        }
        rows.append(
            QVariantMap{{QStringLiteral("rom"), romText(rom)}, {QStringLiteral("slot"), slot}});
    }
    return rows;
}

bool StickerW1SlotsViewModel::canRead() const {
    return !m_busy && !m_sticker.isNull() && m_sticker->canRun() && !m_tab.isNull() &&
           !m_tab->isBusy();
}

bool StickerW1SlotsViewModel::canSave() const { return canRead() && hasChanges(); }

bool StickerW1SlotsViewModel::hasChanges() const { return m_read && m_form != *m_read; }

QString StickerW1SlotsViewModel::unsavedText() const {
    return hasChanges() ? tr("The 1-Wire slots have changes that are not saved to the STICKER. "
                             "Discard them?")
                        : QString();
}

void StickerW1SlotsViewModel::setBusy(bool busy, const QString& text) {
    m_busy = busy;
    if (busy && !m_tab.isNull() && !m_tabBusy) {
        m_tabBusy = true;
        m_tab->setBusy(m_busyPage, text,
                       tr("The 1-Wire slots are being written to the STICKER. Cancel it and close "
                          "the tab?"),
                       [this] {
                           if (!m_sticker.isNull()) {
                               m_sticker->cancelOperations(); // non-blocking
                           }
                       });
    } else if (!busy && m_tabBusy && !m_tab.isNull()) {
        m_tabBusy = false;
        m_tab->clearBusy(m_busyPage);
    }
}

void StickerW1SlotsViewModel::read() {
    if (!canRead()) {
        return;
    }
    if (hasChanges()) {
        emit discardConfirmationNeeded(QStringLiteral("read"), unsavedText());
        return;
    }
    doRead();
}

void StickerW1SlotsViewModel::doRead() {
    sticker::proto::GetParam selection;
    for (std::size_t i = 0; i < slotCount; ++i) {
        selection.fields[ConfigGroup::Sensors].push_back(romSetting(i)->field);
    }
    const QPointer<StickerW1SlotsViewModel> self(this);
    const bool submitted = m_sticker->submit<sticker::proto::ConfigValues>(
        QStringLiteral("w1-slots"),
        [selection](sticker::StickerClient& client) { return client.param(selection); },
        [this, self](Result<sticker::proto::ConfigValues> values) {
            if (!self) {
                return;
            }
            m_busy = false;
            if (!values) {
                m_error = ErrorInfo(values.error());
                emit changed();
                return;
            }
            std::array<Rom, slotCount> roms;
            for (std::size_t i = 0; i < slotCount; ++i) {
                const sticker::proto::FieldValue* value =
                    values->find(ConfigGroup::Sensors, romSetting(i)->field);
                const auto* bytes =
                    value != nullptr ? std::get_if<sticker::proto::Bytes>(value) : nullptr;
                roms.at(i) = bytes != nullptr && bytes->size() == romSize ? *bytes : Rom(romSize);
            }
            m_read = roms;
            m_form = roms;
            m_error = ErrorInfo();
            m_status = tr("Slots read.");
            emit changed();
        });
    if (submitted) {
        m_busy = true;
        m_status = tr("Reading the 1-Wire slots…");
        emit changed();
    }
}

void StickerW1SlotsViewModel::scan() {
    if (!canRead()) {
        return;
    }
    const QPointer<StickerW1SlotsViewModel> self(this);
    const bool submitted = m_sticker->submit<std::vector<Rom>>(
        QStringLiteral("w1-scan"), [](sticker::StickerClient& client) { return client.w1Scan(); },
        [this, self](Result<std::vector<Rom>> roms) {
            if (!self) {
                return;
            }
            m_busy = false;
            if (!roms) {
                m_error = ErrorInfo(roms.error());
                emit changed();
                return;
            }
            m_scanned.clear();
            for (Rom& rom : *roms) {
                if (m_scanned.size() < maxScanned && rom.size() == romSize && !isEmpty(rom)) {
                    m_scanned.push_back(std::move(rom));
                }
            }
            m_scannedOnce = true;
            m_status = m_scanned.empty() ? tr("No 1-Wire device found.")
                                         : tr("1-Wire devices found: %1").arg(m_scanned.size());
            emit changed();
        });
    if (submitted) {
        m_busy = true;
        m_status = tr("Scanning the 1-Wire bus…");
        emit changed();
    }
}

void StickerW1SlotsViewModel::assign(int slot, const QString& rom) {
    if (!m_read || slot < 1 || std::cmp_greater(slot, slotCount)) {
        return;
    }
    const auto it =
        std::ranges::find_if(m_scanned, [&rom](const Rom& r) { return romText(r) == rom; });
    if (it == m_scanned.end()) {
        return; // only a scanned ROM
    }
    for (Rom& other : m_form) {
        if (other == *it) {
            other = Rom(romSize); // a ROM sits in one slot at most
        }
    }
    m_form.at(static_cast<std::size_t>(slot - 1)) = *it;
    m_status.clear();
    emit changed();
}

void StickerW1SlotsViewModel::clear(int slot) {
    if (!m_read || slot < 1 || std::cmp_greater(slot, slotCount)) {
        return;
    }
    m_form.at(static_cast<std::size_t>(slot - 1)) = Rom(romSize);
    m_status.clear();
    emit changed();
}

void StickerW1SlotsViewModel::swap(int first, int second) {
    if (!m_read || first < 1 || second < 1 || std::cmp_greater(first, slotCount) ||
        std::cmp_greater(second, slotCount) || first == second) {
        return;
    }
    std::swap(m_form.at(static_cast<std::size_t>(first - 1)),
              m_form.at(static_cast<std::size_t>(second - 1)));
    m_status.clear();
    emit changed();
}

void StickerW1SlotsViewModel::save() {
    if (!canSave() || !m_read) {
        return;
    }
    sticker::proto::ConfigValues changes;
    for (std::size_t i = 0; i < slotCount; ++i) {
        if (m_form.at(i) != m_read->at(i)) {
            changes.set(ConfigGroup::Sensors, romSetting(i)->field, m_form.at(i));
        }
    }
    qCInfo(lcGui) << "STICKER 1-Wire: writing" << changes.fieldCount() << "slots";
    const QPointer<StickerW1SlotsViewModel> self(this);
    const std::array<Rom, slotCount> sent = m_form;
    const bool submitted = m_sticker->submit<sticker::SetParamResult>(
        QStringLiteral("w1-save"),
        [changes](sticker::StickerClient& client) { return client.setParam(changes, true); },
        [this, self, sent](Result<sticker::SetParamResult> result) {
            if (!self) {
                return;
            }
            setBusy(false, {});
            if (!result) {
                m_error = ErrorInfo(result.error());
                emit changed();
                return;
            }
            m_read = sent;
            const bool back = result->restart && result->restart->backOnline;
            m_status = back ? tr("Saved. The STICKER restarted with the new slots.")
                            : tr("Saved. The STICKER has not answered after its restart yet.");
            if (back && !m_sticker.isNull()) {
                m_sticker->restarted(); // signal: the pages read again
            }
            emit changed();
        });
    if (submitted) {
        m_error = ErrorInfo();
        setBusy(true, tr("Writing the 1-Wire slots"));
        m_status = tr("Writing the slots; the STICKER restarts…");
        emit changed();
    }
}

void StickerW1SlotsViewModel::revert() {
    if (m_read) {
        m_form = *m_read;
        m_status.clear();
        emit changed();
    }
}

bool StickerW1SlotsViewModel::guardLeave(const QString& action) {
    if (!hasChanges()) {
        return true;
    }
    emit discardConfirmationNeeded(action, unsavedText());
    return false;
}

void StickerW1SlotsViewModel::confirmDiscard(const QString& action) {
    revert();
    if (action == QLatin1String("read") && canRead()) {
        doRead();
    } else if (action == QLatin1String("back")) {
        emit backRequested();
    }
}

void StickerW1SlotsViewModel::dismissError() {
    m_error = ErrorInfo();
    emit changed();
}

void StickerW1SlotsViewModel::finish(const QString& status) {
    m_status = status;
    emit changed();
}

} // namespace hwio::gui
