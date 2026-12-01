#pragma once

// StickerInfoViewModel - the Info page of a STICKER tab
// (plan/features/0042-sticker-nfc-gui-core.md, "STICKER tab — Info"; the Manager's "Device info").
//
// Header card: name (key file), serial, firmware, configuration version, claim state, the device
// status flags as chips, battery and last fault (get_info, paged) with "Read again"; the radio
// state card (get_radio_state); the sensors card (`sample` on demand: "Measure now"). Read when the
// tab's keys were handed to the session (StickerTabViewModel::ready), when the STICKER is back on
// the reader and after a restarting command. The last read values stay while the STICKER is away
// (read-only). No protocol logic in QML: rows are {label, value} maps.
//
// Ownership: a page view model, child of its DeviceTabViewModel (Qt parent). GUI thread only.

#include "hwio/sticker/proto/messages.h"
#include "viewmodels/error_info.h"

#include <QDateTime>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QVariantList>
#include <QtQmlIntegration>

#include <optional>

namespace hwio::gui {

class DeviceTabViewModel;
class StickerTabViewModel;

class StickerInfoViewModel : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Owned by DeviceTabViewModel")

    Q_PROPERTY(QVariantList headerRows READ headerRows NOTIFY changed) // [{label, value}]
    Q_PROPERTY(QVariantList flags READ flags NOTIFY changed)           // [{id, text, warning}]
    Q_PROPERTY(QVariantList radioRows READ radioRows NOTIFY changed)
    Q_PROPERTY(QVariantList sensorRows READ sensorRows NOTIFY changed)
    Q_PROPERTY(bool hasInfo READ hasInfo NOTIFY changed)
    Q_PROPERTY(bool hasRadio READ hasRadio NOTIFY changed)
    Q_PROPERTY(bool reading READ reading NOTIFY changed)
    Q_PROPERTY(bool measuring READ measuring NOTIFY changed)
    // "Measured at 10:12:03" ("" = not measured yet).
    Q_PROPERTY(QString measuredText READ measuredText NOTIFY changed)
    // [Read again]: the STICKER can be asked now, or a new session can be opened (the tab's
    // session was stopped or handed on); [Measure now]: canMeasure.
    Q_PROPERTY(bool canRead READ canRead NOTIFY changed)
    Q_PROPERTY(bool canMeasure READ canMeasure NOTIFY changed)
    Q_PROPERTY(hwio::gui::ErrorInfo error READ error NOTIFY changed)

public:
    static constexpr const char* pageId = "sticker-info";

    explicit StickerInfoViewModel(DeviceTabViewModel* tab);

    [[nodiscard]] QVariantList headerRows() const;
    [[nodiscard]] QVariantList flags() const;
    [[nodiscard]] QVariantList radioRows() const;
    [[nodiscard]] QVariantList sensorRows() const;
    [[nodiscard]] bool hasInfo() const noexcept { return m_info.has_value(); }
    [[nodiscard]] bool hasRadio() const noexcept { return m_radio.has_value(); }
    [[nodiscard]] bool reading() const noexcept { return m_reading; }
    [[nodiscard]] bool measuring() const noexcept { return m_measuring; }
    [[nodiscard]] QString measuredText() const;
    [[nodiscard]] bool canRead() const;
    [[nodiscard]] bool canMeasure() const;
    [[nodiscard]] ErrorInfo error() const { return m_error; }

    // get_info and get_radio_state.
    Q_INVOKABLE void readAgain();
    // sample: every sensor now (also transmitted over LoRaWAN by the firmware).
    Q_INVOKABLE void measureNow();
    Q_INVOKABLE void dismissError();

signals:
    void changed();

private:
    void clear();

    QPointer<DeviceTabViewModel> m_tab;
    QPointer<StickerTabViewModel> m_sticker;
    std::optional<sticker::proto::Info> m_info;
    std::optional<sticker::proto::RadioState> m_radio;
    std::optional<sticker::proto::Telemetry> m_telemetry;
    QDateTime m_measuredAt;
    bool m_reading = false;
    bool m_measuring = false;
    ErrorInfo m_error;
};

} // namespace hwio::gui
