#include "viewmodels/connection_view_model.h"

#include "gui_log.h"
#include "hwio/core/error.h"
#include "hwio/core/json.h"
#include "hwio/core/localized_text.h"
#include "hwio/core/result.h"
#include "hwio/device/ble_lock.h"
#include "hwio/device/ble_session.h"
#include "hwio/device/device_session.h"
#include "hwio/device/profile.h"
#include "hwio/device/session_events.h"
#include "hwio/hw/ble/types.h"
#include "hwio/hw/jlink/types.h"
#include "settings_store.h"
#include "viewmodels/device_tab_view_model.h"
#include "viewmodels/error_info.h"
#include "viewmodels/probe_firmware_view_model.h"
#include "viewmodels/probe_picker_view_model.h"
#include "viewmodels/remote_join_view_model.h"

#include <QChar>
#include <QLocale>
#include <QLoggingCategory>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QStringLiteral>
#include <QUrl>
#include <QVariant>
#include <QVariantList>
#include <QVariantMap>
#include <QtContainerFwd>
#include <QtCore/qnamespace.h>
#include <QtCore/qsystemdetection.h>
#include <QtCore/qtmetamacros.h>
#include <QtTranslation>
#include <QtTypes>

#include <cmath>
#include <cstdint>
#include <functional>
#include <limits>
#include <optional>
#include <string>
#include <utility>

namespace hwio::gui {

namespace {

const QString recentKey = QStringLiteral("probes/recent");
const QString bleRecentKey = QStringLiteral("ble/recent");

QString probeKey(std::uint32_t serial, const char* name) {
    return QStringLiteral("probes/%1/%2").arg(serial).arg(QString::fromLatin1(name));
}

QStringList recentProbes(const SettingsStore* settings, const QString& key = recentKey) {
    if (settings == nullptr) {
        return {};
    }
    return settings->value(key).toString().split(QLatin1Char(','), Qt::SkipEmptyParts);
}

// Plan 0012: ble/<sanitised id>/<name> (the id in file-name form, as the BleLock).
QString bleKey(const QString& id, const char* name) {
    return QStringLiteral("ble/%1/%2")
        .arg(toQString(device::sanitisedBleId(toStdString(id))), QString::fromLatin1(name));
}

void logFailure(const char* what, const Status& status) {
    if (!status) {
        qCWarning(lcGui) << "Could not store" << what << toQString(status.error().message)
                         << toQString(status.error().detail);
    }
}

} // namespace

QString ConnectionOptions::speedWarning() const {
    const std::optional<std::string> warning = device::slowSpeedWarning(sessionSpeedKhz());
    return warning ? toQString(*warning) : QString();
}

std::optional<int> ConnectionOptions::storedSpeed(const QVariant& value) {
    bool ok = false;
    const int speed = value.toInt(&ok);
    if (!ok || speed < device::minSpeedKhz || speed > device::maxSpeedKhz) {
        return std::nullopt;
    }
    return speed;
}

void ConnectionOptions::applyStoredSpeed(std::optional<int> speed) {
    autoSpeed = !speed.has_value();
    if (speed) {
        speedKhz = *speed;
    }
}

ConnectionViewModel::ConnectionViewModel(DeviceTabViewModel* tab, SettingsStore* settings)
    : QObject(tab), m_tab(tab), m_settings(settings) {
    // Plan 0036: the banner's blocked reason follows the tab's busy state and the update.
    connect(m_tab, &DeviceTabViewModel::busyChanged, this, &ConnectionViewModel::firmwareChanged);
    // Review M1: the banner belongs to the session that reported it; another probe never shows it.
    connect(m_tab, &DeviceTabViewModel::sessionChanged, this, [this] {
        if (m_firmwareOutdated) {
            m_firmwareOutdated.reset();
            firmwareChanged(); // signal
        }
    });
    connect(m_tab, &DeviceTabViewModel::configurationChanged, this,
            &ConnectionViewModel::firmwareChanged);
    if (ProbeFirmwareViewModel* update = m_tab->probeFirmware(); update != nullptr) {
        connect(update, &ProbeFirmwareViewModel::changed, this,
                &ConnectionViewModel::firmwareChanged);
    }
}

QString ConnectionViewModel::probeLabel() const {
    if (isBle()) {
        // Plan 0012: "CHESTER-ABC123 · −58 dBm".
        const int dbm = rssi();
        return dbm == 0 ? deviceName()
                        : tr("%1 · %2 dBm").arg(deviceName(), QLocale().toString(dbm));
    }
    if (!m_serial) {
        return {};
    }
    const QString product = m_product.isEmpty() ? QStringLiteral("J-Link") : m_product;
    return QStringLiteral("%1 · %2").arg(product).arg(*m_serial);
}

bool ConnectionViewModel::isBle() const { return !m_bleId.isEmpty(); }

QString ConnectionViewModel::deviceName() const {
    return m_bleName.isEmpty() ? m_bleId : m_bleName;
}

int ConnectionViewModel::rssi() const {
    const device::BleSession* session = m_tab->bleSession();
    const std::optional<int> value = session != nullptr ? session->rssi() : std::nullopt;
    return value.value_or(0);
}

int ConnectionViewModel::mtu() const {
    const device::BleSession* session = m_tab->bleSession();
    return session != nullptr ? session->mtu() : 0;
}

QString ConnectionViewModel::passkeyHint() const {
    return isBle() ? device::passkeyHint(m_tab->profile()) : QString();
}

bool ConnectionViewModel::pairingError() const {
    return isBle() && m_error &&
           (m_error->code == ErrorCode::BleNotPaired ||
            m_error->code == ErrorCode::BlePairingFailed);
}

QString ConnectionViewModel::pairingHelp() const {
    if (!pairingError()) {
        return {};
    }
    // ADR-0227.
    const QString how = canPair()
                            ? tr("Click Pair and enter the passkey in the system dialog.")
                            : tr("Click Connect and enter the passkey when macOS asks for it.");
    return QStringLiteral("%1 %2 %3")
        .arg(how, passkeyHint(),
             tr("Already paired but it does not work? Remove the device in the system Bluetooth "
                "settings and pair it again."));
}

bool ConnectionViewModel::canPair() {
#ifdef Q_OS_MACOS
    return false; // ADR-0084: macOS pairs when connecting
#else
    return true;
#endif
}

bool ConnectionViewModel::canOpenBluetoothSettings() {
#ifdef Q_OS_WIN
    return true;
#else
    return false;
#endif
}

bool ConnectionViewModel::canOpenPrivacySettings() {
#ifdef Q_OS_MACOS
    return true;
#else
    return false;
#endif
}

void ConnectionViewModel::pairDevice() { m_tab->pairDevice(); }

// ---- plan 0069 F1b: the passkey dialog (ADR-0471) ----

QString ConnectionViewModel::passkeyPrompt() const {
    if (!m_passkey) {
        return {};
    }
    //: %1 the device's name, %2 the product (CHESTER), %3 its Bluetooth address.
    return tr("Enter the passkey of %1 (%2 %3).")
        .arg(deviceName(), toQString(m_tab->profile().displayName), m_bleId);
}

void ConnectionViewModel::requestPasskey(std::uint64_t request, PasskeyAnswer answer) {
    if (auto previous = std::exchange(m_passkey, std::nullopt); previous && previous->answer) {
        previous->answer(std::nullopt); // replaced by a newer request
    }
    m_passkey = PendingPasskey{.request = request, .answer = std::move(answer)};
    m_passkeyError.clear();
    qCInfo(lcGui) << "Passkey requested for" << m_bleId;
    const device::DeviceProfile& profile = m_tab->profile();
    emit passkeyChanged();
    emit stateChanged();
    emit passkeyRequested(deviceName(),
                          profile.ble ? toQString(profile.ble->defaultPasskey) : QString());
}

void ConnectionViewModel::closePasskey(std::optional<std::uint64_t> request) {
    if (!m_passkey || (request && m_passkey->request != *request)) {
        return;
    }
    m_passkey.reset();
    m_passkeyError.clear();
    emit passkeyChanged();
    emit stateChanged();
    emit passkeyClosed();
}

void ConnectionViewModel::submitPasskey(const QString& passkey) {
    if (!m_passkey) {
        return;
    }
    const std::optional<std::uint32_t> value = ble::parsePasskey(passkey.toStdString());
    if (!value) {
        m_passkeyError = tr("The passkey is 1 to 6 digits (0–999999).");
        emit passkeyChanged();
        return;
    }
    PendingPasskey pending = std::move(*m_passkey);
    m_passkey.reset();
    m_passkeyError.clear();
    qCInfo(lcGui) << "Passkey entered (passkey=<redacted>)"; // ADR-0186
    emit passkeyChanged();
    emit stateChanged();
    emit passkeyClosed();
    if (pending.answer) {
        pending.answer(value);
    }
}

QString ConnectionViewModel::connectHelp() const {
    if (!isBle() || !m_error ||
        (m_error->code != ErrorCode::BleConnectFailed &&
         m_error->code != ErrorCode::BleNoPairingAgent)) {
        return {};
    }
    // Plan 0073 B1 (ADR-0484).
    return tr("Is the device in range and switched on? Is it connected to a phone or another "
              "computer? If it was paired with this computer before, remove it in the system "
              "Bluetooth settings and connect again.");
}

void ConnectionViewModel::cancelPasskey() {
    if (!m_passkey) {
        return;
    }
    PendingPasskey pending = std::move(*m_passkey);
    m_passkey.reset();
    m_passkeyError.clear();
    qCInfo(lcGui) << "Passkey dialog cancelled";
    emit passkeyChanged();
    emit stateChanged();
    emit passkeyClosed();
    if (pending.answer) {
        pending.answer(std::nullopt);
    }
}

QString ConnectionViewModel::customActionText() const {
    return pairingError() && canPair() ? tr("Pair") : QString();
}

QString ConnectionViewModel::secondaryActionText() const {
    if (canChooseAnotherProbe()) {
        return isBle() ? tr("Choose another device") : tr("Choose another probe");
    }
    if (pairingError() && canOpenBluetoothSettings()) {
        return tr("Open Bluetooth settings");
    }
    if (isBle() && m_error && m_error->code == ErrorCode::BlePermissionDenied &&
        canOpenPrivacySettings()) {
        return tr("Open Privacy settings");
    }
    return {};
}

void ConnectionViewModel::triggerCustomAction() {
    if (pairingError() && canPair()) {
        pairDevice();
    }
}

void ConnectionViewModel::triggerSecondaryAction() {
    if (canChooseAnotherProbe()) {
        chooseAnotherProbe();
    } else if (pairingError() && canOpenBluetoothSettings()) {
        openBluetoothSettings();
    } else if (isBle() && m_error && m_error->code == ErrorCode::BlePermissionDenied &&
               canOpenPrivacySettings()) {
        openPrivacySettings();
    }
}

void ConnectionViewModel::openBluetoothSettings() {
    m_tab->openExternalUrl(QUrl(QStringLiteral("ms-settings:bluetooth")));
}

void ConnectionViewModel::openPrivacySettings() {
    m_tab->openExternalUrl(QUrl(QStringLiteral(
        "x-apple.systempreferences:com.apple.preference.security?Privacy_Bluetooth")));
}

QString ConnectionViewModel::serial() const {
    return m_serial ? QString::number(*m_serial) : QString();
}

QString ConnectionViewModel::targetId() const { return m_tab->consoleTargetId(); }

QString ConnectionViewModel::targetTitle() const {
    return ProbePickerViewModel::targetTitle(m_tab->profileId(), targetId());
}

QString ConnectionViewModel::stateKind() const {
    if (m_tab->isBusy()) {
        return QStringLiteral("busy");
    }
    if (m_pairing || m_passkey) {
        return QStringLiteral("connecting");
    }
    if (!m_connection) {
        return m_error ? QStringLiteral("error") : QStringLiteral("idle");
    }
    switch (m_connection->state) {
    case device::ConnectionState::Connecting:
        return QStringLiteral("connecting");
    case device::ConnectionState::ProbeOpen: // a wizard's probe-only session (ADR-0069)
        return QStringLiteral("idle");
    case device::ConnectionState::Connected:
        return QStringLiteral("connected");
    case device::ConnectionState::Disconnected:
        return QStringLiteral("reconnecting");
    case device::ConnectionState::Stopped:
        // The error can be dismissed (S10).
        return m_error ? QStringLiteral("error") : QStringLiteral("idle");
    }
    return QStringLiteral("idle");
}

QString ConnectionViewModel::stateText() const {
    if (m_tab->isBusy()) {
        return m_tab->busyText();
    }
    if (m_passkey) {
        return tr("Pairing…"); // plan 0069: the app's own passkey dialog is open
    }
    if (m_pairing) {
        return tr("Pairing — confirm the passkey in the system dialog…");
    }
    if (m_pairingPending && m_connection &&
        m_connection->state == device::ConnectionState::Connecting) {
        return tr("Waiting for pairing — enter the passkey in the system dialog");
    }
    if (isBle() && m_connection && m_connection->state == device::ConnectionState::Connected) {
        const int value = mtu();
        return value > 0 ? tr("Connected · MTU %1").arg(value) : tr("Connected");
    }
    if (!m_connection) {
        return m_error ? tr("Disconnected — %1").arg(shortCause(*m_error)) : tr("Disconnected");
    }
    switch (m_connection->state) {
    case device::ConnectionState::Connecting:
        return tr("Connecting…");
    case device::ConnectionState::ProbeOpen:
        return tr("J-Link open, device not connected");
    case device::ConnectionState::Connected: {
        const double volts = targetVolts();
        return std::isnan(volts) ? tr("Connected")
                                 : tr("Connected · %1 V").arg(QLocale().toString(volts, 'f', 2));
    }
    case device::ConnectionState::Disconnected:
        return m_connection->error ? tr("Reconnecting… (%1)").arg(shortCause(*m_connection->error))
                                   : tr("Reconnecting…");
    case device::ConnectionState::Stopped:
        return m_error ? tr("Disconnected — %1").arg(shortCause(*m_error)) : tr("Disconnected");
    }
    return tr("Disconnected");
}

QString ConnectionViewModel::action() const {
    if (m_tab->isRemote()) {
        // ADR-0429: from the join state; a joined session whose customer device is disconnected
        // is still a session to leave.
        const RemoteJoinViewModel* join = m_tab->remoteJoin();
        return join != nullptr && join->state() == QStringLiteral("ended")
                   ? QStringLiteral("join")
                   : QStringLiteral("leave");
    }
    if (m_pairing) {
        return QStringLiteral("connect"); // disabled (actionEnabled) until the result
    }
    if (!m_connection || m_connection->state == device::ConnectionState::Stopped ||
        m_connection->state == device::ConnectionState::ProbeOpen) {
        return QStringLiteral("connect");
    }
    if (m_connection->state == device::ConnectionState::Connecting) {
        return QStringLiteral("cancel");
    }
    return QStringLiteral("disconnect");
}

bool ConnectionViewModel::actionEnabled() const {
    if (m_tab->isRemote()) {
        return !m_tab->isBusy() && actionBlockedReason().isEmpty(); // ADR-0429
    }
    return !m_tab->isBusy() && !m_pairing && (m_serial || isBle());
}

QString ConnectionViewModel::actionBlockedReason() const {
    const RemoteJoinViewModel* join = m_tab->remoteJoin();
    if (m_tab->isRemote() && join != nullptr && join->operationPending()) {
        return tr("Wait until the running operation ends.");
    }
    return {};
}

double ConnectionViewModel::targetVolts() const {
    // ADR-0091: the voltage of the last connection event; shown only while connected.
    if (!m_connection || m_connection->state != device::ConnectionState::Connected ||
        !m_connection->targetMillivolts) {
        return std::numeric_limits<double>::quiet_NaN();
    }
    return *m_connection->targetMillivolts / 1000.0;
}

bool ConnectionViewModel::otherConnector() const {
    return m_error && m_error->code == ErrorCode::TargetOtherConnector;
}

QString ConnectionViewModel::otherConnectorText() const {
    if (!m_error || m_error->code != ErrorCode::TargetOtherConnector) {
        return {};
    }
    // The texts of the device layer: "The J-Link is connected to the LTE MCU." + cause +
    // suggestion (plan 0033 UX A).
    const Error& error = *m_error; // otherConnector(): m_error is set
    QStringList parts{toQString(error.message), toQString(error.cause),
                      toQString(error.suggestion)};
    parts.removeAll(QString());
    return parts.join(QLatin1Char(' '));
}

void ConnectionViewModel::updateLteFirmware() {
    if (otherConnector()) {
        m_tab->openWizard(QStringLiteral("lte-update"));
    }
}

bool ConnectionViewModel::canChooseAnotherProbe() const {
    return m_error && (m_error->code == ErrorCode::ProbeNotFound ||
                       m_error->code == ErrorCode::ProbeDriverMissing ||
                       (isBle() && m_error->code == ErrorCode::BleDeviceNotFound));
}

int ConnectionViewModel::minSpeedKhz() { return device::minSpeedKhz; }
int ConnectionViewModel::maxSpeedKhz() { return device::maxSpeedKhz; }
int ConnectionViewModel::minLatencyMs() { return device::minLatencyMs; }
int ConnectionViewModel::maxLatencyMs() { return device::maxLatencyMs; }

void ConnectionViewModel::setAutoSpeed(bool value) {
    if (value == m_options.autoSpeed) {
        return;
    }
    m_options.autoSpeed = value;
    if (m_rememberable) {
        m_rememberable->autoSpeed = value;
    }
    userChangedOptions();
    rememberOptions();
    optionsChanged(); // signal
}

QString ConnectionViewModel::speedWarning() const { return m_options.speedWarning(); }

void ConnectionViewModel::setSpeedKhz(int value) {
    if (value == m_options.speedKhz || value < device::minSpeedKhz || value > device::maxSpeedKhz) {
        optionsChanged(); // signal: QML shows the stored value again
        return;
    }
    m_options.speedKhz = value;
    if (m_rememberable) {
        m_rememberable->speedKhz = value;
    }
    userChangedOptions();
    rememberOptions();
    optionsChanged(); // signal
}

void ConnectionViewModel::setLatencyMs(int value) {
    if (value == m_options.latencyMs || value < device::minLatencyMs ||
        value > device::maxLatencyMs) {
        optionsChanged(); // signal
        return;
    }
    m_options.latencyMs = value;
    if (m_rememberable) {
        m_rememberable->latencyMs = value;
    }
    userChangedOptions();
    rememberOptions();
    optionsChanged(); // signal
}

void ConnectionViewModel::setAutoReconnect(bool value) {
    if (value == m_options.autoReconnect) {
        return;
    }
    m_options.autoReconnect = value;
    if (m_rememberable) {
        m_rememberable->autoReconnect = value;
    }
    userChangedOptions();
    if (isBle()) {
        rememberBleOptions();
        optionsChanged(); // signal
        return;
    }
    rememberOptions();
    optionsChanged(); // signal
}

void ConnectionViewModel::setResetOnOpen(bool value) {
    if (value == m_options.resetOnOpen) {
        return;
    }
    m_options.resetOnOpen = value;
    if (m_rememberable) {
        m_rememberable->resetOnOpen = value;
    }
    userChangedOptions();
    rememberOptions();
    optionsChanged(); // signal
}

void ConnectionViewModel::setLogToFile(bool value) {
    if (value == m_options.logToFile) {
        return;
    }
    // Per tab only: the default is the console/logToFile setting (plan 0005); a Bluetooth device
    // remembers it (plan 0012).
    m_options.logToFile = value;
    if (m_rememberable) {
        m_rememberable->logToFile = value;
    }
    userChangedOptions();
    if (isBle()) {
        rememberBleOptions();
    }
    optionsChanged(); // signal
}

void ConnectionViewModel::connectDevice() { m_tab->connectDevice(); }

void ConnectionViewModel::disconnectDevice() { m_tab->disconnectDevice(); }

void ConnectionViewModel::reconnect() { m_tab->reconnect(); }

void ConnectionViewModel::toggleConnection() {
    if (m_tab->isRemote()) {
        // ADR-0429: also the shortcut (device.toggle) waits for a running remote operation.
        if (!actionEnabled()) {
            return;
        }
        if (action() == QStringLiteral("join")) {
            connectDevice();
        } else {
            disconnectDevice();
        }
        return;
    }
    if (action() == QStringLiteral("connect")) {
        connectDevice();
    } else {
        disconnectDevice();
    }
}

void ConnectionViewModel::triggerAction() { toggleConnection(); }

void ConnectionViewModel::triggerErrorAction(int action) {
    switch (action) {
    case error_action::Reconnect:
    case error_action::Retry:
        reconnect();
        break;
    case error_action::Dismiss:
    case error_action::ChooseFile:
        dismissError();
        break;
    default:
        break;
    }
}

void ConnectionViewModel::dismissError() {
    if (!m_error) {
        return;
    }
    m_error.reset();
    m_errorInfo = ErrorInfo();
    errorChanged(); // signal
    stateChanged(); // signal
}

void ConnectionViewModel::dismissWarning() {
    if (!m_warning.valid()) {
        return;
    }
    m_warning = ErrorInfo();
    warningChanged(); // signal
}

void ConnectionViewModel::chooseAnotherProbe() { m_tab->chooseAnotherProbe(); }

bool ConnectionViewModel::firmwareOutdated() const {
    return m_firmwareOutdated && m_tab->probeSerial() == m_firmwareOutdated->serial;
}

QString ConnectionViewModel::firmwareOutdatedText() const {
    if (!m_firmwareOutdated || !firmwareOutdated()) {
        return {};
    }
    const QString current =
        ProbePickerViewModel::firmwareDate(toQString(m_firmwareOutdated->notice.probeFirmware));
    const QString available =
        ProbePickerViewModel::firmwareDate(toQString(m_firmwareOutdated->notice.libraryFirmware));
    if (current.isEmpty() || available.isEmpty()) {
        return toQString(m_firmwareOutdated->error.message); // "The J-Link firmware is outdated."
    }
    return tr("The J-Link firmware is outdated (%1, available: %2).").arg(current, available);
}

QString ConnectionViewModel::firmwareBlockedReason() const {
    const ProbeFirmwareViewModel* update = m_tab->probeFirmware();
    if (update == nullptr || !m_firmwareOutdated || !firmwareOutdated()) {
        return {};
    }
    return update->blockedReason(m_firmwareOutdated->serial, m_tab);
}

void ConnectionViewModel::updateProbeFirmware() {
    ProbeFirmwareViewModel* update = m_tab->probeFirmware();
    if (update == nullptr || !m_firmwareOutdated || !firmwareOutdated() ||
        !firmwareBlockedReason().isEmpty()) {
        return;
    }
    // The banner is gone with the session (ADR-0246); the dialog takes over.
    m_firmwareOutdated.reset();
    firmwareChanged(); // signal
    update->requestFromTab(*m_tab);
}

void ConnectionViewModel::notNowProbeFirmware() {
    if (!m_firmwareOutdated || !firmwareOutdated()) {
        return;
    }
    if (ProbeFirmwareViewModel* update = m_tab->probeFirmware(); update != nullptr) {
        update->notNow(m_firmwareOutdated->serial);
    }
    m_firmwareOutdated.reset();
    firmwareChanged(); // signal
}

void ConnectionViewModel::loadOptions(std::optional<std::uint32_t> serial,
                                      const device::TargetProfile& target) {
    if (serial != m_serial || !m_bleId.isEmpty()) {
        m_serial = serial;
        m_bleId.clear();
        m_bleName.clear();
        probeChanged(); // signal
    }
    ConnectionOptions options;
    options.applyStoredSpeed(target.defaultSpeedKhz);
    options.latencyMs = target.defaultLatencyMs;
    if (m_settings != nullptr) {
        // ADR-0111: 0 / missing / out of range = the profile's default (automatic).
        if (const std::optional<int> speed = ConnectionOptions::storedSpeed(
                m_settings->value(QStringLiteral("jlink/speedKhz")))) {
            options.applyStoredSpeed(speed);
        }
        if (const int latency = m_settings->value(QStringLiteral("rtt/latencyMs")).toInt();
            latency != 0) {
            options.latencyMs = latency;
        }
        options.autoReconnect = m_settings->value(QStringLiteral("rtt/autoReconnect")).toBool();
        options.resetOnOpen = m_settings->value(QStringLiteral("rtt/resetOnOpen")).toBool();
        // console/logToFile is registered by the console page (0005); default on.
        const QString logKey = QStringLiteral("console/logToFile");
        options.logToFile = !m_settings->isRegistered(logKey) || m_settings->value(logKey).toBool();

        m_remembered = m_serial && recentProbes(m_settings).contains(QString::number(*m_serial));
        if (m_remembered) {
            // ADR-0111: 0 (stored for automatic), missing or out of range = automatic.
            options.applyStoredSpeed(
                ConnectionOptions::storedSpeed(m_settings->value(probeKey(*m_serial, "speedKhz"))));
            options.latencyMs = m_settings->value(probeKey(*m_serial, "latencyMs")).toInt();
            options.autoReconnect =
                m_settings->value(probeKey(*m_serial, "autoReconnect")).toBool();
            options.resetOnOpen = m_settings->value(probeKey(*m_serial, "resetOnOpen")).toBool();
            if (options.latencyMs == 0) {
                options.latencyMs = target.defaultLatencyMs;
            }
        }
    } else {
        m_remembered = false;
    }
    m_options = options;
    m_rememberable.reset();
    optionsChanged(); // signal
    targetChanged();  // signal
}

void ConnectionViewModel::userChangedOptions() {
    // ADR-0260: the user changing an option of an AI tab takes the tab over.
    if (m_tab != nullptr) {
        m_tab->handOverToUser();
    }
}

void ConnectionViewModel::rememberOptions() {
    if (!m_serial || m_settings == nullptr || m_settings->readOnly()) {
        return;
    }
    const std::uint32_t serial = *m_serial;
    // ADR-0260: the session overrides of an MCP `connect` are never remembered.
    const ConnectionOptions& stored = m_rememberable ? *m_rememberable : m_options;
    // ADR-0111: 0 = automatic.
    logFailure("speedKhz",
               m_settings->setValue(probeKey(serial, "speedKhz"), stored.speedToStore()));
    logFailure("latencyMs", m_settings->setValue(probeKey(serial, "latencyMs"), stored.latencyMs));
    logFailure("autoReconnect",
               m_settings->setValue(probeKey(serial, "autoReconnect"), stored.autoReconnect));
    logFailure("resetOnOpen",
               m_settings->setValue(probeKey(serial, "resetOnOpen"), stored.resetOnOpen));
    m_remembered = true;
    touchRememberedProbe();
}

void ConnectionViewModel::loadBleOptions(const QString& deviceId, const QString& name) {
    m_serial.reset();
    m_bleId = deviceId;
    m_bleName = name;
    m_product.clear();
    ConnectionOptions options;
    options.autoReconnect = false; // ADR-0229
    if (m_settings != nullptr) {
        options.autoReconnect = m_settings->value(QStringLiteral("ble/autoReconnect")).toBool();
        const QString logKey = QStringLiteral("console/logToFile");
        options.logToFile = !m_settings->isRegistered(logKey) || m_settings->value(logKey).toBool();
        m_remembered = recentProbes(m_settings, bleRecentKey)
                           .contains(toQString(device::sanitisedBleId(toStdString(m_bleId))));
        if (m_remembered) {
            options.autoReconnect = m_settings->value(bleKey(m_bleId, "autoReconnect")).toBool();
            options.logToFile = m_settings->value(bleKey(m_bleId, "logToFile")).toBool();
        }
    } else {
        m_remembered = false;
    }
    m_options = options;
    m_rememberable.reset();
    probeChanged();   // signal
    optionsChanged(); // signal
    targetChanged();  // signal
}

void ConnectionViewModel::setSessionOverrides(std::optional<int> speedKhz,
                                              std::optional<bool> autoReconnect) {
    if (!m_rememberable) {
        m_rememberable = m_options;
    }
    if (speedKhz && *speedKhz >= device::minSpeedKhz && *speedKhz <= device::maxSpeedKhz &&
        m_bleId.isEmpty()) {
        m_options.autoSpeed = false;
        m_options.speedKhz = *speedKhz;
    }
    if (autoReconnect) {
        m_options.autoReconnect = *autoReconnect;
    }
    optionsChanged(); // signal (nothing is stored)
}

void ConnectionViewModel::rememberBleOptions() {
    if (m_bleId.isEmpty() || m_settings == nullptr || m_settings->readOnly()) {
        return;
    }
    const ConnectionOptions& stored = m_rememberable ? *m_rememberable : m_options;
    logFailure("ble autoReconnect",
               m_settings->setValue(bleKey(m_bleId, "autoReconnect"), stored.autoReconnect));
    logFailure("ble logToFile",
               m_settings->setValue(bleKey(m_bleId, "logToFile"), stored.logToFile));
    m_remembered = true;
    touchRememberedBleDevice();
}

void ConnectionViewModel::touchRememberedBleDevice() {
    if (!m_remembered || m_bleId.isEmpty() || m_settings == nullptr || m_settings->readOnly()) {
        return;
    }
    // As the probes (ADR-0052, ADR-0092): most recently used first, at most
    // maxRememberedProbes; the group of a dropped device is removed.
    const QString id = toQString(device::sanitisedBleId(toStdString(m_bleId)));
    QStringList recent = recentProbes(m_settings, bleRecentKey);
    recent.removeAll(id);
    recent.prepend(id);
    while (recent.size() > static_cast<qsizetype>(maxRememberedProbes)) {
        logFailure("an evicted Bluetooth device",
                   m_settings->removeGroup(QStringLiteral("ble/") + recent.takeLast()));
    }
    logFailure("ble/recent", m_settings->setValue(bleRecentKey, recent.join(QLatin1Char(','))));
}

void ConnectionViewModel::setPairingPending(bool pending) {
    if (pending == m_pairingPending) {
        return;
    }
    m_pairingPending = pending;
    stateChanged(); // signal
}

void ConnectionViewModel::setPairing(bool pairing) {
    if (pairing == m_pairing) {
        return;
    }
    m_pairing = pairing;
    stateChanged(); // signal
}

void ConnectionViewModel::touchRememberedProbe() {
    if (!m_remembered || !m_serial || m_settings == nullptr || m_settings->readOnly()) {
        return;
    }
    // Most recently used first, at most maxRememberedProbes; the probes/<sn> group of a dropped
    // probe is removed (ADR-0092).
    const QString serial = QString::number(*m_serial);
    QStringList recent = recentProbes(m_settings);
    recent.removeAll(serial);
    recent.prepend(serial);
    while (recent.size() > static_cast<qsizetype>(maxRememberedProbes)) {
        logFailure("an evicted probe",
                   m_settings->removeGroup(QStringLiteral("probes/") + recent.takeLast()));
    }
    logFailure("probes/recent", m_settings->setValue(recentKey, recent.join(QLatin1Char(','))));
}

void ConnectionViewModel::setProduct(const QString& product) {
    if (product == m_product) {
        return;
    }
    m_product = product;
    probeChanged(); // signal
}

void ConnectionViewModel::setConnection(std::optional<device::ConnectionEvent> event) {
    m_connection = std::move(event);
    if (m_connection) {
        // Connected clears the error; Disconnected / Stopped show theirs.
        const bool connected = m_connection->state == device::ConnectionState::Connected;
        setError(connected ? std::nullopt : m_connection->error);
    }
    if (m_tab->session() != nullptr && m_product.isEmpty()) {
        setProduct(toQString(m_tab->session()->probe().product));
    }
    stateChanged(); // signal
}

void ConnectionViewModel::setOpenError(std::optional<Error> error) {
    if (!error && m_connection) {
        return; // the session's error stays
    }
    setError(std::move(error));
    stateChanged(); // signal
}

void ConnectionViewModel::setError(std::optional<Error> error) {
    const bool changed = error.has_value() != m_error.has_value() ||
                         (error && m_error && ErrorInfo(*error) != m_errorInfo);
    m_error = std::move(error);
    m_errorInfo = m_error ? ErrorInfo(*m_error) : ErrorInfo();
    if (changed) {
        errorChanged(); // signal
    }
}

void ConnectionViewModel::setWarning(const Error& warning) {
    // Plan 0036: Outdated probe firmware gets its own banner (the GUI can update it); Newer and
    // a tab without the update keep the plain warning.
    const device::DeviceSession* session = m_tab->session();
    ProbeFirmwareViewModel* update = m_tab->probeFirmware();
    if (warning.code == ErrorCode::ProbeFirmwareOutdated && session != nullptr &&
        update != nullptr && session->probeFirmwareNotice() &&
        session->probeFirmwareNotice()->status == jlink::FirmwareStatus::Outdated) {
        const std::uint32_t serial = session->probe().serialNumber;
        if (update->isNotNow(serial)) {
            return; // "Not now" until the application ends (ADR-0132)
        }
        m_firmwareOutdated = FirmwareOutdated{
            .error = warning, .notice = *session->probeFirmwareNotice(), .serial = serial};
        firmwareChanged(); // signal
        return;
    }
    Error shown = warning;
    if (shown.code == ErrorCode::IoWriteFailed) {
        // The session's only io.write_failed warning is its console log file, which it then stops
        // writing (the GUI always uses the default files; plan 0005 amendment, 2026-10-16). The
        // backend detail (file and reason) stays for [Details].
        setText(shown, ErrorText::Message, "hwio::gui::ConnectionViewModel",
                QT_TRANSLATE_NOOP("hwio::gui::ConnectionViewModel",
                                  "The console log file could not be written; logging to file is "
                                  "off for this session."));
    }
    m_warning = ErrorInfo(shown);
    warningChanged(); // signal
}

void ConnectionViewModel::refresh() {
    probeChanged();   // signal
    optionsChanged(); // signal: speedWarning (language)
    targetChanged();  // signal
    stateChanged();   // signal
}

LocalizedText ConnectionViewModel::shortCauseText(const Error& error) {
    constexpr const char* context = "hwio::gui::ConnectionViewModel";
    switch (error.code) {
    case ErrorCode::TargetNoPower:
        return localizedText(
            context, QT_TRANSLATE_NOOP("hwio::gui::ConnectionViewModel", "target not powered"));
    case ErrorCode::ProbeNotFound:
        return localizedText(
            context, QT_TRANSLATE_NOOP("hwio::gui::ConnectionViewModel", "J-Link not found"));
    case ErrorCode::ProbeDriverMissing:
        return localizedText(context, QT_TRANSLATE_NOOP("hwio::gui::ConnectionViewModel",
                                                        "J-Link USB driver missing"));
    case ErrorCode::ProbeInUseByOtherProcess:
        return localizedText(context, QT_TRANSLATE_NOOP("hwio::gui::ConnectionViewModel",
                                                        "J-Link used by another program"));
    case ErrorCode::ProbeOpenFailed:
        return localizedText(context, QT_TRANSLATE_NOOP("hwio::gui::ConnectionViewModel",
                                                        "J-Link could not be opened"));
    case ErrorCode::TargetConnectFailed:
        return localizedText(context, QT_TRANSLATE_NOOP("hwio::gui::ConnectionViewModel",
                                                        "target does not respond"));
    case ErrorCode::TargetRttNotFound:
    case ErrorCode::TargetRttBufferNotFound:
        return localizedText(
            context, QT_TRANSLATE_NOOP("hwio::gui::ConnectionViewModel", "no RTT console found"));
    case ErrorCode::TargetRttReadFailed:
    case ErrorCode::TargetRttWriteFailed:
    case ErrorCode::TargetRttWriteTimeout:
        return localizedText(
            context, QT_TRANSLATE_NOOP("hwio::gui::ConnectionViewModel", "connection lost"));
    case ErrorCode::BleDeviceNotFound:
        return localizedText(context,
                             QT_TRANSLATE_NOOP("hwio::gui::ConnectionViewModel", "out of range"));
    case ErrorCode::BleDisconnected:
        return localizedText(
            context, QT_TRANSLATE_NOOP("hwio::gui::ConnectionViewModel", "connection lost"));
    case ErrorCode::BleNotPaired:
    case ErrorCode::BlePairingFailed:
        return localizedText(context,
                             QT_TRANSLATE_NOOP("hwio::gui::ConnectionViewModel", "not paired"));
    case ErrorCode::BleAdapterOff:
        return localizedText(
            context, QT_TRANSLATE_NOOP("hwio::gui::ConnectionViewModel", "Bluetooth is off"));
    case ErrorCode::DependencyJLinkNotFound:
    case ErrorCode::DependencyJLinkLoadFailed:
    case ErrorCode::DependencyJLinkTooOld:
        return localizedText(context, QT_TRANSLATE_NOOP("hwio::gui::ConnectionViewModel",
                                                        "J-Link Software missing"));
    default:
        return textOf(error, ErrorText::Message);
    }
}

QString ConnectionViewModel::shortCause(const Error& error) {
    return shortCauseText(error).translated;
}

} // namespace hwio::gui
