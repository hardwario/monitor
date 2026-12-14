#include "viewmodels/jlink_use_controller.h"

#include "gui_log.h"
#include "hwio/core/error.h"
#include "hwio/core/json.h"
#include "hwio/core/result.h"
#include "settings_store.h"
#include "viewmodels/error_info.h"
#include "wizard/setup_wizard.h"

#include <QLoggingCategory>
#include <QObject>
#include <QString>
#include <QStringLiteral>

#include <functional>
#include <optional>
#include <utility>

namespace hwio::gui {

JLinkUseController::JLinkUseController(SettingsStore& store, std::function<bool()> softwarePresent,
                                       QObject* parent)
    : QObject(parent), m_store(store), m_softwarePresent(std::move(softwarePresent)) {
    connect(&m_store, &SettingsStore::valueChanged, this, [this](const QString& key) {
        if (key == useKey || key == offerKey) {
            reload();
        }
    });
}

QString JLinkUseController::offerText() const {
    if (!m_offer) {
        return {};
    }
    return *m_offer == DetectionSource::Software
               ? tr("J-Link Software is installed. Turn on J-Link support?")
               : tr("A J-Link probe is connected. Turn on J-Link support?");
}

bool JLinkUseController::softwarePresent() const {
    return m_softwarePresent && m_softwarePresent();
}

bool JLinkUseController::detectionWanted() const noexcept {
    return !m_enabled && m_offersEnabled && !m_offeredThisRun;
}

Status JLinkUseController::store(bool on) {
    if (!on) {
        // ADR-0517: the user turned J-Link off (Settings, Welcome "No", "I don't use a J-Link"):
        // no offer for the rest of this run (set before the write: valueChanged → reload()); the
        // next start offers again (unless "Don't ask again").
        m_offeredThisRun = true;
        setOffer(std::nullopt);
    }
    Status status = m_store.setValue(useKey, on ? onValue : offValue); // valueChanged → reload()
    if (!status) {
        qCWarning(lcGui) << "JLinkUse: could not store" << useKey
                         << toQString(status.error().detail);
        writeFailed(toQString(status.error().message)); // signal
    }
    apply(on, true); // for this run, even when the write failed (not asked again)
    return status;
}

void JLinkUseController::setEnabled(bool on) {
    if (on == m_enabled && m_asked) {
        return;
    }
    if (const Status status = store(on); !status) {
        qCInfo(lcGui) << "JLinkUse: applies for this run only"; // reported by writeFailed
    }
}

void JLinkUseController::turnOn() {
    const bool wasEnabled = m_enabled;
    setEnabled(true);
    if (!wasEnabled && !softwarePresent()) {
        qCInfo(lcGui) << "JLinkUse: J-Link Software not found, the setup wizard opens (D9)";
        softwareNeeded(); // signal
    }
}

void JLinkUseController::acceptOffer() {
    setOffer(std::nullopt);
    turnOn();
}

void JLinkUseController::dismissOffer(bool permanently) {
    setOffer(std::nullopt);
    if (!permanently) {
        return; // [Not now]: no offer until the next start (m_offeredThisRun stays)
    }
    if (const Status status = m_store.setValue(offerKey, false); !status) {
        qCWarning(lcGui) << "JLinkUse: could not store" << offerKey
                         << toQString(status.error().detail);
        writeFailed(toQString(status.error().message)); // signal
    }
    setOffersEnabled(false); // for this run, even when the write failed
}

void JLinkUseController::reportDetected(DetectionSource source) {
    if (!detectionWanted()) {
        return;
    }
    qCInfo(lcGui) << "JLinkUse: offer -"
                  << (source == DetectionSource::Software ? "J-Link Software"
                                                          : "SEGGER USB device");
    m_offeredThisRun = true;
    setOffer(source);
    updateDetectionWanted();
}

bool JLinkUseController::offersTurnOnFor(const ErrorInfo& error) const {
    if (m_enabled || !error.valid()) {
        return false;
    }
    const QString wizard = error.wizard();
    if (wizard == QStringLiteral("connect-device") || wizard == QStringLiteral("flash-firmware") ||
        wizard == QStringLiteral("lte-update") || wizard == QStringLiteral("lrw-update")) {
        return true;
    }
    if (wizard == QStringLiteral("first-run-setup")) {
        const std::optional<ErrorCode> code = errorCodeFromId(toStdString(error.code()));
        return code.has_value() && !SetupWizard::startStepFor(*code).isEmpty();
    }
    return false;
}

void JLinkUseController::reload() {
    const QString stored = m_store.value(useKey).toString();
    const bool asked = stored == onValue || stored == offValue;
    apply(!asked || stored == onValue, asked);
    // A missing or invalid value is the default (true).
    setOffersEnabled(m_store.value(offerKey).toBool());
}

void JLinkUseController::resetRun() {
    setOffer(std::nullopt);
    m_offeredThisRun = false;
    updateDetectionWanted();
}

void JLinkUseController::retranslate() {
    if (m_offer) {
        offerChanged(); // signal
    }
}

void JLinkUseController::apply(bool enabled, bool asked) {
    if (enabled == m_enabled && asked == m_asked) {
        return;
    }
    const bool enabledChange = enabled != m_enabled;
    m_enabled = enabled;
    m_asked = asked;
    if (enabledChange) {
        qCInfo(lcGui) << "JLinkUse:" << (enabled ? "on" : "off");
    }
    if (m_enabled) {
        setOffer(std::nullopt); // turned on in any way: the offer is answered
    }
    enabledChanged(); // signal
    updateDetectionWanted();
}

void JLinkUseController::setOffer(std::optional<DetectionSource> source) {
    if (source == m_offer) {
        return;
    }
    m_offer = source;
    offerChanged(); // signal
}

void JLinkUseController::setOffersEnabled(bool on) {
    if (on == m_offersEnabled) {
        return;
    }
    m_offersEnabled = on;
    if (!on) {
        setOffer(std::nullopt);
    }
    offersEnabledChanged(); // signal
    updateDetectionWanted();
}

void JLinkUseController::updateDetectionWanted() {
    const bool wanted = detectionWanted();
    if (wanted != m_detectionWanted) {
        m_detectionWanted = wanted;
        detectionWantedChanged(); // signal
    }
}

} // namespace hwio::gui
