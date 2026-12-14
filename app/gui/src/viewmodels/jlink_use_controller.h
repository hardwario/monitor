#pragma once

// JLinkUseController - "Will you use a J-Link?" (plan/features/0078-first-start-jlink-question.md;
// ADR-0506, ADR-0507, ADR-0508).
//
// Reads and writes ui/useJLink ("on" | "off"; missing or "" = not asked yet) and ui/offerJLink
// (bool, default true). While the key is missing J-Link counts as on (Yes is the preselection;
// read-only settings: on for the run). The setup wizard's Welcome step asks it (D3, D4); the
// Settings switch (Settings › General) and the auto-detect offer (D18, D19) change it later.
// Turning it on by the user (turnOn, acceptOffer) opens the setup wizard at the J-Link Software
// step when the quick lookup does not find J-Link Software (D9, softwareNeeded). A failed write
// keeps the choice for this run and reports writeFailed (as UiModeController).
//
// The offer (banner "J-Link detected. Turn on J-Link support?"): reportDetected() raises it at
// most once per run while J-Link is off and offers are on; [Not now] (dismissOffer(false)) hides
// it until the next start, [Don't ask again] (dismissOffer(true)) stores ui/offerJLink = false.
// detectionWanted() tells the watcher (start-up / window activation check, USB hot-plug monitor)
// whether it should run.
//
// `softwarePresent` is the quick lookup (locateLibrary, file system only, no library load; D1,
// D2), called live every time; tests inject their own.
//
// Ownership: child of AppViewModel (Qt parent, created in its constructor). GUI thread only.

#include "hwio/core/result.h"
#include "viewmodels/error_info.h"

#include <QObject>
#include <QString>
#include <QStringLiteral>
#include <QtQmlIntegration>

#include <cstdint>
#include <functional>
#include <optional>

namespace hwio::gui {

class SettingsStore;

class JLinkUseController : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Owned by AppViewModel")

    // J-Link pages, settings and the J-Link view are shown (missing key: true).
    Q_PROPERTY(bool enabled READ enabled NOTIFY enabledChanged)
    // ui/useJLink is stored (the question was answered or J-Link Software was found).
    Q_PROPERTY(bool asked READ asked NOTIFY enabledChanged)
    // ui/offerJLink: the auto-detect offer may be shown.
    Q_PROPERTY(bool offersEnabled READ offersEnabled NOTIFY offersEnabledChanged)
    // The banner is shown, with this text (translated).
    Q_PROPERTY(bool offer READ offer NOTIFY offerChanged)
    Q_PROPERTY(QString offerText READ offerText NOTIFY offerChanged)

public:
    // What was found by the watcher (the banner text).
    enum class DetectionSource : std::uint8_t { Software, UsbDevice };

    static inline const QString useKey = QStringLiteral("ui/useJLink");
    static inline const QString offerKey = QStringLiteral("ui/offerJLink");
    static inline const QString onValue = QStringLiteral("on");
    static inline const QString offValue = QStringLiteral("off");

    // On, not asked until reload() reads the keys from `store` (call it once
    // AppViewModel::registerShellKeys has registered them). `softwarePresent` must not be empty.
    JLinkUseController(SettingsStore& store, std::function<bool()> softwarePresent,
                       QObject* parent);

    [[nodiscard]] bool enabled() const noexcept { return m_enabled; }
    [[nodiscard]] bool asked() const noexcept { return m_asked; }
    [[nodiscard]] bool offersEnabled() const noexcept { return m_offersEnabled; }
    [[nodiscard]] bool offer() const noexcept { return m_offer.has_value(); }
    [[nodiscard]] QString offerText() const;
    // The quick lookup of J-Link Software (no library load).
    [[nodiscard]] bool softwarePresent() const;
    // The auto-detect watcher should run: J-Link off, offers on, no offer made in this run.
    [[nodiscard]] bool detectionWanted() const noexcept;

    // Applies and stores the choice (the setup wizard, the start-up check): no D9. The choice
    // applies for this run even when the write fails (the error is returned and reported).
    [[nodiscard]] Status store(bool on);
    // QML / Settings: as store(); a failed write is reported by writeFailed.
    Q_INVOKABLE void setEnabled(bool on);
    // The user turns J-Link on (Settings switch, [Turn on J-Link] of an error or of Choose
    // device): setEnabled(true), then softwareNeeded when J-Link Software is not found (D9).
    Q_INVOKABLE void turnOn();
    // The banner: [Turn on] = turnOn(); [Not now] = dismissOffer(false) (until the next start);
    // [Don't ask again] = dismissOffer(true) (ui/offerJLink = false).
    Q_INVOKABLE void acceptOffer();
    Q_INVOKABLE void dismissOffer(bool permanently);
    // The watcher found J-Link Software or a SEGGER USB device: the offer, once per run, while
    // detectionWanted().
    void reportDetected(DetectionSource source);
    // ErrorPanel (D13): [Turn on J-Link] next to "Help me fix this" - J-Link is off and the
    // error's wizard is J-Link only (connect-device, flash-firmware, lte-update, lrw-update,
    // first-run-setup at a J-Link step).
    Q_INVOKABLE [[nodiscard]] bool offersTurnOnFor(const hwio::gui::ErrorInfo& error) const;

    // Reads the keys (at the start, when they change through the store; tests).
    void reload();
    // Tests (one test file plays several starts): forgets the offer made in this run.
    void resetRun();
    // The language changed: offerText again.
    void retranslate();

signals:
    void enabledChanged();
    void offersEnabledChanged();
    void offerChanged();
    void detectionWantedChanged();
    // Turned on by the user and J-Link Software was not found: AppViewModel opens the setup
    // wizard at the J-Link Software step (D9).
    void softwareNeeded();
    // A write of ui/useJLink or ui/offerJLink failed; `message` is the error message (translated).
    void writeFailed(const QString& message);

private:
    void apply(bool enabled, bool asked);
    void setOffer(std::optional<DetectionSource> source);
    void setOffersEnabled(bool on);
    void updateDetectionWanted();

    SettingsStore& m_store;
    std::function<bool()> m_softwarePresent;
    bool m_enabled = true;
    bool m_asked = false;
    bool m_offersEnabled = true;
    bool m_offeredThisRun = false; // an offer was raised (at most one per run)
    bool m_detectionWanted = false;
    std::optional<DetectionSource> m_offer;
};

} // namespace hwio::gui
