#include "viewmodels/sticker_info_view_model.h"

#include "hwio/core/result.h"
#include "hwio/sticker/proto/messages.h"
#include "hwio/sticker/sticker_client.h"
#include "viewmodels/device_tab_view_model.h"
#include "viewmodels/error_info.h"
#include "viewmodels/sticker_tab_view_model.h"
#include "viewmodels/sticker_texts.h"

#include <QDateTime>
#include <QLocale>
#include <QObject>
#include <QString>
#include <QStringLiteral>
#include <QVariantList>
#include <QVariantMap>
#include <QtContainerFwd>

#include <cstdint>
#include <optional>
#include <utility>

namespace hwio::gui {

namespace {

QVariantMap row(const QString& label, const QString& value) {
    return {{QStringLiteral("label"), label}, {QStringLiteral("value"), value}};
}

} // namespace

StickerInfoViewModel::StickerInfoViewModel(DeviceTabViewModel* tab)
    : QObject(tab), m_tab(tab), m_sticker(tab != nullptr ? tab->sticker() : nullptr) {
    if (!m_sticker.isNull()) {
        connect(m_sticker, &StickerTabViewModel::ready, this, &StickerInfoViewModel::readAgain);
        connect(m_sticker, &StickerTabViewModel::resumed, this, &StickerInfoViewModel::readAgain);
        connect(m_sticker, &StickerTabViewModel::restarted, this, &StickerInfoViewModel::readAgain);
        connect(m_sticker, &StickerTabViewModel::changed, this, [this] {
            if (m_sticker->state() == StickerTabViewModel::Idle) {
                clear(); // another STICKER (the tab chooses again)
            }
            changed(); // signal: canRead, the header (name)
        });
    }
}

void StickerInfoViewModel::clear() {
    if (!m_info && !m_radio && !m_telemetry && !m_error.valid()) {
        return;
    }
    m_info.reset();
    m_radio.reset();
    m_telemetry.reset();
    m_measuredAt = {};
    m_error = ErrorInfo();
}

bool StickerInfoViewModel::canRead() const {
    if (m_sticker.isNull() || m_reading || m_measuring) {
        return false;
    }
    // Without a session (stopped, or handed to another tab): [Read again] opens a new one.
    return m_sticker->canRun() || (!m_sticker->hasSession() && !m_sticker->stopping() &&
                                   (m_sticker->state() == StickerTabViewModel::Stopped ||
                                    m_sticker->state() == StickerTabViewModel::Absent));
}

bool StickerInfoViewModel::canMeasure() const {
    return !m_sticker.isNull() && m_sticker->canRun() && !m_reading && !m_measuring;
}

QVariantList StickerInfoViewModel::headerRows() const {
    QVariantList rows;
    if (m_sticker.isNull() || !m_sticker->basicInfo()) {
        return rows;
    }
    const sticker::proto::BasicInfo& basic = *m_sticker->basicInfo();
    if (!m_sticker->name().isEmpty()) {
        rows.append(row(tr("Name"), m_sticker->name()));
    }
    rows.append(row(tr("Serial number"), QString::number(basic.serialNumber)));
    rows.append(row(tr("Firmware"), sticker_texts::firmwareText(basic)));
    rows.append(row(tr("Configuration version"), QString::number(basic.configVersion)));
    if (!m_info) {
        return rows;
    }
    const std::uint32_t status = m_info->deviceStatus.value_or(0);
    rows.append(row(tr("Claim"), sticker_texts::claimActive(status) ? tr("Open for claiming")
                                                                    : tr("Not open for claiming")));
    if (m_info->battery) {
        rows.append(row(tr("Battery"), sticker_texts::voltsText(*m_info->battery)));
    }
    const std::uint32_t fault = m_info->faultReason.value_or(0);
    rows.append(row(tr("Last fault"), fault == 0 ? tr("None") : tr("Code %1").arg(fault)));
    return rows;
}

QVariantList StickerInfoViewModel::flags() const {
    return m_info ? sticker_texts::statusFlags(m_info->deviceStatus.value_or(0)) : QVariantList();
}

QVariantList StickerInfoViewModel::radioRows() const {
    return m_radio ? sticker_texts::radioRows(*m_radio) : QVariantList();
}

QVariantList StickerInfoViewModel::sensorRows() const {
    return m_telemetry ? sticker_texts::telemetryRows(*m_telemetry) : QVariantList();
}

QString StickerInfoViewModel::measuredText() const {
    if (!m_measuredAt.isValid()) {
        return {};
    }
    return tr("Measured at %1").arg(QLocale().toString(m_measuredAt.time(), QLocale::LongFormat));
}

void StickerInfoViewModel::readAgain() {
    if (!m_sticker.isNull() && !m_sticker->hasSession() && canRead()) {
        m_sticker->readAgain(); // a new session; ready() reads the info
        return;
    }
    if (m_sticker.isNull() || !m_sticker->canRun() || m_reading) {
        return;
    }
    m_reading = true;
    m_error = ErrorInfo();
    changed(); // signal
    const QPointer<StickerInfoViewModel> self(this);
    (void)m_sticker->submit<sticker::proto::Info>(
        QStringLiteral("info"), [](sticker::StickerClient& client) { return client.info(); },
        [this, self](Result<sticker::proto::Info> info) {
            if (!self) {
                return;
            }
            if (info) {
                m_info = std::move(*info);
            } else {
                m_error = ErrorInfo(info.error());
            }
            changed(); // signal
        });
    (void)m_sticker->submit<sticker::proto::RadioState>(
        QStringLiteral("radio-state"),
        [](sticker::StickerClient& client) { return client.radioState(); },
        [this, self](Result<sticker::proto::RadioState> radio) {
            if (!self) {
                return;
            }
            m_reading = false;
            if (radio) {
                m_radio = std::move(*radio);
            } else if (!m_error.valid()) {
                m_error = ErrorInfo(radio.error());
            }
            changed(); // signal
        });
}

void StickerInfoViewModel::measureNow() {
    if (!canMeasure()) {
        return;
    }
    m_measuring = true;
    m_error = ErrorInfo();
    changed(); // signal
    const QPointer<StickerInfoViewModel> self(this);
    (void)m_sticker->submit<sticker::proto::Telemetry>(
        QStringLiteral("sample"), [](sticker::StickerClient& client) { return client.sample(); },
        [this, self](Result<sticker::proto::Telemetry> telemetry) {
            if (!self) {
                return;
            }
            m_measuring = false;
            if (telemetry) {
                m_telemetry = std::move(*telemetry);
                m_measuredAt = QDateTime::currentDateTime();
            } else {
                m_error = ErrorInfo(telemetry.error());
            }
            changed(); // signal
        });
}

void StickerInfoViewModel::dismissError() {
    m_error = ErrorInfo();
    changed(); // signal
}

} // namespace hwio::gui
