#pragma once

// DeviceTabViewModel - one device tab (plan/features/0004-m3-gui-shell.md, B2 and § Page-extension
// contract; ADR-0043, ADR-0053, ADR-0059, ADR-0061, ADR-0063).
//
// A tab starts in ChoosingDevice (the probe picker) or, when restored, Disconnected with its
// profile, target and probe serial number. It owns at most one DeviceSession (opened on Connect or
// by a page through ensureSession(); never at start) and one ConsoleLog for all its sessions
// (ADR-0063), and the view models of the per-tab pages of the PageRegistry (Qt parent ownership).
// Pages never own or close the session. A page may keep a pointer only as QPointer, or re-read
// session() on sessionChanged, which is emitted whenever the session is replaced or released,
// also by shutdown() (tab close, quit) before the session is deleted (review S3). Disconnect
// closes the session (the worker is joined, the probe lock and the registry slot are released at
// once) and the QObject is deleted on the next event-loop turn; the log stays.
//
// Busy: one page at a time (setBusy / clearBusy). The tab state is Busy, the rail shows the
// page's badge, the device bar shows the busy text, and closing the tab or quitting asks with the
// page's confirmation text; [Cancel and close] calls the page's cancel callback and the tab closes
// when the page calls clearBusy() (closeReady).
//
// The shell (this class) owns all console markers (ADR-0063, review S5): "— connected —",
// "— disconnected —", "— disconnected: <cause> —" on connection changes, "— paused: <busy text> —"
// on setBusy and "— resumed —" when the busy page clears; pages never add these markers.
//
// Plan 0012 (ADR-0081, ADR-0228): a tab has a transport, "jlink" or "ble". A Bluetooth tab owns at
// most one BleSession instead of the DeviceSession (consoleSession() is either; session() stays the
// J-Link DeviceSession, nullptr in a Bluetooth tab, for operations). Its pages that need operations
// (PageDescriptor::needsOperations) are disabled with pageDisabledReason().
//
// Plan 0044 (ADR-0325): a third transport "remote": the tab joined a remote support session and
// owns a RemoteConsoleSession (consoleSession()); never restored, no `info show` and no other
// silent shell query is ever sent to the customer's device, the Flash page shows the remote
// operations (RemoteJoinViewModel). An ended session stays (read-only) so the log can be saved.
// Every tab has a RemoteShareViewModel (sharing its J-Link or BLE console) and a
// RemoteJoinViewModel (the joiner state of a remote tab).
//
// Plan 0052 (ADR-0386): every tab owns its WizardViewModel (one wizard per tab; a child). While a
// wizard is open the page id "wizard" (wizardPageId()) can be current: the wizard view replaces the
// page area; when the wizard closes the page shown before it comes back (unless a hand-off chose
// another page meanwhile). "wizard" is not a registered page (no shortcut, no page view model) and
// is never saved. shutdown() closes the wizard first, while the session still exists (review V2).
//
// Plan 0042 (ADR-0348): a fourth transport "nfc": the tab is the tab of one STICKER and owns its
// StickerTabViewModel (sticker(), a child that owns the StickerSession; never a ConsoleSession, so
// session() and consoleSession() stay nullptr). The NFC view of Choose device is nfcPicker(); a
// STICKER it reads opens this tab - or, when another tab shows that serial, that tab gets the
// session and is shown. Only the pages registered for "nfc" (PageDescriptor::transports) are in its
// rail; the console pages only in the other transports (pageAvailable()).
//
// Ownership: child of DeviceTabListModel (Qt parent). GUI thread only.

#include "hwio/core/localized_text.h"
#include "hwio/core/result.h"
#include "hwio/device/device_info.h"
#include "hwio/device/device_info_watcher.h"
#include "hwio/device/firmware_identity.h"
#include "hwio/device/session_events.h"
#include "hwio/device/shell_query.h"
#include "viewmodels/ble_picker_view_model.h"
#include "viewmodels/connection_view_model.h"
#include "viewmodels/nfc_picker_view_model.h"
#include "viewmodels/probe_picker_view_model.h"
#include "viewmodels/remote_join_view_model.h"
#include "viewmodels/remote_share_view_model.h"
#include "viewmodels/sticker_tab_view_model.h"
#include "wizard/wizard_view_model.h"

#include <QObject>
#include <QString>
#include <QStringLiteral>
#include <QUrl>
#include <QVariantMap>
#include <QtCore/qobjectdefs.h>
#include <QtQmlIntegration>
#include <QtTypes>

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace hwio::jlink {
struct LocatorOptions;
} // namespace hwio::jlink

namespace hwio::firmware {
class FirmwareCache;
} // namespace hwio::firmware

namespace hwio::remote {
class RemoteConsoleSession;
} // namespace hwio::remote

namespace hwio::device {
class BleSession;
class ConsoleLog;
class ConsoleSession;
class DeviceSession;
class SessionRegistry;
struct DeviceProfile;
} // namespace hwio::device

namespace hwio::gui {

class BleService;
class NfcService;
class PageRegistry;
class ProbeFirmwareViewModel;
class ProbeScanner;
class SettingsStore;
class StickerDatabaseService;
class WizardRegistry;

// What a tab needs from the application (AppViewModel; tests build their own).
struct TabContext {
    device::SessionRegistry* registry = nullptr; // outlives the tabs
    SettingsStore* settings = nullptr;           // outlives the tabs
    const PageRegistry* pages = nullptr;         // may be null (no pages)
    ProbeScanner* scanner = nullptr;             // may be null (no probe list)
    BleService* ble = nullptr;                   // may be null (no Bluetooth; plan 0012)
    // The locator options for opening a session (environment, setting, search paths).
    std::function<jlink::LocatorOptions()> locatorOptions;
    // The 0-based index of another tab that uses this probe, -1 = none.
    std::function<int(std::uint32_t serial, const DeviceTabViewModel* self)> tabUsingProbe;
    // Plan 0012: the 0-based index of another tab that uses this Bluetooth device, -1 = none.
    std::function<int(const QString& deviceId, const DeviceTabViewModel* self)> tabUsingBleDevice;
    // Plan 0012: "hwio, PID 1234" when another program holds the device's BleLock, "" otherwise.
    std::function<QString(const QString& deviceId)> bleOtherProgram;
    // Shows a toast (AppViewModel, ≤ 3 visible); may be empty.
    std::function<void(QString)> showToast;
    // Plan 0028 (ADR-0202): AppViewModel::copyToClipboard(text, toast); toast "" = the default.
    std::function<void(const QString& text, const QString& toast)> copyToClipboard;
    // M4 (plan/features/0007): opens a wizard for this tab (AppViewModel's WizardLauncher); may be
    // empty.
    // `fromRemote`: support's request on a shared tab (ADR-0363; plan 0056 D-6).
    std::function<void(const QString& wizardId, DeviceTabViewModel* tab, bool fromRemote)>
        openWizard;
    // Plan 0052: the registered wizards (embedded step controls) for the tab's WizardViewModel;
    // may be null (an empty registry).
    const WizardRegistry* wizards = nullptr; // outlives the tabs
    // Plan 0012: opens a system URL (Bluetooth / privacy settings); empty: QDesktopServices.
    std::function<void(const QUrl& url)> openUrl;
    // Plan 0036: the J-Link firmware update (AppViewModel's); may be null (no banner action).
    ProbeFirmwareViewModel* probeFirmware = nullptr; // outlives the tabs
    // Plan 0044: the firmware cache of remote flash requests (AppViewModel's); may be null.
    firmware::FirmwareCache* firmwareCache = nullptr; // outlives the tabs
    // Plan 0042: NFC (may be null: no NFC view) and the STICKER key file (may be null).
    NfcService* nfc = nullptr;                  // outlives the tabs
    StickerDatabaseService* stickers = nullptr; // outlives the tabs
    // The 0-based index of another tab whose STICKER session uses this reader, -1 = none.
    std::function<int(const QString& reader, const DeviceTabViewModel* self)> tabUsingNfcReader;
    // Plan 0043 (merge 2026-12-02): a tool of any tab (batch scan, raw NFC console) holds `reader`
    // (the STICKER tabs' automatic re-read pauses, ADR-0459); and the hold of a tab changed (the
    // tabs refresh their watch). Empty: only this tab's own hold counts.
    std::function<bool(const QString& reader)> nfcReaderHeld;
    std::function<void()> nfcReaderHoldChanged;
    // Another tab of the STICKER `serial` (not choosing), or nullptr.
    std::function<DeviceTabViewModel*(std::uint32_t serial, const DeviceTabViewModel* self)>
        stickerTab;
    // A new tab for another STICKER (appended), nullptr when the tab limit is reached.
    std::function<DeviceTabViewModel*()> newStickerTab;
    // Makes `tab` the current tab.
    std::function<void(DeviceTabViewModel* tab)> showTab;
    // Plan 0058 (C4, ADR-0410): opens a new tab on Connect via J-Link with `profileId` preselected
    // and its connection guide (the Connect wizard); may be empty.
    std::function<void(const QString& profileId)> openJLinkTab;
    // Plan 0078 (ADR-0507): J-Link use (JLinkUseController::enabled); empty = on. The tab is told
    // about a change by onJLinkUseChanged().
    std::function<bool()> jlinkEnabled;
};

class DeviceTabViewModel : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Owned by DeviceTabListModel")

    Q_PROPERTY(State state READ state NOTIFY stateChanged)
    Q_PROPERTY(bool hasError READ hasError NOTIFY stateChanged)
    Q_PROPERTY(QString title READ title NOTIFY titleChanged)
    Q_PROPERTY(hwio::gui::ProbePickerViewModel* picker READ picker CONSTANT)
    // Plan 0012: "jlink" | "ble" (plan 0042: | "nfc"); changeable while choosing (the
    // Choose-device switch).
    Q_PROPERTY(QString transport READ transport WRITE setTransport NOTIFY transportChanged)
    Q_PROPERTY(hwio::gui::BlePickerViewModel* blePicker READ blePicker CONSTANT)
    // Plan 0012: the application has Bluetooth (the Choose-device switch is shown).
    Q_PROPERTY(bool bluetoothAvailable READ bluetoothAvailable CONSTANT)
    // Plan 0042: the NFC view of Choose device and the STICKER of an "nfc" tab.
    Q_PROPERTY(hwio::gui::NfcPickerViewModel* nfcPicker READ nfcPicker CONSTANT)
    Q_PROPERTY(hwio::gui::StickerTabViewModel* sticker READ sticker CONSTANT)
    Q_PROPERTY(bool nfcAvailable READ nfcAvailable CONSTANT)
    // Plan 0078 (ADR-0507, D11, D17): the J-Link view, the [J-Link] button of Choose device and
    // the J-Link pages (Flash) are shown - J-Link use is on, or this tab is a J-Link tab that keeps
    // them while it is off (opened before the switch-off, by MCP `connect`, or by "Update firmware
    // over J-Link…", R1) until it chooses another device.
    Q_PROPERTY(bool jlinkAvailable READ jlinkAvailable NOTIFY jlinkAvailableChanged)
    Q_PROPERTY(hwio::gui::ConnectionViewModel* connection READ connection CONSTANT)
    Q_PROPERTY(QObjectList pageViewModels READ pageViewModels CONSTANT) // in PageRegistry order
    Q_PROPERTY(QString currentPage READ currentPage WRITE setCurrentPage NOTIFY currentPageChanged)
    Q_PROPERTY(QString busyPage READ busyPage NOTIFY busyChanged) // "" when idle
    Q_PROPERTY(QString busyText READ busyText NOTIFY busyChanged)
    // 0021 (ADR-0166): the firmware in the device from `info show` after the console attached:
    // {valid, fwName, fwVersion, text ("hio-chester-push-fm v4.0.1")}; invalid while unknown.
    Q_PROPERTY(QVariantMap deviceInfo READ deviceInfo NOTIFY deviceInfoChanged)
    // Plan 0014 (ADR-0243, ADR-0244): the AI client that opened this tab over MCP ("" = the user;
    // shown as the "AI" badge, such tabs are not restored) and an AI send_command running now (the
    // console input hint, ADR-0105).
    Q_PROPERTY(QString openedBy READ openedBy NOTIFY aiStateChanged)
    Q_PROPERTY(bool aiCommandActive READ aiCommandActive NOTIFY aiStateChanged)
    // Plan 0044: sharing this console with support / the joiner state of a remote tab.
    Q_PROPERTY(hwio::gui::RemoteShareViewModel* remoteShare READ remoteShare CONSTANT)
    Q_PROPERTY(hwio::gui::RemoteJoinViewModel* remoteJoin READ remoteJoin CONSTANT)
    // Plan 0052 (ADR-0386): the wizard of this tab (at most one open).
    Q_PROPERTY(hwio::gui::WizardViewModel* wizard READ wizard CONSTANT)

public:
    // Unscoped: QML compares DeviceTabViewModel.Connected etc. with the int property.
    enum State : quint8 { // NOLINT(cppcoreguidelines-use-enum-class)
        ChoosingDevice,
        Disconnected,
        Connecting,
        Connected,
        Busy
    };
    Q_ENUM(State)

    // A new tab in ChoosingDevice.
    DeviceTabViewModel(TabContext context, QObject* parent);
    ~DeviceTabViewModel() override; // closes the session
    DeviceTabViewModel(const DeviceTabViewModel&) = delete;
    DeviceTabViewModel& operator=(const DeviceTabViewModel&) = delete;
    DeviceTabViewModel(DeviceTabViewModel&&) = delete;
    DeviceTabViewModel& operator=(DeviceTabViewModel&&) = delete;

    [[nodiscard]] State state() const;
    [[nodiscard]] bool hasError() const;
    [[nodiscard]] QString title() const;
    [[nodiscard]] ProbePickerViewModel* picker() const { return m_picker; }
    [[nodiscard]] BlePickerViewModel* blePicker() const { return m_blePicker; }
    [[nodiscard]] QString transport() const { return m_transport; }
    [[nodiscard]] bool isBle() const { return m_transport == bleTransport(); }
    [[nodiscard]] bool bluetoothAvailable() const noexcept { return m_context.ble != nullptr; }
    [[nodiscard]] NfcPickerViewModel* nfcPicker() const { return m_nfcPicker; }
    [[nodiscard]] StickerTabViewModel* sticker() const { return m_sticker; }
    [[nodiscard]] bool nfcAvailable() const noexcept { return m_context.nfc != nullptr; }
    [[nodiscard]] bool isNfc() const { return m_transport == nfcTransport(); }
    [[nodiscard]] static QString nfcTransport() { return QStringLiteral("nfc"); }
    // Only while choosing; remembered as ui/lastTransport (ADR-0081). Plan 0078: "jlink" is
    // refused while J-Link use is off.
    void setTransport(const QString& transport);
    // Plan 0078 (ADR-0507): J-Link use is on (TabContext::jlinkEnabled; empty = on).
    [[nodiscard]] bool jlinkEnabled() const;
    // The transport of a new tab (before ui/lastTransport) and of a tab that leaves a remote
    // session or a J-Link device while J-Link is off: J-Link when on, else Bluetooth, else NFC,
    // else J-Link (Choose device then shows the D16 empty state).
    [[nodiscard]] QString defaultLocalTransport() const;
    [[nodiscard]] bool jlinkAvailable() const;
    // J-Link use changed: a tab choosing on the J-Link view (not kept, D17) moves to
    // defaultLocalTransport(); the J-Link pages follow.
    void onJLinkUseChanged();
    // Plan 0078 (D5): while choosing, Choose device in defaultLocalTransport() (not remembered).
    void showDefaultLocalTransport();
    [[nodiscard]] static QString jlinkTransport() { return QStringLiteral("jlink"); }
    [[nodiscard]] static QString bleTransport() { return QStringLiteral("ble"); }
    // Plan 0044.
    [[nodiscard]] static QString remoteTransport() { return QStringLiteral("remote"); }
    [[nodiscard]] bool isRemote() const { return m_transport == remoteTransport(); }
    // Plan 0012: why a page cannot be used in this tab ("" = it can): pages with
    // PageDescriptor::needsOperations in a Bluetooth tab.
    Q_INVOKABLE [[nodiscard]] QString pageDisabledReason(const QString& pageId) const;
    // Plan 0042: the per-tab page is registered for this tab's transport (rail, setCurrentPage).
    Q_INVOKABLE [[nodiscard]] bool pageAvailable(const QString& pageId) const;
    // ADR-0459: the Nth (1-based) page this tab shows in the rail (pageAvailable, registry order);
    // "" when there is none. pageNumber(): the position of `pageId` (1..9), 0 = none (no shortcut).
    Q_INVOKABLE [[nodiscard]] QString pageAt(int number) const;
    Q_INVOKABLE [[nodiscard]] int pageNumber(const QString& pageId) const;
    [[nodiscard]] ConnectionViewModel* connection() const { return m_connection; }
    [[nodiscard]] QObjectList pageViewModels() const { return m_pageViewModels; }
    [[nodiscard]] QString currentPage() const { return m_currentPage; }
    // ADR-0369: a status line in the console ("— text —", a marker kept in the log and its file).
    void addStatusLine(const QString& text) {
        const QString line = QStringLiteral("— %1 —").arg(text);
        addMarker(LocalizedText{.translated = line, .english = line}); // remote: non-goal of 0050
    }
    // A registered page the tab can use, or wizardPageId() while the wizard is open.
    void setCurrentPage(const QString& pageId);
    [[nodiscard]] QString busyPage() const;
    [[nodiscard]] QString busyText() const;
    // The view model of a per-tab page (nullptr when unknown or without a view model).
    Q_INVOKABLE [[nodiscard]] QObject* pageViewModel(const QString& pageId) const;

    // --- contract for pages (C++ only) ---
    // The J-Link session; nullptr while choosing / disconnected and in a Bluetooth tab.
    [[nodiscard]] device::DeviceSession* session() const;
    // Plan 0012 (ADR-0079): the console of either transport; nullptr while none.
    [[nodiscard]] device::ConsoleSession* consoleSession() const;
    // Plan 0012: the Bluetooth session; nullptr in a J-Link tab or while none.
    [[nodiscard]] device::BleSession* bleSession() const;
    // Plan 0044: the remote session of a remote tab; nullptr otherwise or while none.
    [[nodiscard]] remote::RemoteConsoleSession* remoteSession() const;
    [[nodiscard]] RemoteShareViewModel* remoteShare() const { return m_remoteShare; }
    [[nodiscard]] RemoteJoinViewModel* remoteJoin() const { return m_remoteJoin; }
    [[nodiscard]] WizardViewModel* wizard() const { return m_wizard; }
    // Plan 0052: the page id of the open wizard's view.
    [[nodiscard]] static QString wizardPageId() { return QStringLiteral("wizard"); }
    [[nodiscard]] firmware::FirmwareCache* firmwareCache() const { return m_context.firmwareCache; }
    [[nodiscard]] SettingsStore* settingsStore() const { return m_context.settings; }
    // Opens the tab's session when none exists: always on the console target, with RTT when the
    // target has an RTT console. Operations carry their own target (ADR-0057), so a page never
    // opens a session on another target (review S2). No-op when a working session exists; a
    // stopped one (fatal error) is replaced. Errors: those of DeviceSession::open,
    // dependency.jlink_not_found, usage.invalid_argument (no probe chosen), internal.busy.
    // M4 (plan/features/0007, ADR-0069; reconciled with S2, awaiting user confirmation):
    // `connectTarget` = false opens a probe-only session (ProbeOpen: probe open and locked, the
    // target not connected) on the console target, for a wizard's Diagnose; operations and
    // diagnose() carry their own target. With true, an existing probe-only session is promoted
    // (DeviceSession::startConnection, RTT when the target has a console).
    // A Bluetooth tab: usage.invalid_argument ("needs a J-Link"), operations are J-Link only.
    [[nodiscard]] Status ensureSession(bool connectTarget = true);
    // ADR-0300: the tab is the single owner of the probe-only session that wizards use.
    // ensureWizardSession() = ensureSession(false); a session it opens is marked as the wizards'
    // (wizardOwnsSession) and passes between wizards chained on this tab. The mark ends when the
    // session is promoted (connectDevice / [Connect]) or released.
    // releaseWizardSessionWhenIdle(): the last wizard on the tab has closed without a
    // session-consuming hand-off: the wizards' session is closed as soon as the tab is not busy
    // and no operation runs on it. keepWizardSession(): a wizard opened on the tab (cancels a
    // pending release).
    [[nodiscard]] Status ensureWizardSession();
    [[nodiscard]] bool wizardOwnsSession() const noexcept { return m_wizardSession; }
    void releaseWizardSessionWhenIdle();
    void keepWizardSession();
    // ADR-0300 per tab (plan 0056 D-8, ADR-0391): a hand-off to another per-tab wizard on this tab
    // is pending (AppViewModel::openChainedWizard). While it is pending, the closing wizard leaves
    // the page on the wizard view and keeps the wizards' session. Clearing it while no wizard is
    // open (the chained open failed) restores the page and releases the session when idle.
    void setWizardChainPending(bool pending);
    [[nodiscard]] bool wizardChainPending() const noexcept { return m_wizardChainPending; }
    // M4 (plan/features/0007): opens the wizard `wizardId` for this tab (WizardLauncher).
    // `fromRemote`: support's LTE update request (ADR-0363), opens while the setup wizard is open.
    Q_INVOKABLE void openWizard(const QString& wizardId, bool fromRemote = false);
    [[nodiscard]] const device::DeviceProfile& profile() const;
    [[nodiscard]] QString consoleTargetId() const;
    // One log for all sessions of this tab (ADR-0063); passed as SessionOptions::consoleLog.
    [[nodiscard]] const std::shared_ptr<device::ConsoleLog>& consoleLog() const;
    // Busy: one page at a time; a second page's setBusy is ignored (logged). `cancel` is called
    // on [Cancel and close] / quit.
    void setBusy(const QString& pageId, QString busyText, QString confirmText,
                 std::function<void()> cancel);
    void clearBusy(const QString& pageId);
    void showToast(QString text); // queued in AppViewModel (≤ 3 visible)
    // Plan 0012: a system settings URL (TabContext::openUrl).
    void openExternalUrl(const QUrl& url);
    // Plan 0028 (ADR-0202): clipboard + toast ("Copied to clipboard." unless `toast` is given).
    void copyToClipboard(const QString& text, const QString& toast = QString());

    // --- shell (AppViewModel, ConnectionViewModel) ---
    // Leaves ChoosingDevice with this configuration (restore or the picker); never connects.
    // Returns false when the profile or target is unknown. ADR-0233: the tab always uses the
    // profile's console target, whatever target is requested (a tab saved with "lte").
    // Plan 0039 (ADR-0275): [Use <found chip>] of target.wrong_chip - the tab of a profile without
    // a console (STM32 chip) switches to another chip of its profile on the same probe (the
    // session is released and opened again on the new chip). False when not possible.
    Q_INVOKABLE bool changeTarget(const QString& targetId);
    bool configure(const QString& profileId, const QString& requestedTarget, std::uint32_t serial,
                   const QString& product = {});
    // Plan 0012: the Bluetooth variant (restore or the Bluetooth picker); never connects. Returns
    // false when the profile is unknown or has no Bluetooth, or the id is empty.
    bool configureBle(const QString& profileId, const QString& deviceId, const QString& name);
    // Plan 0044: a remote tab joining session `code` on `relay` (an https relay URL); never
    // connects. Returns false for an invalid code or relay.
    bool configureRemote(const QString& code, const QUrl& relay);
    // Plan 0042: the STICKER tab of `reader` (never connects; the STICKER session is
    // StickerTabViewModel's). False when the reader is empty or there is no NFC profile.
    bool configureNfc(const QString& reader);
    // Plan 0058 (C4, D17): [Update over J-Link…] of sticker.legacy_firmware and the Info page's
    // [Update firmware over J-Link…]: a new tab on Connect via J-Link with STICKER preselected and
    // the connection guide (this NFC tab stays as it is).
    Q_INVOKABLE void updateStickerOverJLink() const;
    // Plan 0058 (C4): a tab that chooses a device: the J-Link view with `profileId` preselected
    // (not remembered as ui/lastTransport). False when not choosing or the profile has no J-Link
    // target.
    bool chooseJLinkDevice(const QString& profileId);
    // Plan 0042: takes a STICKER session another tab opened for this tab's STICKER (or for a new
    // tab) and shows it.
    void adoptSticker(std::unique_ptr<device::StickerSession> session,
                      const sticker::proto::BasicInfo& basic);
    [[nodiscard]] QString bleDeviceId() const { return m_bleId; }
    [[nodiscard]] QString bleDeviceName() const { return m_bleName; }
    // Plan 0012 (ADR-0227): app-initiated pairing of the tab's Bluetooth device (Linux, Windows);
    // reconnects when it succeeded, shows the error otherwise.
    void pairDevice();
    [[nodiscard]] bool pairing() const noexcept { return m_pairing; }
    [[nodiscard]] bool choosing() const noexcept { return m_choosing; }
    [[nodiscard]] QString profileId() const;
    [[nodiscard]] std::optional<std::uint32_t> probeSerial() const noexcept { return m_serial; }
    [[nodiscard]] QString product() const { return m_product; }
    // Plan 0036: TabContext::probeFirmware (may be null).
    [[nodiscard]] ProbeFirmwareViewModel* probeFirmware() const { return m_context.probeFirmware; }
    // Device bar actions.
    void connectDevice();
    void disconnectDevice();
    void reconnect();
    // Back to the picker (closes the session, keeps the log). Plan 0056 (D-11, ADR-0391): refused
    // with a toast while a wizard that works on this tab's device (localDeviceOnly: connect,
    // troubleshooting, flash) is open on the tab; that wizard calls chooseAnotherProbeForWizard().
    void chooseAnotherProbe();
    void chooseAnotherProbeForWizard();
    // ADR-0459: the device bar's [Choose another device] of an NFC STICKER tab: through the
    // unsaved-changes guard (chooseAnotherConfirmationNeeded; [Discard] ->
    // discardAndChooseAnotherDevice()). Ignored while the tab is busy.
    Q_INVOKABLE void chooseAnotherDevice();
    Q_INVOKABLE void discardAndChooseAnotherDevice();
    // The D-11 toast.
    [[nodiscard]] static QString wizardOwnsDeviceText();
    [[nodiscard]] bool isBusy() const noexcept { return m_busy.has_value(); }
    // 0021: the silent shell queries of this tab (one at a time; ADR-0175).
    [[nodiscard]] device::ShellQueryQueue& shellQueries() const { return *m_queries; }
    [[nodiscard]] QVariantMap deviceInfo() const;
    // Asks `info show` again (after a flash).
    void refreshDeviceInfo();
    // The parsed `info show` of the current attach (empty while unknown; plan 0028: from the
    // session's DeviceInfoWatcher).
    [[nodiscard]] const device::DeviceInfo& deviceInfoFields() const noexcept;
    // Plan 0028 (D14, R6): the last firmware identity the tab's session adopted (`info show` or the
    // boot banner), kept after a disconnect until another identity arrives; cleared when the tab
    // switches probe (Save view name).
    [[nodiscard]] const std::optional<device::FirmwareIdentity>&
    lastFirmwareIdentity() const noexcept {
        return m_lastIdentity;
    }
    [[nodiscard]] QString busyConfirmText() const;
    // Plan 0042 step 5 (ADR-0456): the unsaved-changes question of the STICKER Configuration page
    // (form changes or an open alarm wizard; "" = nothing unsaved) and its [Discard].
    [[nodiscard]] QString unsavedChangesText() const;
    void discardUnsavedChanges() const;
    // Plan 0043 (merge 2026-12-02): a tool of this tab (`owner`: batch scan, raw NFC console) holds
    // the NFC reader `reader` ("" = its hold ends): no STICKER tab reads on it automatically
    // meanwhile (ADR-0459, plan 0043 amendment point 10). One hold per owner; the reader is held
    // while any owner holds it.
    void holdNfcReader(const QObject* owner, const QString& reader);
    [[nodiscard]] bool holdsNfcReader(const QString& reader) const;
    [[nodiscard]] bool holdsNfcReader() const noexcept { return !m_nfcHolds.empty(); }
    // Plan 0014: set by the MCP provider before configure() (never persisted): the client's
    // display name and its key (RequestContext::clientKey; only that client may close the tab,
    // ADR-0260).
    [[nodiscard]] QString openedBy() const { return m_openedBy; }
    [[nodiscard]] const std::string& openedByKey() const noexcept { return m_openedByKey; }
    void setOpenedBy(const QString& client, std::string clientKey = {});
    // ADR-0260: the user changed the device or an option of an AI tab: openedBy is cleared (no
    // badge, the AI can no longer close it). No-op for a user's tab.
    void handOverToUser();
    [[nodiscard]] bool aiCommandActive() const noexcept { return m_aiCommandActive; }
    void setAiCommandActive(bool active);
    // [Cancel and close] / quit: calls the busy page's cancel callback (once); with `close`, the
    // tab emits closeReady when the page clears its busy state.
    void cancelBusy(bool close);
    [[nodiscard]] bool closePending() const noexcept { return m_closePending; }
    // Closes the session (tab close, quit).
    void shutdown();
    void retranslate();

signals:
    void stateChanged();
    void transportChanged();
    void jlinkAvailableChanged(); // plan 0078
    void titleChanged();
    void currentPageChanged();
    void busyChanged();
    // session() changed (new, replaced, released, shutdown): pages reconnect their handlers and
    // drop their pointers to the old session, which is deleted after this signal.
    void sessionChanged();
    void configurationChanged(); // profile, target or probe changed
    void closeReady();           // the busy page finished after cancelBusy(true)
    void tabActivationRequested(int tabIndex);
    // 0021: deviceInfo changed; deviceInfoQueried when `info show` of the current attach answered
    // (not when it was refused or aborted, review P7).
    void deviceInfoChanged();
    void deviceInfoQueried();
    // 0021: the console (re-)attached (Connected).
    void consoleAttached();
    // Plan 0014: openedBy or aiCommandActive changed.
    void aiStateChanged();
    // Plan 0044: the remote session replaced the log with the host's history (the console views
    // reload their rows).
    void consoleReplaced();
    // ADR-0459: [Choose another device] with unsaved STICKER configuration changes (Discard /
    // Stay).
    void chooseAnotherConfirmationNeeded(const QString& text);

private:
    struct BusyState {
        QString pageId;
        QString text;
        QString confirmText;
        std::function<void()> cancel;
        bool cancelled = false;
    };

    [[nodiscard]] Status openSession(bool connectTarget = true);
    [[nodiscard]] Status openBleSession();
    [[nodiscard]] Status openRemoteSession(); // plan 0044
    void createBlePicker();
    void createNfc(); // plan 0042
    // ADR-0081: a new tab opens in the last transport (plan 0042: also NFC).
    void restoreLastTransport();
    // The view models of the tab's (non-global) pages, in the registry's order.
    void createPageViewModels();
    void onStickerIdentified(const sticker::proto::BasicInfo& basic);
    // The current page is one the tab can use (after a transport change).
    void ensureAvailablePage();
    [[nodiscard]] QString firstUsablePage() const;
    void createWizard(); // plan 0052
    // Connects the signals of a new session (either transport) and publishes it.
    void adoptSession(device::ConsoleSession& session);
    [[nodiscard]] Status promoteSession();
    // The session stopped with an error (fatal); see sessionFailed() in the .cpp (S18).
    [[nodiscard]] bool sessionFailed() const;
    void releaseSession();
    void tryReleaseWizardSession();
    void onConnectionChanged(const device::ConnectionEvent& event);
    // A marker in both channels: the translated text for the GUI and console files, the English
    // one for MCP (ConsoleLine::textEn, ADR-0374).
    void addMarker(const LocalizedText& text);
    // localizedText() in this class's tr() context.
    [[nodiscard]] static LocalizedText markerText(const char* source,
                                                  std::initializer_list<TextArg> args = {});
    void updateState();
    void resetInfoWatcher();
    void onWizardOpenChanged(); // plan 0052
    void onWizardClosed();      // plan 0056: page restore and session release (ADR-0300)

    TabContext m_context;
    ProbePickerViewModel* m_picker = nullptr;         // child
    BlePickerViewModel* m_blePicker = nullptr;        // child
    NfcPickerViewModel* m_nfcPicker = nullptr;        // child (plan 0042)
    StickerTabViewModel* m_sticker = nullptr;         // child (plan 0042)
    ConnectionViewModel* m_connection = nullptr;      // child
    QObjectList m_pageViewModels;                     // children
    QStringList m_pageIds;                            // parallel to m_pageViewModels
    const device::DeviceProfile* m_profile = nullptr; // compiled-in, static lifetime
    QString m_targetId;
    std::optional<std::uint32_t> m_serial;
    QString m_product;
    QString m_transport;
    QString m_bleId;   // the canonical BleDeviceId of a Bluetooth tab
    QString m_bleName; // its advertised name ("" when unknown)
    bool m_pairing = false;
    bool m_choosing = true;
    // Plan 0078 (R1, D17): chose the J-Link view itself (chooseJLinkDevice) - kept while J-Link use
    // is off until the user chooses another device.
    bool m_jlinkKept = false;
    QString m_currentPage;
    // Plan 0043 (merge 2026-12-02): the readers held by the tab's tools; `owner` is only compared
    // (identity, never dereferenced). At most one entry per tool (two tools).
    struct NfcHold {
        const QObject* owner = nullptr;
        QString reader;
    };
    std::vector<NfcHold> m_nfcHolds;
    std::shared_ptr<device::ConsoleLog> m_consoleLog;
    std::unique_ptr<device::DeviceSession> m_session;
    std::unique_ptr<device::BleSession> m_bleSession; // plan 0012; never together with m_session
    std::unique_ptr<remote::RemoteConsoleSession> m_remoteSession; // plan 0044; alone too
    QString m_remoteCode; // plan 0044: the session code ("482913")
    QUrl m_remoteRelay;
    RemoteShareViewModel* m_remoteShare = nullptr; // child (plan 0044)
    RemoteJoinViewModel* m_remoteJoin = nullptr;   // child (plan 0044)
    WizardViewModel* m_wizard = nullptr;           // child (plan 0052)
    QString m_pageBeforeWizard;                    // plan 0052: shown again when it closes
    // Closed sessions, deleted on the next event-loop turn (a session is never deleted inside one
    // of its own signals).
    std::vector<std::unique_ptr<device::ConsoleSession>> m_retiredSessions;
    std::optional<BusyState> m_busy;
    bool m_closePending = false;
    bool m_wizardSession = false;        // ADR-0300: m_session was opened for wizards
    bool m_releaseWizardSession = false; // ADR-0300: close it when idle
    bool m_wizardChainPending = false;   // ADR-0300 / plan 0056 D-8: a chained open is queued
    bool m_shuttingDown = false;         // shutdown() runs: no release (the session closes)
    QMetaObject::Connection m_releaseWatch;
    State m_state = ChoosingDevice;
    bool m_hasError = false;
    device::ShellQueryQueue* m_queries = nullptr; // child
    // Plan 0028 (D7): `info show` of the current session (one per session; nullptr without).
    std::unique_ptr<device::DeviceInfoWatcher> m_infoWatcher;
    std::optional<device::FirmwareIdentity> m_lastIdentity;
    QString m_openedBy;             // plan 0014
    std::string m_openedByKey;      // plan 0014 (ADR-0260)
    bool m_aiCommandActive = false; // plan 0014
};

} // namespace hwio::gui
