#include "viewmodels/flash_view_model.h"

#include "gui_log.h"
#include "hwio/core/docs_urls.h"
#include "hwio/core/error.h"
#include "hwio/core/json.h"
#include "hwio/core/localized_text.h"
#include "hwio/core/result.h"
#include "hwio/device/device_session.h"
#include "hwio/device/lrw_update_procedure.h"
#include "hwio/device/operation.h"
#include "hwio/device/profile.h"
#include "hwio/firmware/designated_firmware.h"
#include "hwio/firmware/firmware_image.h"
#include "hwio/firmware/program_progress.h"
#include "pages/firmware_services.h"
#include "viewmodels/dependency_status.h"
#include "viewmodels/device_tab_view_model.h"
#include "viewmodels/error_info.h"
#include "viewmodels/firmware_source_view_model.h"
#include "viewmodels/settings_view_model.h"
#include "viewmodels/ui_mode.h"
#include "viewmodels/ui_mode_controller.h"
#include "workers/firmware_loader.h"

#include <QCoreApplication>
#include <QLatin1Char>
#include <QLocale>
#include <QLoggingCategory>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QStringList>
#include <QStringLiteral>
#include <QUrl>
#include <QVariantList>
#include <QVariantMap>
#include <QtContainerFwd>
#include <QtCore/qnamespace.h>
#include <QtTypes>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace hwio::gui {

namespace {

using device::OperationKind;
using firmware::ProgramPhase;
using Kind = FirmwareSourceViewModel::Kind;

bool isFlashKind(OperationKind kind) {
    return kind == OperationKind::Flash || kind == OperationKind::LteBundle ||
           kind == OperationKind::Modem;
}

QString secondsText(std::chrono::milliseconds duration) {
    const double seconds = static_cast<double>(duration.count()) / 1000.0;
    return seconds < 10.0 ? QLocale().toString(seconds, 'f', 1)
                          : QLocale().toString(static_cast<qlonglong>(std::lround(seconds)));
}

QString elapsedText(std::chrono::milliseconds elapsed) {
    const auto total = std::chrono::duration_cast<std::chrono::seconds>(elapsed).count();
    return QStringLiteral("%1:%2").arg(total / 60).arg(total % 60, 2, 10, QLatin1Char('0'));
}

// A LoRaWAN module request without firmware (Reset, Erase, Unlock).
device::LrwUpdateProcedure::Request lrwRequest(device::LrwUpdateProcedure::Action action) {
    return device::LrwUpdateProcedure::Request{
        .action = action, .image = nullptr, .name = {}, .options = {}};
}

QString partNames(const device::TargetProfile& target) {
    QStringList names;
    for (const device::ChipPart& part : target.parts) {
        names.append(toQString(part.displayName));
    }
    return names.join(QStringLiteral(" / "));
}

} // namespace

FlashViewModel::FlashViewModel(DeviceTabViewModel* tab, FirmwareServices& services,
                               UiModeController& mode)
    : QObject(tab), m_tab(tab), m_services(services), m_mode(mode),
      // Qt parent ownership: this object.
      // NOLINTNEXTLINE(cppcoreguidelines-owning-memory)
      m_source(new FirmwareSourceViewModel(
          services,
          [tab]() -> const device::DeviceProfile* {
              return device::ProfileRegistry::find(toStdString(tab->profileId()));
          },
          this)) {
    connect(m_source, &FirmwareSourceViewModel::sourceChanged, this, [this] {
        if (needsNrfUtil()) {
            m_services.dependencies()->ensureChecked();
        }
        stateChanged(); // signal
    });
    connect(m_source, &FirmwareSourceViewModel::allowUicrChanged, this,
            &FlashViewModel::stateChanged);
    connect(m_source, &FirmwareSourceViewModel::kindSuggestionAccepted, this,
            &FlashViewModel::setKind);
    connect(m_tab, &DeviceTabViewModel::sessionChanged, this, &FlashViewModel::onSessionChanged);
    connect(m_tab, &DeviceTabViewModel::busyChanged, this, &FlashViewModel::stateChanged);
    connect(m_tab, &DeviceTabViewModel::stateChanged, this, &FlashViewModel::stateChanged);
    connect(m_tab, &DeviceTabViewModel::configurationChanged, this, [this] {
        m_source->setStm32TargetId(m_tab->consoleTargetId()); // plan 0039: the tab's chip
        m_eraseChip = false;
        m_keepEeprom = true;
        optionsChanged(); // signal
        applyDefaultKind();
        // Another device: the maintenance MCU goes back to the console target and a revealed
        // [Recover…] is hidden again (plan 0033).
        m_maintenanceTarget = m_tab->consoleTargetId();
        m_revealedRecover.clear();
        m_source->setDeviceSerial({}); // ADR-0381: another device
        kindChanged();                 // signal
        textsChanged();                // signal: the MCU names of the profile
        maintenanceChanged();          // signal
        stateChanged();                // signal
    });
    // Plan 0045 (ADR-0360): the expert actions follow the user mode.
    connect(&m_mode, &UiModeController::modeChanged, this, &FlashViewModel::onExpertActionsChanged);
    connect(m_services.dependencies(), &DependencyStatus::nrfUtilChanged, this,
            &FlashViewModel::stateChanged);
    // 0021 (ADR-0166): "In the device" and, after an application flash, "Now in the device".
    connect(m_tab, &DeviceTabViewModel::deviceInfoChanged, this,
            &FlashViewModel::onDeviceInfoChanged);
    m_deviceInfoDeadline.setSingleShot(true);
    m_deviceInfoDeadline.setInterval(deviceInfoWindow);
    connect(&m_deviceInfoDeadline, &QTimer::timeout, this, [this] { m_deviceInfoRetry.stop(); });
    m_deviceInfoRetry.setInterval(deviceInfoRetryInterval);
    connect(&m_deviceInfoRetry, &QTimer::timeout, this, [this] { m_tab->refreshDeviceInfo(); });
    connect(m_tab, &DeviceTabViewModel::consoleAttached, this, [this] {
        if (std::exchange(m_awaitingAttach, false)) {
            startDeviceInfoWindow();
        }
    });
    connect(&m_services, &FirmwareServices::languageChanged, this, &FlashViewModel::retranslate);

    m_source->setStm32TargetId(m_tab->consoleTargetId());
    m_source->setExpertFirmwareShown(expertActions()); // plan 0058 (D7)
    applyDefaultKind();
    m_source->setKind(m_kind);
    m_maintenanceTarget = m_tab->consoleTargetId();
    onSessionChanged();
}

FlashViewModel::~FlashViewModel() {
    for (const QMetaObject::Connection& connection : m_sessionConnections) {
        disconnect(connection);
    }
}

// ---- kind ---------------------------------------------------------------------------------------

bool FlashViewModel::kindAllowed(Kind kind) const {
    // Plan 0039: a device without a console (STM32 chip) has only the STM32 card; the Nordic
    // devices have the application and LTE cards.
    // Plan 0058 (ADR-0405): so has a device whose console target is an STM32 (the STICKER over
    // J-Link).
    const device::DeviceProfile* deviceProfile = profile();
    const bool chipDevice = deviceProfile != nullptr && !device::hasConsole(*deviceProfile);
    if (chipDevice || stm32ConsoleTab()) {
        return kind == FirmwareSourceViewModel::Stm32Firmware;
    }
    if (kind == FirmwareSourceViewModel::LrwFirmware) {
        // Plan 0040: the third card where the device has the LoRaWAN module.
        return isGuidedTarget(FirmwareSourceViewModel::targetIdFor(kind));
    }
    return kind != FirmwareSourceViewModel::Stm32Firmware;
}

void FlashViewModel::setKind(int kind) {
    if (kind < FirmwareSourceViewModel::AppFirmware ||
        kind > FirmwareSourceViewModel::LrwFirmware || m_running ||
        !kindAllowed(static_cast<Kind>(kind))) {
        return;
    }
    m_kindChosen = true;
    if (static_cast<Kind>(kind) == m_kind) {
        return;
    }
    m_kind = static_cast<Kind>(kind);
    m_source->setKind(m_kind);
    if (needsNrfUtil()) {
        m_services.dependencies()->ensureChecked();
    }
    kindChanged();  // signal
    stateChanged(); // signal
}

void FlashViewModel::applyDefaultKind() {
    if (m_tab->choosing()) {
        return;
    }
    if (!kindAllowed(m_kind)) {
        m_kindChosen = false; // another device: its own cards
    }
    if (m_kindChosen) {
        return;
    }
    if (kindAllowed(FirmwareSourceViewModel::Stm32Firmware)) {
        m_kind = FirmwareSourceViewModel::Stm32Firmware; // plan 0039: the only card
        m_source->setKind(m_kind);
        return;
    }
    // ADR-0233: a tab always works with the console target (the application MCU), so the default
    // kind is application firmware; a kind chosen in this tab is kept for the tab's lifetime (in
    // memory only, user decision 2026-10-16).
    m_kind = FirmwareSourceViewModel::AppFirmware;
    m_source->setKind(m_kind);
}

QString FlashViewModel::targetId() const { return m_source->targetId(); }

const device::DeviceProfile* FlashViewModel::profile() const {
    return device::ProfileRegistry::find(toStdString(m_tab->profileId()));
}

const device::TargetProfile* FlashViewModel::targetProfile(const QString& id) const {
    const device::DeviceProfile* deviceProfile = profile();
    return deviceProfile != nullptr ? device::findTarget(*deviceProfile, toStdString(id)) : nullptr;
}

QVariantList FlashViewModel::kinds() const {
    if (kindAllowed(FirmwareSourceViewModel::Stm32Firmware)) {
        // Plan 0039: one card for the tab's chip.
        const device::TargetProfile* chip = targetProfile(m_tab->consoleTargetId());
        const QString name = chip != nullptr ? device::targetDisplayName(*chip) : QString();
        const device::DeviceProfile* deviceProfile = profile();
        if (deviceProfile != nullptr && device::hasConsole(*deviceProfile)) {
            // Plan 0058 (C2): "STICKER firmware" - the prepared firmware or an own file.
            return {QVariantMap{
                {QStringLiteral("kind"), static_cast<int>(FirmwareSourceViewModel::Stm32Firmware)},
                {QStringLiteral("title"),
                 tr("%1 firmware").arg(device::profileDisplayName(*deviceProfile))},
                {QStringLiteral("mcu"), chip != nullptr ? partNames(*chip) : QString()},
                {QStringLiteral("accepts"),
                 tr("The prepared firmware or your own .hex / .bin file")}}};
        }
        return {QVariantMap{
            {QStringLiteral("kind"), static_cast<int>(FirmwareSourceViewModel::Stm32Firmware)},
            {QStringLiteral("title"), tr("Firmware for %1").arg(name)},
            {QStringLiteral("mcu"), chip != nullptr && !chip->parts.empty()
                                        ? device::partHint(chip->parts.front())
                                        : QString()},
            {QStringLiteral("accepts"), tr(".hex or .bin file")}}};
    }
    const device::TargetProfile* app = targetProfile(QStringLiteral("app"));
    const device::TargetProfile* lte = targetProfile(QStringLiteral("lte"));
    const auto mcu = [](const QString& title, const device::TargetProfile* target) {
        return target != nullptr && !target->parts.empty()
                   ? QStringLiteral("%1 (%2)").arg(title, partNames(*target))
                   : title;
    };
    QVariantList cards{
        QVariantMap{
            {QStringLiteral("kind"), static_cast<int>(FirmwareSourceViewModel::AppFirmware)},
            {QStringLiteral("title"), tr("Application firmware")},
            {QStringLiteral("mcu"), mcu(tr("Application MCU"), app)},
            {QStringLiteral("accepts"), tr(".hex file or catalog ID")}},
        // 0021 (ADR-0174): one LTE card for the LTE MCU application, the modem and the bundle.
        QVariantMap{
            {QStringLiteral("kind"), static_cast<int>(FirmwareSourceViewModel::LteFirmware)},
            {QStringLiteral("title"), tr("LTE firmware")},
            {QStringLiteral("mcu"), tr("%1 + modem").arg(mcu(tr("LTE MCU"), lte))},
            {QStringLiteral("accepts"), tr("The HARDWARIO LTE firmware or your own .hex / .zip")}},
    };
    if (kindAllowed(FirmwareSourceViewModel::LrwFirmware)) {
        // Plan 0040 (D3, ADR-0281): "LoRaWAN module".
        const device::TargetProfile* lrw = targetProfile(
            FirmwareSourceViewModel::targetIdFor(FirmwareSourceViewModel::LrwFirmware));
        const QString part = lrw != nullptr && !lrw->parts.empty()
                                 ? toQString(lrw->parts.front().jlinkDevice) // "STM32L072CZ"
                                 : QString();
        cards.append(QVariantMap{
            {QStringLiteral("kind"), static_cast<int>(FirmwareSourceViewModel::LrwFirmware)},
            {QStringLiteral("title"), tr("LoRaWAN module")},
            {QStringLiteral("mcu"),
             part.isEmpty() ? tr("Murata Type ABZ") : tr("Murata Type ABZ (%1)").arg(part)},
            {QStringLiteral("accepts"), tr("lora-modem for CHESTER or your own .hex / .bin")}});
    }
    return cards;
}

QString FlashViewModel::lrwCableText() const {
    const device::TargetProfile* lrw =
        targetProfile(FirmwareSourceViewModel::targetIdFor(FirmwareSourceViewModel::LrwFirmware));
    if (lrw == nullptr || lrw->connectionGuide.empty()) {
        return {};
    }
    // The connection guide's texts are QT_TRANSLATE_NOOP in context "hwio::device"; the module
    // answers only while the application MCU is held (ADR-0352).
    return QCoreApplication::translate("hwio::device",
                                       lrw->connectionGuide.front().bodySourceText) +
           QLatin1Char(' ') +
           tr("Flash first asks for the APP connector to stop the application MCU, then for the "
              "LoRaWAN module's connector.");
}

// ---- prerequisites and the Flash bar
// ----------------------------------------------------------------

bool FlashViewModel::needsNrfUtil() const {
    if (m_kind != FirmwareSourceViewModel::LteFirmware) {
        return false;
    }
    // 0021 (ADR-0174): whenever the LTE source contains modem firmware - the designated bundle
    // always does.
    if (m_source->designatedActive()) {
        return true;
    }
    const LoadedSource* loaded = m_source->loadedSource();
    return loaded != nullptr && (loaded->sourceClass == SourceClass::LteBundle ||
                                 loaded->sourceClass == SourceClass::ModemZip);
}

bool FlashViewModel::haltAvailable() const {
    if (m_kind == FirmwareSourceViewModel::LrwFirmware) {
        return false; // plan 0040: the guided flow restarts the application MCU and the module
    }
    // Not for a modem-only file (nRF Util programs the modem; nothing to halt).
    const LoadedSource* loaded = m_source->loadedSource();
    return m_kind == FirmwareSourceViewModel::AppFirmware || m_source->designatedActive() ||
           loaded == nullptr || loaded->sourceClass != SourceClass::ModemZip;
}

QString FlashViewModel::prerequisiteText() const {
    if (!needsNrfUtil()) {
        return {};
    }
    const std::optional<Error>& problem = m_services.dependencies()->nrfUtilProblem();
    if (!problem) {
        return {};
    }
    if (problem->code == ErrorCode::DependencyNrfUtilNotFound) {
        return tr("nRF Util was not found. It is needed for LTE firmware.");
    }
    return toQString(problem->message) + QLatin1Char(' ') + toQString(problem->suggestion);
}

void FlashViewModel::setHalt(bool halt) {
    if (halt == m_halt) {
        return;
    }
    m_halt = halt;
    haltChanged(); // signal
}

bool FlashViewModel::otherOperationRunning() const {
    if (m_tab->isBusy() && m_tab->busyPage() != pageId) {
        return true;
    }
    return !m_running && !m_session.isNull() && m_session->runningOperation().has_value();
}

QString FlashViewModel::cannotFlashReason() const {
    if (m_tab->choosing()) {
        return tr("Choose a device first");
    }
    if (m_kind == FirmwareSourceViewModel::LteFirmware) {
        // ADR-0234: the LTE MCU is updated by the guided procedure only.
        return tr("Use Update LTE firmware… above: the J-Link has to be moved between the "
                  "connectors.");
    }
    if (m_running || otherOperationRunning()) {
        return tr("Another operation is running");
    }
    if (QString problem = sourceProblem(); !problem.isEmpty()) {
        return problem;
    }
    if (needsNrfUtil()) {
        if (const std::optional<Error>& problem = m_services.dependencies()->nrfUtilProblem()) {
            return problem->code == ErrorCode::DependencyNrfUtilNotFound
                       ? tr("nRF Util was not found")
                       : toQString(problem->message);
        }
    }
    if (m_source->hasUicr() && !m_source->allowUicr()) {
        return tr("The firmware writes the UICR: allow it in Options");
    }
    if (m_kind == FirmwareSourceViewModel::Stm32Firmware ||
        m_kind == FirmwareSourceViewModel::LrwFirmware) {
        if (m_source->binAddressVisible() && !m_source->binAddressError().isEmpty()) {
            return tr("Enter a valid start address for the .bin file");
        }
        if (m_source->hasEeprom() && keepEeprom()) {
            return tr("The firmware writes the data EEPROM: turn off Keep data EEPROM in Options");
        }
    }
    return {};
}

QString FlashViewModel::sourceProblem() const {
    const bool lrw = m_kind == FirmwareSourceViewModel::LrwFirmware;
    switch (static_cast<FirmwareSourceViewModel::SourceState>(m_source->sourceState())) {
    case FirmwareSourceViewModel::None:
        if (m_source->designatedActive()) {
            if (m_kind == FirmwareSourceViewModel::Stm32Firmware) {
                return tr("The prepared firmware is not downloaded yet"); // plan 0058
            }
            return lrw ? tr("The LoRaWAN module firmware is not downloaded yet")
                       : tr("The LTE firmware is not downloaded yet");
        }
        return m_source->catalogAvailable() ? tr("Choose a firmware file or enter a catalog ID")
                                            : tr("Choose a firmware file");
    case FirmwareSourceViewModel::Loading:
        return tr("Loading the firmware file…");
    case FirmwareSourceViewModel::Downloading:
        return tr("Downloading the firmware…");
    case FirmwareSourceViewModel::Invalid:
        if (m_source->designatedActive()) {
            if (m_kind == FirmwareSourceViewModel::Stm32Firmware) {
                return tr("The prepared firmware could not be downloaded"); // plan 0058
            }
            return lrw ? tr("The LoRaWAN module firmware could not be downloaded")
                       : tr("The LTE firmware could not be downloaded");
        }
        return m_source->suggestedKind() >= 0 ? tr("The file does not match the chosen kind")
                                              : tr("The firmware cannot be used");
    case FirmwareSourceViewModel::Ready:
        break;
    }
    return {};
}

QString FlashViewModel::flashSummary() const {
    QString kindTitle;
    for (const QVariant& card : kinds()) {
        if (card.toMap().value(QStringLiteral("kind")).toInt() == m_kind) {
            kindTitle = card.toMap().value(QStringLiteral("title")).toString();
        }
    }
    return m_source->sourceState() == FirmwareSourceViewModel::Ready
               ? QStringLiteral("%1 · %2").arg(kindTitle, m_source->sourceName())
               : kindTitle;
}

// ---- operations
// -----------------------------------------------------------------------------------

void FlashViewModel::flash() {
    if (!canFlash() || m_kind == FirmwareSourceViewModel::LteFirmware) {
        return;
    }
    if (m_kind == FirmwareSourceViewModel::LrwFirmware) {
        flashLrw();
        return;
    }
    const LoadedSource* loaded = m_source->readySource();
    if (loaded == nullptr) {
        return;
    }
    if (m_kind == FirmwareSourceViewModel::Stm32Firmware) {
        // Plan 0039: a .bin placed at its start address; the data EEPROM only when not kept.
        LoadedSource placed = *loaded;
        placed.image = m_source->flashImage();
        if (!placed.image) {
            return;
        }
        // Plan 0058 (D8): no whole-chip erase on a target with preserved ranges.
        QString prepared;
        if (m_source->designatedActive()) {
            prepared =
                preparedLabel(m_source->currentDesignatedFirmware(), targetProfile(targetId()));
        }
        runFlash(FlashRequest{
            .kind = OperationKind::Flash,
            .targetId = targetId(),
            .source = std::move(placed),
            .options = device::FlashOptions{.halt = m_halt,
                                            .allowUicr = m_source->hasEeprom() && !keepEeprom(),
                                            .eraseAll = m_eraseChip && eraseChipAvailable()},
            .sourceName = m_source->sourceName(),
            .preparedLabel = prepared});
        return;
    }
    // 0021 (ADR-0174): the operation follows the classification of the input (ADR-0040).
    OperationKind kind = OperationKind::Flash;
    if (loaded->sourceClass == SourceClass::ModemZip) {
        kind = OperationKind::Modem;
    } else if (loaded->sourceClass == SourceClass::LteBundle) {
        kind = OperationKind::LteBundle;
    }
    runFlash(FlashRequest{
        .kind = kind,
        .targetId = targetId(),
        .source = *loaded,
        .options = device::FlashOptions{.halt = haltAvailable() && m_halt,
                                        .allowUicr = m_source->hasUicr() && m_source->allowUicr(),
                                        .guided = false},
        .sourceName = m_source->sourceName(),
        .preparedLabel = {}});
}

void FlashViewModel::flashLrw() {
    // Plan 0040 (ADR-0352): the guided procedure; a .bin placed at its start address, the data
    // EEPROM only when not kept (as on the STM32 card).
    std::shared_ptr<const firmware::FirmwareImage> image = m_source->flashImage();
    if (!image) {
        return;
    }
    openLrwWizard(device::LrwUpdateProcedure::Request{
        .action = device::LrwUpdateProcedure::Action::Flash,
        .image = std::move(image),
        .name = toStdString(m_source->sourceName()),
        .options = device::FlashOptions{.halt = false,
                                        .allowUicr = m_source->hasEeprom() && !keepEeprom(),
                                        .eraseAll = m_eraseChip}});
}

void FlashViewModel::openLrwWizard(device::LrwUpdateProcedure::Request request) {
    if (m_tab->choosing() || m_running || otherOperationRunning()) {
        return;
    }
    qCInfo(lcGui).noquote() << "Flash page: LoRaWAN module wizard requested";
    m_lrwRequest = std::move(request);
    m_tab->openWizard(QStringLiteral("lrw-update"));
    m_lrwRequest.reset(); // taken by the wizard, or the wizard could not open
}

std::optional<device::LrwUpdateProcedure::Request> FlashViewModel::takeLrwRequest() {
    return std::exchange(m_lrwRequest, std::nullopt);
}

bool FlashViewModel::isGuidedTarget(const QString& targetId) const {
    const device::DeviceProfile* deviceProfile = profile();
    return deviceProfile != nullptr && device::hasConsole(*deviceProfile) &&
           targetId == toQString(device::LrwUpdateProcedure::lrwTargetId) &&
           targetProfile(targetId) != nullptr;
}

bool FlashViewModel::resetAvailable() const { return !isGuidedTarget(m_maintenanceTarget); }

bool FlashViewModel::resetHaltAvailable() const {
    return resetAvailable() && !identityTarget(m_maintenanceTarget);
}

void FlashViewModel::runFlash(const FlashRequest& request) {
    m_lastFlash = request;
    m_lastSourceName = request.sourceName;
    m_lastPreparedLabel = request.preparedLabel;
    const std::string targetText = toStdString(request.targetId);
    const device::FlashOptions options = request.options;
    if (request.kind == OperationKind::Modem) {
        start(OperationKind::Modem, request.targetId,
              [targetText, zip = request.source.path](device::DeviceSession& session) {
                  return session.updateModem(targetText, zip);
              });
    } else if (request.kind == OperationKind::LteBundle) {
        start(
            OperationKind::LteBundle, request.targetId,
            [targetText, bundle = request.source.bundle, options](device::DeviceSession& session) {
                return session.flashLteBundle(targetText, bundle, options);
            });
    } else {
        start(OperationKind::Flash, request.targetId,
              [targetText, image = request.source.image, options](device::DeviceSession& session) {
                  return session.flash(targetText, image, options);
              });
    }
}

void FlashViewModel::reset(bool halt) {
    if (!canRunMaintenance() || !resetAvailable() || (halt && !resetHaltAvailable())) {
        return; // plan 0040 D9: no reset of the module; plan 0058: Reset only on a STICKER
    }
    const std::string target = toStdString(m_maintenanceTarget);
    m_resetHalt = halt;
    start(OperationKind::Reset, m_maintenanceTarget,
          [target, halt](device::DeviceSession& session) {
              return session.reset(target, halt ? device::ResetMode::Halt : device::ResetMode::Go);
          });
}

void FlashViewModel::eraseCode() {
    if (!canRunMaintenance() || !eraseCodeAvailable()) {
        return;
    }
    const std::string target = toStdString(m_maintenanceTarget);
    start(OperationKind::EraseCode, m_maintenanceTarget, [target](device::DeviceSession& session) {
        return session.erase(target, device::EraseScope::Code);
    });
}

void FlashViewModel::eraseAll() { runEraseAll(m_maintenanceTarget); }

void FlashViewModel::recover() { runRecover(m_maintenanceTarget); }

void FlashViewModel::runEraseAll(const QString& target, bool typedConfirmed) {
    if (!canRunMaintenance() || !eraseAllAvailable()) {
        return;
    }
    if (identityTarget(target) && !typedConfirmed) {
        // Plan 0058 (ADR-0407): only through the typed confirmation (Expert mode).
        qCWarning(lcGui).noquote() << "Flash page: erase everything on" << target
                                   << "refused without the typed confirmation";
        return;
    }
    if (isGuidedTarget(target)) {
        openLrwWizard(lrwRequest(device::LrwUpdateProcedure::Action::Erase));
        return;
    }
    start(OperationKind::EraseAll, target,
          [targetText = toStdString(target)](device::DeviceSession& session) {
              return session.erase(targetText, device::EraseScope::All);
          });
}

void FlashViewModel::runUnlock(const QString& target, bool typedConfirmed) {
    // Plan 0058 (ADR-0454): never for a family whose unlock is not verified; ADR-0407: on a target
    // with preserved ranges only through the typed confirmation.
    if (!canRunMaintenance() || !isStm32Target(target) || target != m_maintenanceTarget ||
        !recoverAvailable() || (identityTarget(target) && !typedConfirmed)) {
        return;
    }
    if (isGuidedTarget(target)) {
        openLrwWizard(lrwRequest(device::LrwUpdateProcedure::Action::Unlock));
        return;
    }
    start(OperationKind::Unlock, target,
          [targetText = toStdString(target)](device::DeviceSession& session) {
              return session.unlock(targetText);
          });
}

bool FlashViewModel::isStm32Target(const QString& targetId) const {
    const device::TargetProfile* target = targetProfile(targetId);
    return target != nullptr && target->vendor == device::ChipVendor::Stm32;
}

bool FlashViewModel::stm32() const { return isStm32Target(targetId()); }

bool FlashViewModel::identityTarget(const QString& targetId) const {
    const device::TargetProfile* target = targetProfile(targetId);
    return target != nullptr && device::destroysIdentity(*target);
}

bool FlashViewModel::unlockAvailable(const QString& targetId) const {
    const device::TargetProfile* target = targetProfile(targetId);
    return target != nullptr && device::checkUnlockAvailable(*target).has_value();
}

bool FlashViewModel::stm32ConsoleTab() const {
    const device::DeviceProfile* deviceProfile = profile();
    return deviceProfile != nullptr && device::hasConsole(*deviceProfile) &&
           isStm32Target(m_tab->consoleTargetId());
}

bool FlashViewModel::eraseChipAvailable() const {
    const device::TargetProfile* target = targetProfile(targetId());
    return stm32() && target != nullptr && target->preserved.empty();
}

bool FlashViewModel::keepEepromAvailable() const {
    const device::TargetProfile* target = targetProfile(targetId());
    return stm32() && target != nullptr && target->stm32 &&
           !target->dataEeprom.value_or(target->stm32->dataEepromArea).empty();
}

void FlashViewModel::setEraseChip(bool erase) {
    if (erase == m_eraseChip || (erase && !eraseChipAvailable())) {
        return; // plan 0058 (D8): not on a target with preserved ranges
    }
    m_eraseChip = erase;
    optionsChanged(); // signal
    stateChanged();   // signal: Keep data EEPROM changes what can be flashed
}

void FlashViewModel::setKeepEeprom(bool keep) {
    if (keep == m_keepEeprom) {
        return;
    }
    m_keepEeprom = keep;
    optionsChanged(); // signal
    stateChanged();   // signal
}

QString FlashViewModel::eraseAllText() const {
    if (identityTarget(m_maintenanceTarget)) {
        return tr("Erase everything (factory-blank)…"); // plan 0058 (ADR-0407)
    }
    return isStm32Target(m_maintenanceTarget) ? tr("Erase chip…") : tr("Erase everything…");
}

QString FlashViewModel::recoverText() const {
    if (identityTarget(m_maintenanceTarget)) {
        return tr("Unlock (erases everything)…"); // plan 0058 (ADR-0407)
    }
    return isStm32Target(m_maintenanceTarget) ? tr("Unlock (erase)…") : tr("Recover…");
}

QString FlashViewModel::eraseCodeText() const {
    // Plan 0058 (D11): "" = the page's own text ("Erase application").
    return identityTarget(m_maintenanceTarget) ? tr("Erase firmware (keeps identity)") : QString();
}

QString FlashViewModel::eraseCodeToolTip() const {
    return identityTarget(m_maintenanceTarget)
               ? tr("Erases the firmware and the stored history; the serial number, keys and "
                    "configuration are kept.")
               : QString();
}

const device::TargetProfile* FlashViewModel::foundChipTarget() const {
    if (!m_error || m_error->code != ErrorCode::TargetWrongChip || !m_chip || m_chip->devId == 0) {
        return nullptr;
    }
    const device::DeviceProfile* deviceProfile = profile();
    if (deviceProfile == nullptr || device::hasConsole(*deviceProfile)) {
        return nullptr; // a CHESTER tab never switches its targets (ADR-0233)
    }
    for (const device::TargetProfile& target : deviceProfile->targets) {
        if (device::findStm32Part(target, m_chip->devId, m_chip->flashSizeKib) != nullptr) {
            return &target;
        }
    }
    return nullptr;
}

bool FlashViewModel::unlockOffered() const {
    // Plan 0039: [Unlock…] after target.protected of an STM32 chip; plan 0058: not where the unlock
    // is not available (ADR-0454) and on a target with preserved ranges only in Expert mode.
    return m_error && m_error->code == ErrorCode::TargetProtected && isStm32Target(m_lastTarget) &&
           unlockAvailable(m_lastTarget) && (!identityTarget(m_lastTarget) || expertActions());
}

QString FlashViewModel::errorCustomActionText() const {
    if (m_opState != Failed || !m_error) {
        return {};
    }
    if (unlockOffered()) {
        return tr("Unlock…");
    }
    if (const device::TargetProfile* found = foundChipTarget()) {
        return tr("Use %1").arg(device::targetDisplayName(*found));
    }
    return {};
}

void FlashViewModel::triggerCustomAction() {
    if (m_running || m_opState != Failed || !m_error) {
        return;
    }
    if (unlockOffered()) {
        const QString target = m_lastTarget;
        dismissResult();
        m_maintenanceTarget = target;
        m_maintenanceExpanded = true;
        maintenanceChanged(); // signal
        requestConfirmation(true);
        return;
    }
    if (const device::TargetProfile* found = foundChipTarget()) {
        const QString target = toQString(found->id);
        dismissResult();
        (void)m_tab->changeTarget(target);
    }
}

void FlashViewModel::runRecover(const QString& target) {
    if (!canRunMaintenance() || !recoverAvailable() || isStm32Target(target)) {
        return; // an STM32 chip is unlocked (confirm()), never recovered
    }
    if (target == m_revealedRecover) {
        m_revealedRecover.clear(); // shown "this once" (ADR-0236)
        maintenanceChanged();      // signal
    }
    start(OperationKind::Recover, target,
          [targetText = toStdString(target)](device::DeviceSession& session) {
              return session.recover(targetText);
          });
}

bool FlashViewModel::eraseCodeAvailable() const {
    // The profile's default erase (CHESTER: app Code, lte All; as `hwio chester lte erase`).
    const device::TargetProfile* target = targetProfile(m_maintenanceTarget);
    if (target != nullptr && device::destroysIdentity(*target)) {
        // Plan 0058 (D11): "Erase firmware (keeps identity)" in Advanced and Expert mode.
        return target->defaultErase == device::EraseScope::Code && m_mode.shows(UiMode::Advanced);
    }
    return target == nullptr || target->defaultErase == device::EraseScope::Code;
}

bool FlashViewModel::eraseAllAvailable() const {
    if (identityTarget(m_maintenanceTarget)) {
        return expertActions(); // plan 0058 (ADR-0407, D10)
    }
    return expertActions() || isStm32Target(m_maintenanceTarget);
}

bool FlashViewModel::canRunMaintenance() const {
    return !m_tab->choosing() && !m_running && !otherOperationRunning();
}

// ---- plan 0033: expert maintenance actions (ADR-0236) and the LTE update (ADR-0234) ------------

bool FlashViewModel::expertActions() const { return m_mode.shows(UiMode::Expert); }

void FlashViewModel::onExpertActionsChanged() {
    m_source->setExpertFirmwareShown(expertActions()); // plan 0058 (D7)
    // Without the expert actions only the console target and a revealed MCU remain choosable.
    if (!expertActions() && m_maintenanceTarget != m_tab->consoleTargetId() &&
        m_maintenanceTarget != m_revealedRecover) {
        m_maintenanceTarget = m_tab->consoleTargetId();
    }
    maintenanceChanged(); // signal
}

void FlashViewModel::setMaintenanceTarget(const QString& targetId) {
    if (targetId == m_maintenanceTarget || m_running || targetProfile(targetId) == nullptr) {
        return;
    }
    if (!expertActions() && targetId != m_tab->consoleTargetId()) {
        return; // the LTE MCU maintenance is an expert action
    }
    m_maintenanceTarget = targetId;
    m_pending.reset();    // a confirmation names the MCU it was opened for
    maintenanceChanged(); // signal
}

QVariantList FlashViewModel::maintenanceTargets() const {
    QVariantList list;
    const device::DeviceProfile* deviceProfile = profile();
    if (deviceProfile == nullptr || !expertActions()) {
        return list;
    }
    const device::TargetProfile* console = targetProfile(m_tab->consoleTargetId());
    for (const device::TargetProfile& target : deviceProfile->targets) {
        // Plan 0040 (B2, ADR-0352): the CHESTER LoRaWAN module (an STM32 behind the Nordic
        // console MCU) answers only while the application MCU is held: its actions open the
        // guided LoRaWAN module wizard. Other targets of another vendor are not offered.
        const bool guided = isGuidedTarget(toQString(target.id));
        if (console != nullptr && target.vendor != console->vendor && !guided) {
            continue;
        }
        list.append(QVariantMap{{QStringLiteral("targetId"), toQString(target.id)},
                                {QStringLiteral("title"),
                                 guided ? device::targetDisplayName(target)
                                        : tr("%1 MCU").arg(device::targetDisplayName(target))}});
    }
    return list;
}

bool FlashViewModel::recoverAvailable() const {
    if (isStm32Target(m_maintenanceTarget) && !unlockAvailable(m_maintenanceTarget)) {
        return false; // plan 0058 (ADR-0454, C6): the unlock of this family is not verified
    }
    if (identityTarget(m_maintenanceTarget)) {
        return expertActions(); // plan 0058 (ADR-0407): never revealed outside Expert mode
    }
    // Plan 0039: [Unlock (erase)…] of an STM32 chip is always offered (behind its confirmation).
    return expertActions() || isStm32Target(m_maintenanceTarget) ||
           (!m_revealedRecover.isEmpty() && m_revealedRecover == m_maintenanceTarget);
}

void FlashViewModel::setMaintenanceExpanded(bool expanded) {
    if (expanded == m_maintenanceExpanded) {
        return;
    }
    m_maintenanceExpanded = expanded;
    maintenanceChanged(); // signal
}

void FlashViewModel::revealRecover(const QString& targetId) {
    if (m_running || targetProfile(targetId) == nullptr) {
        return;
    }
    if (identityTarget(targetId) || (isStm32Target(targetId) && !unlockAvailable(targetId))) {
        // Plan 0058 (ADR-0407, ADR-0454): the hand-off never reveals an unlock that erases the
        // identity or that is not available.
        qCInfo(lcGui).noquote() << "Flash page: no Unlock shown for" << targetId;
        return;
    }
    qCInfo(lcGui).noquote() << "Flash page: Recover shown once for" << targetId;
    m_revealedRecover = targetId;
    m_maintenanceTarget = targetId;
    m_maintenanceExpanded = true;
    m_pending.reset();
    maintenanceChanged(); // signal
}

void FlashViewModel::requestLteUpdate() {
    if (m_tab->choosing() || m_running || otherOperationRunning()) {
        return;
    }
    lteUpdateRequested(); // signal
    m_tab->openWizard(QStringLiteral("lte-update"));
}

void FlashViewModel::start(
    OperationKind kind, const QString& target,
    const std::function<Result<device::OperationId>(device::DeviceSession&)>& run) {
    if (m_running) {
        return;
    }
    m_lastKind = kind;
    m_lastTarget = target;
    m_error.reset();
    m_chip.reset();
    stopDeviceInfoWatch();
    m_cancelRequested = false;
    // A tab without a working session opens one on its console target (review S2); the operation
    // carries its own target (ADR-0057). sessionChanged may be emitted inside this call.
    if (Status opened = m_tab->ensureSession(); !opened) {
        finish(kind, Status(std::unexpected(std::move(opened).error())), {}, std::nullopt);
        return;
    }
    device::DeviceSession* session = m_tab->session();
    if (session == nullptr) {
        finish(kind,
               Status(std::unexpected(
                   makeError(ErrorCode::InternalUnexpected, "no session after ensureSession"))),
               {}, std::nullopt);
        return;
    }
    Result<device::OperationId> id = run(*session);
    if (!id) {
        finish(kind, Status(std::unexpected(std::move(id).error())), {}, std::nullopt);
        return;
    }
    const device::TargetProfile* targetInfo = targetProfile(target);
    const bool crossTarget = target != m_tab->consoleTargetId();
    const bool recoverImage = kind == OperationKind::Recover && targetInfo != nullptr &&
                              targetInfo->recoverImage != device::RecoverImage::None;
    m_running = RunningOperation{.id = *id,
                                 .kind = kind,
                                 .targetId = target,
                                 .sourceName = m_lastSourceName,
                                 .session = session};
    // Plan 0058 (ADR-0410): a target with a wake window may wait for it (WaitingForWake).
    m_plannedPhases = targetInfo != nullptr && targetInfo->wakeRetry.count() > 0
                          ? device::plannedPhasesWithWake(kind, crossTarget)
                          : device::plannedPhases(kind, crossTarget, recoverImage);
    m_currentPhase = 0;
    m_phase = m_plannedPhases.empty() ? ProgramPhase::Connecting : m_plannedPhases.front();
    m_step = 1;
    m_steps = kind == OperationKind::LteBundle ? 2 : 1;
    m_done = 0;
    m_total = 0;
    m_elapsed = {};
    m_opState = Running;
    qCInfo(lcGui).noquote() << "Flash page: operation" << toQString(device::operationKindId(kind))
                            << "on" << target << "started";
    m_tab->setBusy(pageId, busyText(kind),
                   isFlashKind(kind)
                       ? tr("Flashing is in progress. Cancel it and close the tab?")
                       : tr("An operation is running on this device. Cancel it and close the tab?"),
                   [this] { cancel(); });
    progressChanged();              // signal
    stateChanged();                 // signal
    announcement(operationTitle()); // signal
}

void FlashViewModel::cancel() {
    if (!m_running || m_opState != Running) {
        return;
    }
    m_cancelRequested = true;
    if (m_running->session.isNull()) {
        finish(m_running->kind,
               Status(std::unexpected(makeError(ErrorCode::Cancelled, "the session is gone"))), {},
               std::nullopt);
        return;
    }
    if (const Status status = m_running->session->cancel(m_running->id); !status) {
        qCInfo(lcGui).noquote() << "Flash page: cancel refused:"
                                << toQString(status.error().detail);
    }
    m_opState = Cancelling;
    stateChanged(); // signal
}

void FlashViewModel::onSessionChanged() {
    for (const QMetaObject::Connection& connection : m_sessionConnections) {
        disconnect(connection);
    }
    m_sessionConnections.clear();
    m_session = m_tab->session();
    if (!m_session.isNull()) {
        m_sessionConnections.push_back(connect(m_session, &device::DeviceSession::operationProgress,
                                               this, &FlashViewModel::onProgress));
        m_sessionConnections.push_back(connect(m_session, &device::DeviceSession::operationFinished,
                                               this, &FlashViewModel::onFinished));
    }
    if (m_running && m_running->session.data() != m_session.data()) {
        // The session the operation runs on was replaced or closed (should not happen: the tab
        // is busy): report the operation as failed with the session's error.
        const ErrorInfo shown = m_tab->connection()->error();
        Error error = makeError(ErrorCode::TargetNotConnected,
                                "the session was closed while the operation was running");
        if (shown.valid()) {
            setText(error, ErrorText::Message,
                    LocalizedText{.translated = shown.message(), .english = shown.messageEn()});
            setText(error, ErrorText::Cause,
                    LocalizedText{.translated = shown.cause(), .english = shown.causeEn()});
            setText(
                error, ErrorText::Suggestion,
                LocalizedText{.translated = shown.suggestion(), .english = shown.suggestionEn()});
        }
        finish(m_running->kind, Status(std::unexpected(std::move(error))), m_elapsed, std::nullopt);
        return;
    }
    stateChanged(); // signal
}

void FlashViewModel::onProgress(device::OperationId id, const device::OperationProgress& progress) {
    if (!m_running || id != m_running->id) {
        return; // another page's or a wizard's operation
    }
    if (!progress.plannedPhases.empty()) {
        if (progress.plannedPhases.data() != m_plannedPhases.data()) {
            m_currentPhase = 0;
        }
        m_plannedPhases = progress.plannedPhases;
    }
    // Phases only move forward.
    for (std::size_t i = static_cast<std::size_t>(std::max(m_currentPhase, 0));
         i < m_plannedPhases.size(); ++i) {
        if (m_plannedPhases[i] == progress.phase) {
            m_currentPhase = static_cast<int>(i);
            break;
        }
    }
    m_phase = progress.phase;
    m_step = progress.step;
    m_steps = progress.steps;
    m_done = progress.done;
    m_total = progress.total;
    m_elapsed = progress.elapsed;
    progressChanged(); // signal
}

void FlashViewModel::onFinished(device::OperationId id, const device::OperationResult& result) {
    if (!m_running || id != m_running->id) {
        stateChanged(); // signal: another operation ended (Flash may be possible again)
        return;
    }
    finish(m_running->kind, result.status, result.duration, result.chip, result.hint);
}

void FlashViewModel::finish(OperationKind kind, const Status& status,
                            std::chrono::milliseconds duration,
                            const std::optional<device::ChipInfo>& chip,
                            std::optional<device::OperationHint> hint) {
    const bool wasRunning = m_running.has_value();
    m_running.reset();
    m_lastKind = kind;
    m_duration = duration;
    m_chip = chip;
    m_hint = status ? hint : std::nullopt;
    if (status) {
        m_opState = Succeeded;
        m_error.reset();
    } else if (status.error().code == ErrorCode::Cancelled) {
        m_opState = Cancelled;
        m_error.reset();
    } else {
        m_opState = Failed;
        m_error = status.error();
        qCInfo(lcGui).noquote() << "Flash page: operation failed:"
                                << toQString(idOf(status.error().code))
                                << toQString(status.error().detail);
    }
    if (wasRunning) {
        m_tab->clearBusy(pageId);
    }
    if (m_opState == Succeeded && !m_services.isFlashPageVisible(m_tab)) {
        m_tab->showToast(resultText());
    }
    if (m_opState == Succeeded && kind == OperationKind::Flash &&
        m_lastTarget == QStringLiteral("app")) {
        watchNewDeviceInfo();
    }
    progressChanged(); // signal
    stateChanged();    // signal
    const QString text =
        m_error && resultText().isEmpty() ? toQString(m_error->message) : resultText();
    announcement(text); // signal
}

void FlashViewModel::dismissResult() {
    if (m_running) {
        return;
    }
    m_opState = Idle;
    m_error.reset();
    stopDeviceInfoWatch();
    stateChanged(); // signal
}

// ---- 0021 (ADR-0166): the firmware in the device --------------------------------------------

QString FlashViewModel::deviceFirmwareText() const {
    const QString text = m_tab->deviceInfo().value(QStringLiteral("text")).toString();
    return text.isEmpty() ? QString() : tr("In the device: %1").arg(text);
}

QString FlashViewModel::resultDeviceText() const {
    return m_newDeviceFirmware.isEmpty() ? QString()
                                         : tr("Now in the device: %1").arg(m_newDeviceFirmware);
}

void FlashViewModel::watchNewDeviceInfo() {
    // "Now in the device" when `info show` answers within 10 s after the console re-attaches
    // after a successful application flash (review P9, as the plan says): asked again shortly
    // after (the firmware boots) until then. The session restores the console before the
    // operation ends, so a console that is connected now has re-attached.
    m_newDeviceFirmware.clear();
    if (m_tab->state() == DeviceTabViewModel::Connected) {
        startDeviceInfoWindow();
    } else {
        m_awaitingAttach = true;
    }
}

void FlashViewModel::startDeviceInfoWindow() {
    m_deviceInfoDeadline.start();
    m_deviceInfoRetry.start();
}

void FlashViewModel::stopDeviceInfoWatch() {
    m_awaitingAttach = false;
    m_deviceInfoDeadline.stop();
    m_deviceInfoRetry.stop();
    m_newDeviceFirmware.clear();
}

void FlashViewModel::onDeviceInfoChanged() {
    deviceInfoChanged(); // signal
    // Plan 0051 (ADR-0381): the copies of this device (the last known serial is kept, e.g. while
    // the application is erased).
    if (const std::string_view serial = m_tab->deviceInfoFields().deviceSerial(); !serial.empty()) {
        m_source->setDeviceSerial(toQString(serial));
    }
    if (!m_deviceInfoDeadline.isActive()) {
        return;
    }
    const QString text = m_tab->deviceInfo().value(QStringLiteral("text")).toString();
    if (!text.isEmpty()) {
        m_deviceInfoDeadline.stop();
        m_deviceInfoRetry.stop();
        m_newDeviceFirmware = text;
        stateChanged(); // signal
    }
}

void FlashViewModel::openConsole() {
    dismissResult();
    m_tab->setCurrentPage(QStringLiteral("console"));
}

void FlashViewModel::triggerErrorAction(int action) {
    if (m_running) {
        return;
    }
    const bool flashAgain = flashOperation() && action == error_action::Retry;
    const QString section = error().settingsSection(); // before the result is dismissed
    dismissResult();
    if (action == error_action::ChooseFile) {
        chooseFileRequested(); // signal
    } else if (action == error_action::OpenSettings) {
        settingsRequested(section); // signal
    } else if (flashAgain && m_lastFlash && canRunMaintenance()) {
        // The stored request: a source loaded since then is not flashed by [Try again].
        runFlash(*m_lastFlash);
    }
}

QString FlashViewModel::nrfUtilDownloadUrl() { return SettingsViewModel::nrfUtilDownloadUrl(); }

// ---- texts
// ----------------------------------------------------------------------------------------

bool FlashViewModel::flashOperation() const { return isFlashKind(m_lastKind); }

QString FlashViewModel::busyText(OperationKind kind) {
    switch (kind) {
    case OperationKind::Flash:
    case OperationKind::LteBundle:
        return tr("Flashing…");
    case OperationKind::Modem:
        return tr("Updating the modem…");
    case OperationKind::EraseCode:
    case OperationKind::EraseAll:
        return tr("Erasing…");
    case OperationKind::Recover:
        return tr("Recovering…");
    case OperationKind::Unlock:
        return tr("Unlocking…");
    case OperationKind::Reset:
        return tr("Resetting…");
    case OperationKind::ReadMemory:
    case OperationKind::Diagnose:
    case OperationKind::Halt:
    case OperationKind::Go:
    case OperationKind::TargetStatus:
    case OperationKind::WriteMemory:
    case OperationKind::ReadRegisters:
    case OperationKind::MemoryZones:
    case OperationKind::WriteFlash:
    case OperationKind::Identify:
        break;
    }
    return tr("Working…");
}

QString FlashViewModel::operationTitle() const {
    const device::TargetProfile* target = targetProfile(m_lastTarget);
    const QString mcu = target != nullptr ? device::targetDisplayName(*target) : m_lastTarget;
    switch (m_lastKind) {
    case OperationKind::Flash:
        if (isStm32Target(m_lastTarget)) {
            return tr("Flashing %1 to the %2").arg(m_lastSourceName, mcu);
        }
        return tr("Flashing %1 to the %2 MCU").arg(m_lastSourceName, mcu);
    case OperationKind::LteBundle:
        return tr("Flashing the LTE bundle %1").arg(m_lastSourceName);
    case OperationKind::Modem:
        return tr("Updating the modem firmware with %1").arg(m_lastSourceName);
    case OperationKind::EraseCode:
        if (identityTarget(m_lastTarget)) {
            return tr("Erasing the firmware of the %1").arg(mcu); // plan 0058
        }
        return tr("Erasing the application firmware of the %1 MCU").arg(mcu);
    case OperationKind::EraseAll:
        if (isStm32Target(m_lastTarget)) {
            return tr("Erasing the %1").arg(mcu);
        }
        return tr("Erasing everything on the %1 MCU").arg(mcu);
    case OperationKind::Recover:
        return tr("Recovering the %1 MCU").arg(mcu);
    case OperationKind::Unlock:
        return tr("Unlocking the %1").arg(mcu);
    case OperationKind::Reset:
        if (isStm32Target(m_lastTarget)) {
            return tr("Resetting the %1").arg(mcu);
        }
        return tr("Resetting the %1 MCU").arg(mcu);
    case OperationKind::ReadMemory:
    case OperationKind::Diagnose:
    case OperationKind::Halt:
    case OperationKind::Go:
    case OperationKind::TargetStatus:
    case OperationKind::WriteMemory:
    case OperationKind::ReadRegisters:
    case OperationKind::MemoryZones:
    case OperationKind::WriteFlash:
    case OperationKind::Identify:
        break;
    }
    return {};
}

QString FlashViewModel::phaseTitle(ProgramPhase phase) {
    switch (phase) {
    case ProgramPhase::Connecting:
        return tr("Connecting");
    case ProgramPhase::SwitchingTarget:
        return tr("Switching MCU");
    case ProgramPhase::Erasing:
        return tr("Erasing");
    case ProgramPhase::Programming:
        return tr("Programming");
    case ProgramPhase::Verifying:
        return tr("Verifying");
    case ProgramPhase::Modem:
        return tr("Updating the modem");
    case ProgramPhase::Recovering:
        return tr("Recovering");
    case ProgramPhase::Resetting:
        return tr("Resetting");
    case ProgramPhase::Restoring:
        return tr("Restoring console");
    case ProgramPhase::Unlocking:
        return tr("Unlocking");
    case ProgramPhase::WaitingForWake:
        return tr("Waiting for the device to wake");
    }
    return {};
}

QVariantList FlashViewModel::phases() const {
    QVariantList list;
    for (std::size_t i = 0; i < m_plannedPhases.size(); ++i) {
        const int index = static_cast<int>(i);
        QString state = QStringLiteral("pending");
        if (index < m_currentPhase || m_opState == Succeeded) {
            state = QStringLiteral("done");
        } else if (index == m_currentPhase && m_running) {
            state = QStringLiteral("current");
        }
        list.append(QVariantMap{{QStringLiteral("title"), phaseTitle(m_plannedPhases[i])},
                                {QStringLiteral("state"), state}});
    }
    return list;
}

QString FlashViewModel::stepText() const {
    return m_steps > 1 ? tr("Step %1 of %2").arg(m_step).arg(m_steps) : QString();
}

qreal FlashViewModel::progress() const {
    return m_total > 0 ? static_cast<qreal>(m_done) / static_cast<qreal>(m_total) : -1;
}

QString FlashViewModel::progressText() const {
    QStringList parts;
    // Plan 0058: in the wake window done / total are seconds (wakeCountdownText), not bytes.
    if (m_total > 0 && !waitingForWake()) {
        if (m_phase != ProgramPhase::Modem) { // nRF Util reports percent, not bytes
            const QLocale locale;
            parts.append(QStringLiteral("%1 / %2").arg(
                locale.formattedDataSize(static_cast<qint64>(m_done), 0, QLocale::DataSizeSIFormat),
                locale.formattedDataSize(static_cast<qint64>(m_total), 0,
                                         QLocale::DataSizeSIFormat)));
        }
        parts.append(
            QStringLiteral("%1 %").arg(static_cast<int>((100 * m_done + m_total / 2) / m_total)));
    }
    parts.append(elapsedText(m_elapsed));
    return parts.join(QStringLiteral(" · "));
}

bool FlashViewModel::cancelAvailable() const {
    // Plan 0058 (ADR-0410): the wake window can always be cancelled (also of a reset).
    return m_running && m_opState == Running &&
           (m_running->kind != OperationKind::Reset || waitingForWake());
}

bool FlashViewModel::waitingForWake() const {
    return m_running && m_opState == Running && m_phase == ProgramPhase::WaitingForWake;
}

QString FlashViewModel::wakeText() const {
    if (!m_running || !waitingForWake()) {
        return {};
    }
    const device::TargetProfile* target = targetProfile(m_running->targetId);
    const QString name =
        target != nullptr ? device::targetDisplayName(*target) : m_running->targetId;
    // ADR-0410: also the recovery hint of a STICKER that no longer reacts.
    return tr("The %1 is asleep. Remove the battery and insert it again — Monitor keeps trying "
              "for %2 seconds.")
        .arg(name)
        .arg(m_total);
}

QString FlashViewModel::wakeCountdownText() const {
    if (!waitingForWake()) {
        return {};
    }
    const std::uint64_t left = m_total > m_done ? m_total - m_done : 0;
    return tr("Still trying for %1 s").arg(left);
}

QString FlashViewModel::consoleNote() const {
    if (!m_running) {
        return {};
    }
    const device::TargetProfile* console = targetProfile(m_tab->consoleTargetId());
    if (console == nullptr || console->rttTerminal.empty()) {
        return {};
    }
    switch (m_running->kind) {
    case OperationKind::Modem:
    case OperationKind::LteBundle:
        return tr("The console is disconnected during the modem update and resumes automatically "
                  "afterwards.");
    case OperationKind::EraseCode:
    case OperationKind::EraseAll:
        return tr("The console is paused. The erased MCU stays halted: reconnect after flashing.");
    case OperationKind::Flash:
        return m_halt ? tr("The console is paused. The CPU stays halted after flashing.")
                      : tr("The console is paused and resumes automatically after flashing.");
    case OperationKind::Reset:
    case OperationKind::Recover:
    case OperationKind::Unlock:
    case OperationKind::ReadMemory:
    case OperationKind::Diagnose:
    case OperationKind::Halt:
    case OperationKind::Go:
    case OperationKind::TargetStatus:
    case OperationKind::WriteMemory:
    case OperationKind::ReadRegisters:
    case OperationKind::MemoryZones:
    case OperationKind::WriteFlash:
    case OperationKind::Identify:
        break;
    }
    return tr("The console is paused and resumes automatically afterwards.");
}

QString FlashViewModel::succeededText(const QString& mcu) const {
    switch (m_lastKind) {
    case OperationKind::Flash:
        if (!m_lastPreparedLabel.isEmpty()) {
            // Plan 0058 (G5): "STICKER flashed with 2.0.0."
            return tr("%1 flashed with %2.").arg(mcu, m_lastPreparedLabel);
        }
        return tr("Firmware flashed and verified in %1 s.").arg(secondsText(m_duration));
    case OperationKind::LteBundle:
        return tr("LTE modem firmware and LTE firmware flashed in %1 s.")
            .arg(secondsText(m_duration));
    case OperationKind::Modem:
        return tr("Modem firmware updated in %1 s.").arg(secondsText(m_duration));
    case OperationKind::EraseCode:
        if (identityTarget(m_lastTarget)) {
            return tr("The firmware of the %1 was erased; its serial number, keys and "
                      "configuration were kept.")
                .arg(mcu);
        }
        return tr("The application firmware of the %1 MCU was erased.").arg(mcu);
    case OperationKind::EraseAll:
        if (identityTarget(m_lastTarget)) {
            return tr("Everything on the %1 was erased; it is factory-blank now.").arg(mcu);
        }
        if (isStm32Target(m_lastTarget)) {
            return tr("The %1 was erased (flash and data EEPROM).").arg(mcu);
        }
        return tr("Everything on the %1 MCU was erased.").arg(mcu);
    case OperationKind::Recover:
        return tr("The %1 MCU was recovered.").arg(mcu);
    case OperationKind::Unlock:
        return tr("The %1 was unlocked; it is now erased.").arg(mcu);
    case OperationKind::Reset:
        return m_resetHalt ? tr("The %1 MCU was reset and halted.").arg(mcu)
                           : tr("The %1 MCU was reset.").arg(mcu);
    case OperationKind::ReadMemory:
    case OperationKind::Diagnose:
    case OperationKind::Halt:
    case OperationKind::Go:
    case OperationKind::TargetStatus:
    case OperationKind::WriteMemory:
    case OperationKind::ReadRegisters:
    case OperationKind::MemoryZones:
    case OperationKind::WriteFlash:
    case OperationKind::Identify:
        break;
    }
    return {};
}

QString FlashViewModel::resultText() const {
    const device::TargetProfile* target = targetProfile(m_lastTarget);
    const QString mcu = target != nullptr ? device::targetDisplayName(*target) : m_lastTarget;
    switch (m_opState) {
    case Succeeded:
        return succeededText(mcu);
    case Cancelled:
        if (m_lastKind == OperationKind::Modem) {
            return tr("The modem update was cancelled. Flash the modem firmware again before you "
                      "use LTE.");
        }
        return isFlashKind(m_lastKind)
                   ? tr("Flashing was cancelled. The device may not start until you flash it "
                        "again.")
                   : tr("The operation was cancelled.");
    case Failed:
        // ADR-0109: an abandoned download is an interrupted flash.
        if (isFlashKind(m_lastKind) && m_error && m_error->code == ErrorCode::TargetProgramFailed) {
            return tr("Flashing was interrupted. The firmware may be partly written: flash it "
                      "again.");
        }
        return {};
    case Idle:
    case Running:
    case Cancelling:
        break;
    }
    return {};
}

QString FlashViewModel::resultHintText() const {
    const device::TargetProfile* target = targetProfile(m_lastTarget);
    if (m_opState != Succeeded || !m_hint || target == nullptr) {
        return {};
    }
    return device::operationHintText(*m_hint, *target).translated;
}

QString FlashViewModel::identityNote() const {
    const device::TargetProfile* target = targetProfile(targetId());
    if (m_kind != FirmwareSourceViewModel::Stm32Firmware || target == nullptr ||
        !device::destroysIdentity(*target)) {
        return {};
    }
    // Plan 0058 (C2): the card always says it.
    return tr("Flashing keeps the serial number, keys and configuration of the %1.")
        .arg(device::targetDisplayName(*target));
}

namespace {

// Plan 0058 (D18, ADR-0410): the update checklist of a device's firmware in the central docs
// table (only the STICKER has one).
std::optional<DocsTopic> updateGuideTopic(std::string_view profileId) {
    if (profileId == "sticker") {
        return DocsTopic::StickerFirmwareUpdate;
    }
    return std::nullopt;
}

} // namespace

QString FlashViewModel::updateGuideText() const {
    const device::DeviceProfile* deviceProfile = profile();
    if (m_kind != FirmwareSourceViewModel::Stm32Firmware || deviceProfile == nullptr ||
        !updateGuideTopic(deviceProfile->id)) {
        return {};
    }
    return tr("Updating from firmware 1.4?");
}

QUrl FlashViewModel::updateGuideUrl() const {
    const device::DeviceProfile* deviceProfile = profile();
    const std::optional<DocsTopic> topic =
        deviceProfile != nullptr ? updateGuideTopic(deviceProfile->id) : std::nullopt;
    if (m_kind != FirmwareSourceViewModel::Stm32Firmware || !topic) {
        return {};
    }
    return docsUrl(*topic, m_services.uiLanguage());
}

QString FlashViewModel::preparedLabel(const std::optional<firmware::DesignatedFirmware>& firmware,
                                      const device::TargetProfile* target) {
    if (!firmware) {
        return {};
    }
    // "2.0.0" for the target's own release ("STICKER" 2.0.0 on the STICKER), else the name too.
    const QString name = toQString(firmware->name);
    if (target != nullptr && name == device::targetDisplayName(*target)) {
        return toQString(firmware->version);
    }
    return QStringLiteral("%1 %2").arg(name, toQString(firmware->version));
}

QString FlashViewModel::chipText() const {
    if (m_opState != Succeeded || !m_chip || m_chip->name.empty()) {
        return {};
    }
    return tr("Chip: %1").arg(toQString(m_chip->name));
}

ErrorInfo FlashViewModel::error() const { return m_error ? ErrorInfo(*m_error) : ErrorInfo(); }

int FlashViewModel::errorAction() const {
    if (m_error) {
        // Firmware: "Choose another file"; Dependency (nRF Util missing or too old, J-Link
        // library): "Open settings".
        const error_action::Value action = error_action::forCategory(categoryOf(m_error->code));
        if (action == error_action::ChooseFile || action == error_action::OpenSettings) {
            return action;
        }
    }
    return flashOperation() ? error_action::Retry : error_action::Dismiss;
}

QString FlashViewModel::maintenanceTitle() const {
    const device::TargetProfile* target = targetProfile(m_maintenanceTarget);
    if (target != nullptr && target->vendor == device::ChipVendor::Stm32) {
        return tr("Maintenance — %1").arg(device::targetDisplayName(*target));
    }
    return target != nullptr ? tr("Maintenance — %1 MCU").arg(device::targetDisplayName(*target))
                             : tr("Maintenance");
}

// Plan 0058 (ADR-0407, D10): the identity in the preserved ranges (the STICKER's `storage`; the
// only target with preserved ranges) is named item by item; the confirmation is typed.
QVariantMap FlashViewModel::describeIdentityErase(bool recover, const QString& mcu) {
    const QStringList lost{tr("Serial number"), tr("Secret key"),    tr("Claim token"),
                           tr("LoRaWAN keys"),  tr("Configuration"), tr("Firmware")};
    return QVariantMap{
        {QStringLiteral("title"),
         recover ? tr("Unlock the %1?").arg(mcu) : tr("Erase everything on the %1?").arg(mcu)},
        {QStringLiteral("body"),
         recover ? tr("Unlocking removes the read-out protection and erases the whole chip: "
                      "the %1 becomes factory-blank. This erases:")
                       .arg(mcu)
                 : tr("The %1 becomes factory-blank. This erases:").arg(mcu)},
        {QStringLiteral("items"), lost},
        {QStringLiteral("consequence"),
         tr("Only HARDWARIO can provision the %1 again. This cannot be undone.").arg(mcu)},
        {QStringLiteral("acceptText"),
         recover ? tr("Unlock and erase everything") : tr("Erase everything")},
        {QStringLiteral("confirmWord"), confirmWord()},
        {QStringLiteral("confirmPrompt"), tr("Type “%1” to confirm.").arg(confirmWord())},
    };
}

// Plan 0039 (ADR-0276): the STM32 texts; never shown pre-checked.
QVariantMap FlashViewModel::describeStm32Erase(bool recover, const QString& mcu) const {
    const QStringList stm32Items{tr("Firmware (flash)"), tr("Data EEPROM")};
    // Plan 0040 (ADR-0276): the factory LoRaWAN module runs Murata's firmware.
    const QString consequence = recover && isGuidedTarget(m_maintenanceTarget)
                                    ? tr("The module's original Murata firmware is removed.") +
                                          QLatin1Char(' ') + tr("This cannot be undone.")
                                    : tr("This cannot be undone.");
    return QVariantMap{
        {QStringLiteral("title"),
         recover ? tr("Unlock the %1?").arg(mcu) : tr("Erase the %1?").arg(mcu)},
        {QStringLiteral("body"),
         recover ? tr("Unlocking removes the read-out protection. The chip then erases "
                      "itself completely; the firmware on it cannot be read or kept. This "
                      "erases:")
                 : tr("This erases:")},
        {QStringLiteral("items"), stm32Items},
        {QStringLiteral("consequence"), consequence},
        {QStringLiteral("acceptText"), recover ? tr("Unlock and erase") : tr("Erase chip")},
    };
}

QVariantMap FlashViewModel::describeErase(bool recover) const {
    const device::TargetProfile* target = targetProfile(m_maintenanceTarget);
    const QString mcu =
        target != nullptr ? device::targetDisplayName(*target) : m_maintenanceTarget;
    // ERASEALL and recover erase the PIB on every MCU (also on the nRF91, where a UICR erase alone
    // keeps it); the CLI names it for both targets (ADR-0038).
    const QStringList items{tr("Firmware (flash)"), tr("UICR configuration"),
                            tr("Product Information Block (serial number, hardware version, …)")};
    if (target != nullptr && device::destroysIdentity(*target)) {
        return describeIdentityErase(recover, mcu);
    }
    if (target != nullptr && target->vendor == device::ChipVendor::Stm32) {
        return describeStm32Erase(recover, mcu);
    }
    QString body = tr("This erases:");
    if (recover) {
        body = target != nullptr && target->recoverImage != device::RecoverImage::None
                   ? tr("Recover removes the read-out protection by erasing the %1 MCU completely, "
                        "then programs a small image that keeps it debuggable. This erases:")
                         .arg(mcu)
                   : tr("Recover removes the read-out protection by erasing the %1 MCU "
                        "completely. This erases:")
                         .arg(mcu);
    }
    return QVariantMap{
        {QStringLiteral("title"), recover ? tr("Recover the %1 MCU?").arg(mcu)
                                          : tr("Erase everything on the %1 MCU?").arg(mcu)},
        {QStringLiteral("body"), body},
        {QStringLiteral("items"), items},
        {QStringLiteral("consequence"), tr("This cannot be undone.")},
        {QStringLiteral("acceptText"), recover ? tr("Recover") : tr("Erase everything")},
    };
}

void FlashViewModel::requestConfirmation(bool recover) {
    if (!canRunMaintenance() || (recover ? !recoverAvailable() : !eraseAllAvailable())) {
        return;
    }
    m_pending = PendingConfirmation{.recover = recover,
                                    .targetId = m_maintenanceTarget,
                                    .profileId = m_tab->profileId(),
                                    .typed = identityTarget(m_maintenanceTarget)};
    m_confirmation = describeErase(recover);
    confirmationRequested(); // signal
}

QString FlashViewModel::confirmWord() { return tr("erase"); }

bool FlashViewModel::confirmationAccepts(const QString& typed) const {
    if (!m_pending || !m_pending->typed) {
        return true;
    }
    return typed.trimmed().compare(confirmWord(), Qt::CaseInsensitive) == 0;
}

void FlashViewModel::confirm(const QString& typed) {
    if (!confirmationAccepts(typed)) {
        // Plan 0058 (ADR-0407): the typed word is missing; the confirmation stays pending.
        qCWarning(lcGui).noquote() << "Flash page: the typed confirmation does not match";
        return;
    }
    const std::optional<PendingConfirmation> pending = std::exchange(m_pending, std::nullopt);
    if (!pending) {
        return;
    }
    if (pending->targetId != m_maintenanceTarget || pending->profileId != m_tab->profileId()) {
        // The dialog named another MCU than the one the page shows now: never erase that one.
        qCWarning(lcGui).noquote() << "Flash page: confirmation for" << pending->targetId
                                   << "refused: the MCU changed to" << m_maintenanceTarget;
        return;
    }
    if (pending->recover && isStm32Target(pending->targetId)) {
        // Plan 0039: an STM32 chip is unlocked, not recovered.
        runUnlock(pending->targetId, pending->typed);
    } else if (pending->recover) {
        runRecover(pending->targetId);
    } else {
        runEraseAll(pending->targetId, pending->typed);
    }
}

QVariantMap FlashViewModel::describeEraseAll() const { return describeErase(false); }

QVariantMap FlashViewModel::describeRecover() const { return describeErase(true); }

void FlashViewModel::retranslate() {
    kindChanged();        // signal
    maintenanceChanged(); // signal
    textsChanged();       // signal
    progressChanged();    // signal
    stateChanged();       // signal
}

} // namespace hwio::gui
