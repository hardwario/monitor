#pragma once

// FlashViewModel - the Flash page of a device tab (plan/features/0006-m3-flash-settings.md, D2-D4;
// ADR-0049, ADR-0054, ADR-0055, ADR-0057, ADR-0062, ADR-0038, ADR-0109).
//
// Kind first (ADR-0055; amended by 0021, ADR-0174): application firmware (target app) or LTE
// firmware (lte: the designated LTE firmware, or an own .hex, LTE bundle or modem zip - the
// operation follows the ADR-0040 classification: flash, flashLteBundle or updateModem). The source
// part (file, catalog ID, recent list, kind hint, UICR) is the child FirmwareSourceViewModel
// (amended by 0010). Flash and the maintenance actions (reset, erase code, erase all, recover) run
// as one session operation each on the tab's session with the kind's target (ADR-0057, ADR-0062):
//   - a tab without a working session opens one first (DeviceTabViewModel::ensureSession(): the
//     console target, amended by the 0004 review S2);
//   - progress (phases from OperationProgress::plannedPhases, step 1/2 of an LTE bundle) and the
//   one
//     result arrive through the session's queued signals; events of other operations are ignored;
//   - the page is busy while the operation runs (setBusy: rail badge, "Flashing…" in the device
//     bar, close/quit confirmation that cancels); the shell adds the console markers.
// The session is held only as QPointer and re-read on sessionChanged (review S3). A session that
// goes away during an operation ends it as failed with the session's error.
//
// Plan 0033 (ADR-0233, ADR-0234, ADR-0236): the LTE kind does not flash from this page - it starts
// the LTE firmware update wizard (lteUpdateRequested; the Flash bar is disabled for it). The
// maintenance actions work on their own MCU (maintenanceTarget): the application MCU, unless the
// expert actions are on (Expert mode, plan 0045 / ADR-0360), which add Erase everything, Recover
// and the choice of the LTE MCU (cross-target, ADR-0057). revealRecover() (the troubleshooting
// hand-off of target.protected) shows Recover for one MCU once, in every mode.
//
// Plan 0040 (B1, B2; ADR-0352): the LoRaWAN module kind (LrwFirmware, CHESTER target `lrw`) and the
// `lrw` maintenance actions (Erase chip, Unlock) do not run on this page either: the module
// answers only while the application MCU is held, so they open the LoRaWAN module wizard
// ("lrw-update", LrwUpdateWizard) with a pending request (takeLrwRequest()) that drives
// device::LrwUpdateProcedure. The LoRaWAN card shows the connection guide's cabling note.
//
// Plan 0058 Phase C (ADR-0405, ADR-0407, ADR-0410, ADR-0454; STICKER over J-Link): a tab whose
// console target is an STM32 (the J-Link STICKER tab) has the single STM32 card, here with the
// target's prepared firmware (FirmwareSourceViewModel, Expert-mode alternatives) and, for a target
// with preserved ranges (destroysIdentity()), the identity sentence and no "Erase the whole chip
// first". Its maintenance follows the user mode: Reset in every mode, "Erase firmware (keeps
// identity)" from Advanced, "Erase everything (factory-blank)…" only in Expert mode and only
// through a typed confirmation (confirm(typed)). Unlock is never offered for a family whose unlock
// is not verified (checkUnlockAvailable(), ADR-0454), and the target.protected hand-off never
// reveals it there. The wake window (ProgramPhase::WaitingForWake) shows a countdown with Cancel;
// a successful flash of such a target shows the result hint (OperationHint::DisconnectProbe).
//
// Ownership: child of its DeviceTabViewModel (Qt parent, created by the page registry). GUI thread
// only.

#include "hwio/device/lrw_update_procedure.h"
#include "hwio/device/operation.h"
#include "hwio/firmware/designated_firmware.h"
#include "viewmodels/error_info.h"
#include "viewmodels/firmware_source_view_model.h"

#include <QMetaObject>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QTimer>
#include <QUrl>
#include <QVariantList>
#include <QVariantMap>
#include <QtQmlIntegration>
#include <QtTypes>

#include <chrono>
#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <vector>

namespace hwio::device {
class DeviceSession;
struct DeviceProfile;
struct TargetProfile;
} // namespace hwio::device

namespace hwio::gui {

class DeviceTabViewModel;
class FirmwareServices;
class UiModeController;

class FlashViewModel : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Created by the page registry")

    Q_PROPERTY(hwio::gui::FirmwareSourceViewModel* source READ source CONSTANT)
    Q_PROPERTY(int kind READ kind WRITE setKind NOTIFY kindChanged)
    Q_PROPERTY(QString targetId READ targetId NOTIFY kindChanged)
    // [{kind, title, mcu, accepts}] for the kind cards.
    Q_PROPERTY(QVariantList kinds READ kinds NOTIFY textsChanged)
    // nRF Util missing / too old for modem firmware or an LTE bundle (ADR-0016).
    Q_PROPERTY(QString prerequisiteText READ prerequisiteText NOTIFY stateChanged)
    Q_PROPERTY(bool haltAvailable READ haltAvailable NOTIFY stateChanged)
    Q_PROPERTY(bool halt READ halt WRITE setHalt NOTIFY haltChanged)
    Q_PROPERTY(bool canFlash READ canFlash NOTIFY stateChanged)
    Q_PROPERTY(QString cannotFlashReason READ cannotFlashReason NOTIFY stateChanged)
    Q_PROPERTY(QString flashSummary READ flashSummary NOTIFY stateChanged)
    Q_PROPERTY(int opState READ opState NOTIFY stateChanged)
    Q_PROPERTY(bool flashOperation READ flashOperation NOTIFY stateChanged)
    Q_PROPERTY(QString operationTitle READ operationTitle NOTIFY stateChanged)
    // [{title, state: "done" | "current" | "pending"}] for the PhaseStepper.
    Q_PROPERTY(QVariantList phases READ phases NOTIFY progressChanged)
    Q_PROPERTY(int currentPhase READ currentPhase NOTIFY progressChanged)
    Q_PROPERTY(int step READ step NOTIFY progressChanged)
    Q_PROPERTY(int steps READ steps NOTIFY progressChanged)
    Q_PROPERTY(QString stepText READ stepText NOTIFY progressChanged)
    Q_PROPERTY(qreal progress READ progress NOTIFY progressChanged) // 0..1, -1 = indeterminate
    Q_PROPERTY(QString progressText READ progressText NOTIFY progressChanged)
    Q_PROPERTY(bool cancelAvailable READ cancelAvailable NOTIFY stateChanged)
    // "The console is paused and resumes automatically after flashing." while it applies.
    Q_PROPERTY(QString consoleNote READ consoleNote NOTIFY stateChanged)
    Q_PROPERTY(QString resultText READ resultText NOTIFY stateChanged)
    Q_PROPERTY(QString chipText READ chipText NOTIFY stateChanged)
    // 0021 (ADR-0166): "In the device: hio-chester-push-fm v4.0.1" (Application card; "" while
    // unknown) and, on the result card of an application flash, "Now in the device: …" when
    // `info show` answered within 10 s.
    Q_PROPERTY(QString deviceFirmwareText READ deviceFirmwareText NOTIFY deviceInfoChanged)
    Q_PROPERTY(QString resultDeviceText READ resultDeviceText NOTIFY stateChanged)
    Q_PROPERTY(hwio::gui::ErrorInfo error READ error NOTIFY stateChanged)
    // The result ErrorPanel's primary action: Firmware errors keep "Choose another file"; other
    // errors of a flash retry it (Retry), of a maintenance action go back to the form (Dismiss).
    Q_PROPERTY(int errorAction READ errorAction NOTIFY stateChanged)
    Q_PROPERTY(QString maintenanceTitle READ maintenanceTitle NOTIFY maintenanceChanged)
    // [Erase application] (code only) exists only where the profile's default erase is code only
    // (CHESTER app); an LTE MCU is always erased completely behind the confirmation (ADR-0038).
    Q_PROPERTY(bool eraseCodeAvailable READ eraseCodeAvailable NOTIFY maintenanceChanged)
    // Plan 0033 (ADR-0236): the expert setting, the MCU of the maintenance actions ("app" unless
    // expert), the choice [{targetId, title}] (shown only when expert), and which of
    // [Erase everything…] / [Recover…] are shown. The section's fold state lives here so that the
    // troubleshooting hand-off can unfold it (ADR-0049: folded by default).
    Q_PROPERTY(bool expertActions READ expertActions NOTIFY maintenanceChanged)
    Q_PROPERTY(QString maintenanceTarget READ maintenanceTarget WRITE setMaintenanceTarget NOTIFY
                   maintenanceChanged)
    Q_PROPERTY(QVariantList maintenanceTargets READ maintenanceTargets NOTIFY maintenanceChanged)
    Q_PROPERTY(bool eraseAllAvailable READ eraseAllAvailable NOTIFY maintenanceChanged)
    Q_PROPERTY(bool recoverAvailable READ recoverAvailable NOTIFY maintenanceChanged)
    Q_PROPERTY(bool maintenanceExpanded READ maintenanceExpanded WRITE setMaintenanceExpanded NOTIFY
                   maintenanceChanged)
    Q_PROPERTY(bool canRunMaintenance READ canRunMaintenance NOTIFY stateChanged)
    Q_PROPERTY(QString nrfUtilDownloadUrl READ nrfUtilDownloadUrl CONSTANT) // plan 0038 A0
    // The ConfirmDialog texts of the pending erase-all / recover (ADR-0038).
    Q_PROPERTY(QVariantMap confirmation READ confirmation NOTIFY confirmationRequested)
    // ---- plan 0039 (STM32 chips, ADR-0274 ... ADR-0276) ----
    // The kind's target is an STM32 chip: the Options show eraseChip and keepEeprom.
    Q_PROPERTY(bool stm32 READ stm32 NOTIFY kindChanged)
    // "Erase the whole chip first" (default off).
    Q_PROPERTY(bool eraseChip READ eraseChip WRITE setEraseChip NOTIFY optionsChanged)
    // "Keep data EEPROM" (default on; off and disabled while eraseChip).
    Q_PROPERTY(bool keepEeprom READ keepEeprom WRITE setKeepEeprom NOTIFY optionsChanged)
    // The texts of [Erase everything…] / [Recover…]: on an STM32 chip "Erase chip…" and
    // "Unlock (erase)…".
    Q_PROPERTY(QString eraseAllText READ eraseAllText NOTIFY maintenanceChanged)
    Q_PROPERTY(QString recoverText READ recoverText NOTIFY maintenanceChanged)
    // The result ErrorPanel's custom action: "Unlock…" (target.protected on an STM32 chip) or
    // "Use <found chip>" (target.wrong_chip with a curated chip of the tab's device); "" = none.
    Q_PROPERTY(QString errorCustomActionText READ errorCustomActionText NOTIFY stateChanged)
    // ---- plan 0040 (the CHESTER LoRaWAN module, ADR-0352) ----
    // The cabling note of the LoRaWAN card (the `lrw` connection guide, translated).
    Q_PROPERTY(QString lrwCableText READ lrwCableText NOTIFY textsChanged)
    // [Reset] and [Reset and halt] (not for the LoRaWAN module: the final reset of the
    // application MCU in the guided flow restarts it; plan 0040 D9).
    Q_PROPERTY(bool resetAvailable READ resetAvailable NOTIFY maintenanceChanged)
    // ---- plan 0058 Phase C (STICKER over J-Link) ----
    // [Reset and halt] (not on a target with preserved ranges: the plan offers Reset only).
    Q_PROPERTY(bool resetHaltAvailable READ resetHaltAvailable NOTIFY maintenanceChanged)
    // The text and tooltip of [Erase application] ("Erase firmware (keeps identity)" on a target
    // with preserved ranges).
    Q_PROPERTY(QString eraseCodeText READ eraseCodeText NOTIFY maintenanceChanged)
    Q_PROPERTY(QString eraseCodeToolTip READ eraseCodeToolTip NOTIFY maintenanceChanged)
    // "Erase the whole chip first" is offered (STM32 targets without preserved ranges, D8).
    Q_PROPERTY(bool eraseChipAvailable READ eraseChipAvailable NOTIFY kindChanged)
    // "Keep data EEPROM" is offered (STM32 families with a data EEPROM).
    Q_PROPERTY(bool keepEepromAvailable READ keepEepromAvailable NOTIFY kindChanged)
    // "Flashing keeps the serial number, keys and configuration of the STICKER." ("" = none).
    Q_PROPERTY(QString identityNote READ identityNote NOTIFY textsChanged)
    // The card's docs link "Updating from firmware 1.4?" and its URL ("" / empty = none; D18).
    Q_PROPERTY(QString updateGuideText READ updateGuideText NOTIFY textsChanged)
    Q_PROPERTY(QUrl updateGuideUrl READ updateGuideUrl NOTIFY textsChanged)
    // The running operation waits for the target to wake (ADR-0410): the instruction with the
    // window and the countdown ("Still trying for 42 s").
    Q_PROPERTY(bool waitingForWake READ waitingForWake NOTIFY progressChanged)
    Q_PROPERTY(QString wakeText READ wakeText NOTIFY progressChanged)
    Q_PROPERTY(QString wakeCountdownText READ wakeCountdownText NOTIFY progressChanged)
    // What to do after the successful operation (OperationHint, "" = nothing).
    Q_PROPERTY(QString resultHintText READ resultHintText NOTIFY stateChanged)

public:
    // Unscoped: QML compares FlashViewModel.Running etc. with the int property.
    enum OpState : quint8 { // NOLINT(cppcoreguidelines-use-enum-class)
        Idle,
        Running,
        Cancelling,
        Succeeded,
        Failed,
        Cancelled,
    };
    Q_ENUM(OpState)

    static inline const QString pageId = QStringLiteral("flash");
    static constexpr std::chrono::milliseconds deviceInfoWindow{10000};
    static constexpr std::chrono::milliseconds deviceInfoRetryInterval{2500};

    // `mode`: the user mode (plan 0045), owned by AppViewModel, outlives this object.
    FlashViewModel(DeviceTabViewModel* tab, FirmwareServices& services, UiModeController& mode);
    ~FlashViewModel() override;
    FlashViewModel(const FlashViewModel&) = delete;
    FlashViewModel& operator=(const FlashViewModel&) = delete;
    FlashViewModel(FlashViewModel&&) = delete;
    FlashViewModel& operator=(FlashViewModel&&) = delete;

    [[nodiscard]] FirmwareSourceViewModel* source() const { return m_source; }
    [[nodiscard]] int kind() const noexcept { return m_kind; }
    void setKind(int kind);
    [[nodiscard]] QString targetId() const;
    [[nodiscard]] QVariantList kinds() const;
    [[nodiscard]] QString prerequisiteText() const;
    [[nodiscard]] bool haltAvailable() const;
    [[nodiscard]] bool halt() const noexcept { return m_halt; }
    void setHalt(bool halt);
    [[nodiscard]] bool canFlash() const { return cannotFlashReason().isEmpty(); }
    [[nodiscard]] QString cannotFlashReason() const;
    [[nodiscard]] QString flashSummary() const;
    [[nodiscard]] int opState() const noexcept { return m_opState; }
    [[nodiscard]] bool flashOperation() const;
    [[nodiscard]] QString operationTitle() const;
    [[nodiscard]] QVariantList phases() const;
    [[nodiscard]] int currentPhase() const noexcept { return m_currentPhase; }
    [[nodiscard]] int step() const noexcept { return m_step; }
    [[nodiscard]] int steps() const noexcept { return m_steps; }
    [[nodiscard]] QString stepText() const;
    [[nodiscard]] qreal progress() const;
    [[nodiscard]] QString progressText() const;
    [[nodiscard]] bool cancelAvailable() const;
    [[nodiscard]] QString consoleNote() const;
    [[nodiscard]] QString resultText() const;
    [[nodiscard]] QString chipText() const;
    [[nodiscard]] QString deviceFirmwareText() const;
    [[nodiscard]] QString resultDeviceText() const;
    [[nodiscard]] ErrorInfo error() const;
    [[nodiscard]] int errorAction() const;
    [[nodiscard]] QString maintenanceTitle() const;
    [[nodiscard]] bool eraseCodeAvailable() const;
    [[nodiscard]] bool canRunMaintenance() const;
    [[nodiscard]] static QString nrfUtilDownloadUrl();
    [[nodiscard]] bool expertActions() const;
    [[nodiscard]] QString maintenanceTarget() const { return m_maintenanceTarget; }
    // Another MCU than the console target only with the expert actions (ignored otherwise).
    void setMaintenanceTarget(const QString& targetId);
    [[nodiscard]] QVariantList maintenanceTargets() const;
    // Plan 0039: [Erase chip…] of an STM32 chip is always offered (behind its confirmation).
    // Plan 0058 (ADR-0407): on a target with preserved ranges only in Expert mode.
    [[nodiscard]] bool eraseAllAvailable() const;
    [[nodiscard]] bool recoverAvailable() const;
    [[nodiscard]] bool maintenanceExpanded() const noexcept { return m_maintenanceExpanded; }
    void setMaintenanceExpanded(bool expanded);
    // The target.protected hand-off (plan 0033 E, ADR-0236): unfolds Maintenance on `targetId`
    // and shows [Recover…] for it until a recover of that MCU ran or the device changed.
    Q_INVOKABLE void revealRecover(const QString& targetId);

    Q_INVOKABLE void flash();
    Q_INVOKABLE void cancel();
    Q_INVOKABLE void reset(bool halt);
    // Refused where eraseCodeAvailable is false.
    Q_INVOKABLE void eraseCode();
    // Plan 0033 (ADR-0234): [Update LTE firmware…] of the LTE kind (opens the LTE update wizard).
    Q_INVOKABLE void requestLteUpdate();
    // ConfirmDialog texts (ADR-0038): {title, body, items, consequence, acceptText}.
    Q_INVOKABLE [[nodiscard]] QVariantMap describeEraseAll() const;
    Q_INVOKABLE void eraseAll();
    Q_INVOKABLE [[nodiscard]] QVariantMap describeRecover() const;
    Q_INVOKABLE void recover();
    // [Erase everything…] / [Recover…]: prepares the confirmation and emits
    // confirmationRequested (QML opens the ConfirmDialog); confirm() runs the confirmed action on
    // the MCU the dialog named, and refuses it when the kind's MCU or the device changed since.
    // Plan 0058 (ADR-0407): on a target with preserved ranges the confirmation is typed: the map
    // has `confirmWord` ("erase") and `confirmPrompt`, and confirm() runs the action only when
    // `typed` is that word (confirmationAccepts(); never pre-filled by the page).
    Q_INVOKABLE void requestConfirmation(bool recover);
    Q_INVOKABLE void confirm(const QString& typed = QString());
    Q_INVOKABLE [[nodiscard]] bool confirmationAccepts(const QString& typed) const;
    [[nodiscard]] QVariantMap confirmation() const { return m_confirmation; }
    [[nodiscard]] bool stm32() const;
    [[nodiscard]] bool eraseChip() const noexcept { return m_eraseChip; }
    void setEraseChip(bool erase);
    [[nodiscard]] bool keepEeprom() const noexcept { return m_keepEeprom && !m_eraseChip; }
    void setKeepEeprom(bool keep);
    [[nodiscard]] QString eraseAllText() const;
    [[nodiscard]] QString recoverText() const;
    [[nodiscard]] QString errorCustomActionText() const;
    // [Unlock…] opens the unlock confirmation for the failed operation's chip; [Use <found>]
    // switches the tab to the found chip (DeviceTabViewModel::changeTarget, never silently).
    Q_INVOKABLE void triggerCustomAction();
    [[nodiscard]] QString lrwCableText() const;
    [[nodiscard]] bool resetAvailable() const;
    [[nodiscard]] bool resetHaltAvailable() const;
    [[nodiscard]] QString eraseCodeText() const;
    [[nodiscard]] QString eraseCodeToolTip() const;
    [[nodiscard]] bool eraseChipAvailable() const;
    [[nodiscard]] bool keepEepromAvailable() const;
    [[nodiscard]] QString identityNote() const;
    [[nodiscard]] QString updateGuideText() const;
    [[nodiscard]] QUrl updateGuideUrl() const;
    [[nodiscard]] bool waitingForWake() const;
    [[nodiscard]] QString wakeText() const;
    [[nodiscard]] QString wakeCountdownText() const;
    [[nodiscard]] QString resultHintText() const;
    // Plan 0040: the request the LoRaWAN module wizard runs; set just before the page opens it
    // (flash() of the LoRaWAN kind, the `lrw` maintenance actions) and taken once by the wizard.
    [[nodiscard]] std::optional<device::LrwUpdateProcedure::Request> takeLrwRequest();
    // Back from the result card to the form (the source stays loaded).
    Q_INVOKABLE void dismissResult();
    // [Open console] of the success card.
    Q_INVOKABLE void openConsole();
    // The result ErrorPanel's primary action (ErrorAction): ChooseFile -> back to the form and
    // chooseFileRequested; OpenSettings -> back to the form and settingsRequested; Retry -> the
    // same flash request again (the image, MCU and options of the failed flash, whatever the
    // source card holds now); maintenance: back to the form.
    Q_INVOKABLE void triggerErrorAction(int action);

    // The phase titles of the stepper (translated), exposed for tests.
    [[nodiscard]] static QString phaseTitle(firmware::ProgramPhase phase);

signals:
    void kindChanged();
    void haltChanged();
    void stateChanged();
    void progressChanged();
    void textsChanged();
    void deviceInfoChanged();
    void chooseFileRequested();
    // QML opens the Settings tab at `sectionId` (0021: "nrfutil", "jlink" or "").
    void settingsRequested(const QString& sectionId);
    void confirmationRequested();
    void maintenanceChanged();
    void optionsChanged();
    // [Update LTE firmware…] (plan 0033): the tab opens the LTE update wizard.
    void lteUpdateRequested();
    // A text for screen readers (operation started / finished; design system § 6).
    void announcement(const QString& text);

private:
    // One flash as started (kept for Retry).
    struct FlashRequest {
        device::OperationKind kind = device::OperationKind::Flash; // Flash, LteBundle or Modem
        QString targetId;
        LoadedSource source;
        device::FlashOptions options;
        QString sourceName;
        // Plan 0058: the prepared firmware it flashes ("2.0.0", "STICKER debug 2.0.0"; "" = a
        // file).
        QString preparedLabel;
    };
    // The maintenance action of the open ConfirmDialog and the MCU it names.
    struct PendingConfirmation {
        bool recover = false;
        QString targetId;
        QString profileId;
        bool typed = false; // plan 0058: the typed confirmation of a target with preserved ranges
    };
    struct RunningOperation {
        device::OperationId id = 0;
        device::OperationKind kind = device::OperationKind::Flash;
        QString targetId;
        QString sourceName; // the file of a flash
        QPointer<device::DeviceSession> session;
    };
    // Plan 0058: why the typed confirmation is needed for the action of `targetId`.
    [[nodiscard]] bool identityTarget(const QString& targetId) const;
    // Plan 0058 (ADR-0454): the unlock of this STM32 target can run (its family is verified).
    [[nodiscard]] bool unlockAvailable(const QString& targetId) const;
    // Plan 0058: the tab's console target is an STM32 (the STICKER over J-Link).
    [[nodiscard]] bool stm32ConsoleTab() const;
    [[nodiscard]] static QString confirmWord();

    void runFlash(const FlashRequest& request);
    // `typedConfirmed`: the typed confirmation of a target with preserved ranges was given.
    void runEraseAll(const QString& target, bool typedConfirmed = false);
    void runRecover(const QString& target);
    void runUnlock(const QString& target, bool typedConfirmed = false);
    // [Unlock…] of the result ErrorPanel (target.protected) is offered.
    [[nodiscard]] bool unlockOffered() const;
    // "2.0.0" / "STICKER debug 2.0.0" for the result text of a prepared firmware.
    [[nodiscard]] static QString
    preparedLabel(const std::optional<firmware::DesignatedFirmware>& firmware,
                  const device::TargetProfile* target);
    [[nodiscard]] bool isStm32Target(const QString& targetId) const;
    // Plan 0040: the CHESTER LoRaWAN module, reached only by the guided procedure (ADR-0352).
    [[nodiscard]] bool isGuidedTarget(const QString& targetId) const;
    void flashLrw();
    // Opens the LoRaWAN module wizard with `request` (pending until the wizard takes it).
    void openLrwWizard(device::LrwUpdateProcedure::Request request);
    // Plan 0039: the curated chip of a target.wrong_chip result that the tab's device has.
    [[nodiscard]] const device::TargetProfile* foundChipTarget() const;
    [[nodiscard]] bool kindAllowed(FirmwareSourceViewModel::Kind kind) const;
    // The reason of cannotFlashReason() that comes from the source ("" = ready).
    [[nodiscard]] QString sourceProblem() const;
    void start(device::OperationKind kind, const QString& target,
               const std::function<Result<device::OperationId>(device::DeviceSession&)>& run);
    void onSessionChanged();
    void onProgress(device::OperationId id, const device::OperationProgress& progress);
    void onFinished(device::OperationId id, const device::OperationResult& result);
    void finish(device::OperationKind kind, const Status& status,
                std::chrono::milliseconds duration, const std::optional<device::ChipInfo>& chip,
                std::optional<device::OperationHint> hint = std::nullopt);
    void applyDefaultKind();
    void watchNewDeviceInfo();
    void stopDeviceInfoWatch();
    void startDeviceInfoWindow();
    void onDeviceInfoChanged();
    void retranslate();
    [[nodiscard]] const device::DeviceProfile* profile() const;
    [[nodiscard]] const device::TargetProfile* targetProfile(const QString& id) const;
    [[nodiscard]] bool otherOperationRunning() const;
    [[nodiscard]] bool needsNrfUtil() const;
    [[nodiscard]] static QString busyText(device::OperationKind kind);
    [[nodiscard]] QVariantMap describeErase(bool recover) const;
    // describeErase() of a target that loses its identity (plan 0058) and of an STM32 (plan 0039).
    [[nodiscard]] static QVariantMap describeIdentityErase(bool recover, const QString& mcu);
    [[nodiscard]] QVariantMap describeStm32Erase(bool recover, const QString& mcu) const;
    // resultText() of a succeeded operation.
    [[nodiscard]] QString succeededText(const QString& mcu) const;
    void onExpertActionsChanged();

    DeviceTabViewModel* m_tab; // parent
    FirmwareServices& m_services;
    UiModeController& m_mode;
    FirmwareSourceViewModel* m_source = nullptr; // child
    FirmwareSourceViewModel::Kind m_kind = FirmwareSourceViewModel::AppFirmware;
    // The kind was chosen in this tab (ADR-0055: remembered per tab for the session, in memory
    // only); until then it follows the tab's target.
    bool m_kindChosen = false;
    bool m_halt = false;
    bool m_eraseChip = false;
    bool m_keepEeprom = true;
    QString m_maintenanceTarget =
        QStringLiteral("app"); // the console target (set in the constructor)
    QString m_revealedRecover; // the MCU whose [Recover…] the hand-off revealed ("" = none)
    bool m_maintenanceExpanded = false;
    QPointer<device::DeviceSession> m_session;
    std::vector<QMetaObject::Connection> m_sessionConnections;
    std::optional<RunningOperation> m_running;
    OpState m_opState = Idle;
    device::OperationKind m_lastKind = device::OperationKind::Flash;
    QString m_lastTarget;
    QString m_lastSourceName;
    QString m_lastPreparedLabel;                 // plan 0058: of the last flash
    std::optional<device::OperationHint> m_hint; // plan 0058: of the last successful operation
    std::optional<FlashRequest> m_lastFlash;     // Retry
    std::span<const firmware::ProgramPhase> m_plannedPhases;
    int m_currentPhase = -1;
    int m_step = 1;
    int m_steps = 1;
    std::uint64_t m_done = 0;
    std::uint64_t m_total = 0;
    firmware::ProgramPhase m_phase = firmware::ProgramPhase::Connecting;
    std::chrono::milliseconds m_elapsed{};
    std::chrono::milliseconds m_duration{};
    std::optional<device::ChipInfo> m_chip;
    std::optional<Error> m_error;
    bool m_cancelRequested = false;
    bool m_resetHalt = false; // of the last reset (result text)
    QVariantMap m_confirmation;
    std::optional<PendingConfirmation> m_pending; // of the open confirmation
    // Plan 0040: the request of the LoRaWAN module wizard while it opens.
    std::optional<device::LrwUpdateProcedure::Request> m_lrwRequest;
    // 0021: the window after an application flash in which `info show` answers.
    QTimer m_deviceInfoDeadline;
    QTimer m_deviceInfoRetry;
    QString m_newDeviceFirmware;
    bool m_awaitingAttach = false; // the 10 s window starts when the console re-attaches (P9)
};

} // namespace hwio::gui
