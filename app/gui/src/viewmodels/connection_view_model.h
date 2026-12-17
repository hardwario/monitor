#pragma once

// ConnectionViewModel - the device bar of a tab (plan/features/0004-m3-gui-shell.md, B4;
// ADR-0052, ADR-0053).
//
// Shows the probe, the target (changeable while no session exists), the connection state as text
// (every ConnectionEvent of the tab's session, plus the tab's busy text) and the primary button
// (Connect / Cancel / Disconnect). The ⋯ Advanced popover edits speed, RTT latency,
// auto-reconnect, reset on open and "Save console to log file"; the values apply on the next
// connect. Defaults come from the settings (jlink/speedKhz, rtt/latencyMs, rtt/autoReconnect,
// rtt/resetOnOpen; 0 = the profile's value) and are remembered per probe serial number
// (probes/<sn>/..., the 32 most recently changed probes, probes/recent).
//
// J-Link speed (ADR-0111): "Automatic speed" (autoSpeed, on by default, ADR-0090) or the fixed
// value speedKhz (kept while automatic; 4000 kHz when none was stored). The speed keys store 0 for
// automatic; 0, a missing key or a value outside minSpeedKhz..maxSpeedKhz means automatic (for
// jlink/speedKhz: the profile's default, automatic for every profile since ADR-0090).
//
// Plan 0012 (ADR-0227, ADR-0229): in a Bluetooth tab the bar shows the device name and RSSI, the
// MTU when connected and "Waiting for pairing" while the system asks for the passkey; the options
// are auto-reconnect (default off, ble/autoReconnect) and the log file, remembered per device
// (ble/<sanitised id>/..., the 32 most recently changed devices, ble/recent). The ErrorPanel of
// ble.not_paired / ble.pairing_failed offers [Pair] (Linux, Windows) or [Connect] (macOS); the one
// of ble.connect_failed / ble.no_pairing_agent a help note (plan 0073 B1, ADR-0484).
//
// Plan 0061 (ADR-0429): in a remote support tab the button is "Leave session" while the session
// runs (connecting, waiting, joined, idle) and "Join again" after it ended or support left; it is
// disabled while a remote operation that support started is running (also for Ctrl+Shift+D).
//
// The connection itself is run by the owning DeviceTabViewModel; this object forwards the actions
// and presents its state.
//
// Ownership: child of its DeviceTabViewModel (Qt parent). GUI thread only.

#include "hwio/core/localized_text.h"
#include "hwio/device/session_events.h"
#include "viewmodels/error_info.h"

#include <QObject>
#include <QString>
#include <QVariant>
#include <QVariantList>
#include <QtQmlIntegration>

#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>

namespace hwio::device {
struct TargetProfile;
} // namespace hwio::device

namespace hwio::gui {

class DeviceTabViewModel;
class SettingsStore;

// The J-Link options of one connect (SessionOptions subset).
struct ConnectionOptions {
    static constexpr int defaultFixedSpeedKhz = 4000;

    bool autoSpeed = true;               // ADR-0111
    int speedKhz = defaultFixedSpeedKhz; // the fixed speed, used when !autoSpeed
    int latencyMs = 0;
    bool autoReconnect = true;
    bool resetOnOpen = false;
    bool logToFile = true;

    // SessionOptions::speedKhz: nullopt = automatic.
    [[nodiscard]] std::optional<int> sessionSpeedKhz() const {
        return autoSpeed ? std::nullopt : std::optional<int>(speedKhz);
    }
    // ADR-0110: the warning for a fixed speed below 125 kHz (translated); empty otherwise.
    [[nodiscard]] QString speedWarning() const;
    // ADR-0111: a stored speed (jlink/speedKhz, probes/<sn>/speedKhz): a value in
    // minSpeedKhz..maxSpeedKhz is fixed; 0, a missing key or any other value means automatic.
    [[nodiscard]] static std::optional<int> storedSpeed(const QVariant& value);
    // Applies a stored speed: automatic keeps the last fixed value (speedKhz).
    void applyStoredSpeed(std::optional<int> speed);
    // The value to store for the speed: 0 = automatic.
    [[nodiscard]] int speedToStore() const { return autoSpeed ? 0 : speedKhz; }
};

class ConnectionViewModel : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Owned by DeviceTabViewModel")

    Q_PROPERTY(QString probeLabel READ probeLabel NOTIFY probeChanged)
    Q_PROPERTY(QString serial READ serial NOTIFY probeChanged)
    // ADR-0233 (plan 0033): the console target of the tab (CHESTER: app), not changeable.
    Q_PROPERTY(QString targetId READ targetId NOTIFY targetChanged)
    Q_PROPERTY(QString targetTitle READ targetTitle NOTIFY targetChanged)
    // "idle", "connecting", "connected", "reconnecting", "error", "busy"
    Q_PROPERTY(QString stateKind READ stateKind NOTIFY stateChanged)
    Q_PROPERTY(QString stateText READ stateText NOTIFY stateChanged)
    // "connect", "cancel", "disconnect" (the device bar's primary button); a remote support tab
    // (ADR-0429): "leave" (Leave session) or "join" (Join again), from the join state.
    Q_PROPERTY(QString action READ action NOTIFY stateChanged)
    Q_PROPERTY(bool actionEnabled READ actionEnabled NOTIFY stateChanged)
    // ADR-0429: why the button is disabled ("" = not blocked): a remote operation that support
    // started is running. The device bar shows it as the button's tooltip.
    Q_PROPERTY(QString actionBlockedReason READ actionBlockedReason NOTIFY stateChanged)
    Q_PROPERTY(double targetVolts READ targetVolts NOTIFY stateChanged)   // NaN = unknown
    Q_PROPERTY(hwio::gui::ErrorInfo error READ error NOTIFY errorChanged) // invalid when none
    Q_PROPERTY(hwio::gui::ErrorInfo warning READ warning NOTIFY warningChanged)
    Q_PROPERTY(bool canChooseAnotherProbe READ canChooseAnotherProbe NOTIFY errorChanged)
    // Plan 0033 (ADR-0233, D8): the J-Link is on another MCU's connector (target.other_connector):
    // PageHost shows a warning banner with [Update LTE firmware…] and [Retry] instead of the
    // ErrorPanel; the session does not reconnect by itself.
    Q_PROPERTY(bool otherConnector READ otherConnector NOTIFY errorChanged)
    Q_PROPERTY(QString otherConnectorText READ otherConnectorText NOTIFY errorChanged)
    // Plan 0036 (ADR-0132, ADR-0246): the session reported probe.firmware_outdated with status
    // Outdated: PageHost shows the banner with [Disconnect and update…] [Not now] instead of the
    // plain warning; the button is disabled with firmwareBlockedReason as its tooltip.
    Q_PROPERTY(bool firmwareOutdated READ firmwareOutdated NOTIFY firmwareChanged)
    Q_PROPERTY(QString firmwareOutdatedText READ firmwareOutdatedText NOTIFY firmwareChanged)
    Q_PROPERTY(QString firmwareBlockedReason READ firmwareBlockedReason NOTIFY firmwareChanged)
    // ---- plan 0012: Bluetooth ----
    Q_PROPERTY(bool isBle READ isBle NOTIFY probeChanged)
    Q_PROPERTY(QString deviceName READ deviceName NOTIFY probeChanged) // name or id
    Q_PROPERTY(QString deviceId READ deviceId NOTIFY probeChanged)
    Q_PROPERTY(int rssi READ rssi NOTIFY stateChanged) // dBm, 0 = unknown
    Q_PROPERTY(int mtu READ mtu NOTIFY stateChanged)   // 0 until connected
    // The system asks for the passkey now (BleSession::pairingPrompt).
    Q_PROPERTY(bool pairingPending READ pairingPending NOTIFY stateChanged)
    // App-initiated pairing runs (DeviceTabViewModel::pairDevice).
    Q_PROPERTY(bool pairing READ pairing NOTIFY stateChanged)
    // The profile's passkey hint ("The passkey is 123456 unless ...", translated).
    Q_PROPERTY(QString passkeyHint READ passkeyHint NOTIFY probeChanged)
    // The error is a pairing problem: the ErrorPanel shows pairingHelp and the pairing actions.
    Q_PROPERTY(bool pairingError READ pairingError NOTIFY errorChanged)
    Q_PROPERTY(QString pairingHelp READ pairingHelp NOTIFY errorChanged)
    // Plan 0073 B1 (ADR-0484): the help note of ble.connect_failed / ble.no_pairing_agent ("" for
    // other errors; never set together with pairingHelp).
    Q_PROPERTY(QString connectHelp READ connectHelp NOTIFY errorChanged)
    // [Pair] is offered (Linux, Windows); macOS pairs when connecting (ADR-0084).
    Q_PROPERTY(bool canPair READ canPair CONSTANT)
    // [Open Bluetooth settings] (Windows, ms-settings:bluetooth).
    Q_PROPERTY(bool canOpenBluetoothSettings READ canOpenBluetoothSettings CONSTANT)
    // [Open Privacy settings] for ble.permission_denied (macOS).
    Q_PROPERTY(bool canOpenPrivacySettings READ canOpenPrivacySettings CONSTANT)
    // The ErrorPanel's actions besides the primary one (ADR-0227): [Pair] replaces it for a pairing
    // error where supported; the secondary one is "Choose another probe / device", "Open Bluetooth
    // settings" or "Open Privacy settings" ("" = none).
    // Plan 0069 F1b (ADR-0471): the app's own passkey dialog (Linux). passkeyRequested() opens
    // it, passkeyClosed() closes it; passkeyPrompt is its text, passkeyError the validation
    // message of the last submitPasskey() ("" = none).
    Q_PROPERTY(bool passkeyOpen READ passkeyOpen NOTIFY passkeyChanged)
    Q_PROPERTY(QString passkeyPrompt READ passkeyPrompt NOTIFY passkeyChanged)
    Q_PROPERTY(QString passkeyError READ passkeyError NOTIFY passkeyChanged)
    Q_PROPERTY(QString customActionText READ customActionText NOTIFY errorChanged)
    Q_PROPERTY(QString secondaryActionText READ secondaryActionText NOTIFY errorChanged)

    Q_PROPERTY(bool autoSpeed READ autoSpeed WRITE setAutoSpeed NOTIFY optionsChanged)
    Q_PROPERTY(int speedKhz READ speedKhz WRITE setSpeedKhz NOTIFY optionsChanged)
    // ADR-0110: the warning for a fixed speed below 125 kHz (translated); empty otherwise.
    Q_PROPERTY(QString speedWarning READ speedWarning NOTIFY optionsChanged)
    Q_PROPERTY(int latencyMs READ latencyMs WRITE setLatencyMs NOTIFY optionsChanged)
    Q_PROPERTY(bool autoReconnect READ autoReconnect WRITE setAutoReconnect NOTIFY optionsChanged)
    Q_PROPERTY(bool resetOnOpen READ resetOnOpen WRITE setResetOnOpen NOTIFY optionsChanged)
    Q_PROPERTY(bool logToFile READ logToFile WRITE setLogToFile NOTIFY optionsChanged)
    Q_PROPERTY(int minSpeedKhz READ minSpeedKhz CONSTANT)
    Q_PROPERTY(int maxSpeedKhz READ maxSpeedKhz CONSTANT)
    Q_PROPERTY(int minLatencyMs READ minLatencyMs CONSTANT)
    Q_PROPERTY(int maxLatencyMs READ maxLatencyMs CONSTANT)

public:
    static constexpr std::size_t maxRememberedProbes = 32;

    ConnectionViewModel(DeviceTabViewModel* tab, SettingsStore* settings);

    [[nodiscard]] QString probeLabel() const;
    [[nodiscard]] QString serial() const;
    [[nodiscard]] QString targetId() const;
    [[nodiscard]] QString targetTitle() const;
    [[nodiscard]] QString stateKind() const;
    [[nodiscard]] QString stateText() const;
    [[nodiscard]] QString action() const;
    [[nodiscard]] bool actionEnabled() const;
    [[nodiscard]] QString actionBlockedReason() const;
    [[nodiscard]] double targetVolts() const;
    [[nodiscard]] ErrorInfo error() const { return m_errorInfo; }
    [[nodiscard]] ErrorInfo warning() const { return m_warning; }
    [[nodiscard]] bool canChooseAnotherProbe() const;
    [[nodiscard]] bool isBle() const;
    [[nodiscard]] QString deviceName() const;
    [[nodiscard]] QString deviceId() const { return m_bleId; }
    [[nodiscard]] int rssi() const;
    [[nodiscard]] int mtu() const;
    [[nodiscard]] bool pairingPending() const noexcept { return m_pairingPending; }
    [[nodiscard]] bool pairing() const noexcept { return m_pairing; }
    [[nodiscard]] QString passkeyHint() const;
    [[nodiscard]] bool pairingError() const;
    [[nodiscard]] QString pairingHelp() const;
    [[nodiscard]] QString connectHelp() const;
    [[nodiscard]] static bool canPair();
    [[nodiscard]] static bool canOpenBluetoothSettings();
    [[nodiscard]] static bool canOpenPrivacySettings();
    [[nodiscard]] QString customActionText() const;
    [[nodiscard]] QString secondaryActionText() const;
    [[nodiscard]] bool passkeyOpen() const noexcept { return m_passkey.has_value(); }
    [[nodiscard]] QString passkeyPrompt() const;
    [[nodiscard]] QString passkeyError() const { return m_passkeyError; }

    [[nodiscard]] bool autoSpeed() const noexcept { return m_options.autoSpeed; }
    void setAutoSpeed(bool value);
    [[nodiscard]] int speedKhz() const noexcept { return m_options.speedKhz; }
    void setSpeedKhz(int value);
    [[nodiscard]] QString speedWarning() const;
    [[nodiscard]] int latencyMs() const noexcept { return m_options.latencyMs; }
    void setLatencyMs(int value);
    [[nodiscard]] bool autoReconnect() const noexcept { return m_options.autoReconnect; }
    void setAutoReconnect(bool value);
    [[nodiscard]] bool resetOnOpen() const noexcept { return m_options.resetOnOpen; }
    void setResetOnOpen(bool value);
    [[nodiscard]] bool logToFile() const noexcept { return m_options.logToFile; }
    void setLogToFile(bool value);
    [[nodiscard]] static int minSpeedKhz();
    [[nodiscard]] static int maxSpeedKhz();
    [[nodiscard]] static int minLatencyMs();
    [[nodiscard]] static int maxLatencyMs();

    Q_INVOKABLE void connectDevice();
    Q_INVOKABLE void disconnectDevice(); // also Cancel while connecting
    Q_INVOKABLE void reconnect();
    Q_INVOKABLE void toggleConnection(); // Ctrl+Shift+D
    Q_INVOKABLE void triggerAction();    // the primary button
    // The ErrorPanel's primary action (ErrorAction): Reconnect, Retry -> reconnect; Dismiss,
    // ChooseFile -> dismissError. OpenSettings is handled by the shell (AppViewModel).
    Q_INVOKABLE void triggerErrorAction(int action);
    Q_INVOKABLE void dismissError();
    [[nodiscard]] bool otherConnector() const;
    [[nodiscard]] QString otherConnectorText() const;
    // [Update LTE firmware…] of the banner: the LTE update wizard on this tab.
    Q_INVOKABLE void updateLteFirmware();
    Q_INVOKABLE void dismissWarning();
    // Plan 0036: the J-Link firmware banner.
    // Only for the session that reported it and the tab's current probe (review M1).
    [[nodiscard]] bool firmwareOutdated() const;
    [[nodiscard]] QString firmwareOutdatedText() const;
    [[nodiscard]] QString firmwareBlockedReason() const;
    // [Disconnect and update…]: ProbeFirmwareViewModel::requestFromTab (ignored while blocked).
    Q_INVOKABLE void updateProbeFirmware();
    // [Not now]: hides the banner for this probe until the application ends.
    Q_INVOKABLE void notNowProbeFirmware();
    Q_INVOKABLE void chooseAnotherProbe();
    // Plan 0012 (ADR-0227): the pairing actions of the ErrorPanel.
    Q_INVOKABLE void pairDevice();
    Q_INVOKABLE void openBluetoothSettings();
    Q_INVOKABLE void openPrivacySettings();
    Q_INVOKABLE void triggerCustomAction();
    Q_INVOKABLE void triggerSecondaryAction();
    // Plan 0069 F1b: the dialog's [Pair] (a passkey of 1 to 6 digits, 0..999999; otherwise
    // passkeyError is set and the dialog stays open) and [Cancel] (the pairing fails with
    // "Pairing was cancelled."). The passkey is passed on once, never stored or logged.
    Q_INVOKABLE void submitPasskey(const QString& passkey);
    Q_INVOKABLE void cancelPasskey();

    // ---- driven by the DeviceTabViewModel ----
    [[nodiscard]] const ConnectionOptions& options() const noexcept { return m_options; }
    // Loads the options of the probe (remembered or the defaults of `target`).
    void loadOptions(std::optional<std::uint32_t> serial, const device::TargetProfile& target);
    // Marks the probe as recently used (LRU) when its options are remembered.
    void touchRememberedProbe();
    // Plan 0012: the options of a Bluetooth device (remembered or the defaults).
    void loadBleOptions(const QString& deviceId, const QString& name);
    void touchRememberedBleDevice();
    // Plan 0014 (clarified 2026-11-04, ADR-0260): options for this tab's sessions only, never
    // remembered (probes/<sn>/..., ble/<id>/...): the speed (a fixed kHz value; J-Link only) and
    // auto-reconnect of an MCP `connect`. nullopt keeps the current value. A later change by the
    // user is remembered on its own (the overrides stay unremembered).
    void setSessionOverrides(std::optional<int> speedKhz, std::optional<bool> autoReconnect);
    void setPairingPending(bool pending);
    // Plan 0069 F1b: opens the passkey dialog for `request`; `answer` gets the passkey or nullopt
    // (Cancel) exactly once - also nullopt when another request replaces it.
    using PasskeyAnswer = std::function<void(std::optional<std::uint32_t> passkey)>;
    void requestPasskey(std::uint64_t request, PasskeyAnswer answer);
    // The request ended without an answer (nullopt: whichever is open): closes the dialog without
    // calling its answer.
    void closePasskey(std::optional<std::uint64_t> request);
    void setPairing(bool pairing);
    void setProduct(const QString& product);
    // The state of the tab's session (nullopt = no session).
    void setConnection(std::optional<device::ConnectionEvent> event);
    // An error without a session (open() failed); also cleared by setConnection().
    void setOpenError(std::optional<Error> error);
    void setWarning(const Error& warning);
    // Re-evaluates the texts (busy state, probe, language, speed warning).
    void refresh();

    // The short cause for state texts and markers ("target not powered"), translated.
    [[nodiscard]] static QString shortCause(const Error& error);
    // The same with its English text (console markers, ADR-0374).
    [[nodiscard]] static LocalizedText shortCauseText(const Error& error);

signals:
    void probeChanged();
    void targetChanged();
    void stateChanged();
    void errorChanged();
    void warningChanged();
    void optionsChanged();
    void firmwareChanged(); // plan 0036
    // Plan 0069 F1b: open the passkey dialog for the device, prefilled with defaultPasskey.
    void passkeyRequested(const QString& deviceName, const QString& defaultPasskey);
    void passkeyClosed();
    void passkeyChanged();

private:
    void rememberOptions();
    void rememberBleOptions();
    // A user setter ran: hands an AI tab over to the user (ADR-0260).
    void userChangedOptions();
    void setError(std::optional<Error> error);

    DeviceTabViewModel* m_tab; // the parent
    SettingsStore* m_settings; // non-owning, owned by AppViewModel (outlives the tabs)
    ConnectionOptions m_options;
    // ADR-0260: while session overrides (MCP `connect`) apply, the options that may be remembered
    // for the probe: the loaded ones plus the user's own changes.
    std::optional<ConnectionOptions> m_rememberable;
    std::optional<std::uint32_t> m_serial;
    bool m_remembered = false; // the probe (or Bluetooth device) has stored options
    QString m_bleId;           // plan 0012: the device of a Bluetooth tab ("" = J-Link)
    QString m_bleName;
    bool m_pairingPending = false;
    bool m_pairing = false;
    struct PendingPasskey {
        std::uint64_t request = 0;
        PasskeyAnswer answer;
    };
    std::optional<PendingPasskey> m_passkey; // the open dialog
    QString m_passkeyError;
    QString m_product;
    std::optional<device::ConnectionEvent> m_connection;
    std::optional<Error> m_error;
    ErrorInfo m_errorInfo;
    ErrorInfo m_warning;
    // Plan 0036: the Outdated notice of the session's probe.firmware_outdated warning.
    struct FirmwareOutdated {
        Error error;
        device::ProbeFirmwareNotice notice;
        std::uint32_t serial = 0;
    };
    std::optional<FirmwareOutdated> m_firmwareOutdated;
};

} // namespace hwio::gui
