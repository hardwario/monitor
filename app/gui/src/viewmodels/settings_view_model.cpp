#include "viewmodels/settings_view_model.h"

#include "gui_log.h"
#include "hwio/core/error.h"
#include "hwio/core/json.h"
#include "hwio/core/result.h"
#include "hwio/core/version.h"
#include "hwio/device/device_session.h"
#include "hwio/device/profile.h"
#include "hwio/remote/session_code.h"
#include "install_paths.h"
#include "pages/firmware_services.h"
#include "settings_store.h"
#include "viewmodels/app_view_model.h"
#include "viewmodels/connection_view_model.h"
#include "viewmodels/dependency_status.h"
#include "viewmodels/jlink_use_controller.h"
#include "viewmodels/licenses_model.h"
#include "viewmodels/page_registry.h"
#include "viewmodels/ui_mode.h"
#include "viewmodels/ui_mode_controller.h"
#include "workers/firmware_loader.h"

#include <QLatin1Char>
#include <QLoggingCategory>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QStringLiteral>
#include <QStringView>
#include <QSysInfo>
#include <QUrl>
#include <QVariant>
#include <QVariantList>
#include <QVariantMap>
#include <QtContainerFwd>
#include <QtTypes>

#include <filesystem>
#include <optional>

namespace hwio::gui {

namespace {

const QString speedKey = QStringLiteral("jlink/speedKhz");
const QString latencyKey = QStringLiteral("rtt/latencyMs");
const QString autoReconnectKey = QStringLiteral("rtt/autoReconnect");
const QString resetOnOpenKey = QStringLiteral("rtt/resetOnOpen");

// The RTT latency used when rtt/latencyMs is 0 (the profile's value; the first profile's console
// target, CHESTER app).
int profileLatencyMs() {
    const auto profiles = device::ProfileRegistry::all();
    if (profiles.empty() || profiles.front()->targets.empty()) {
        return device::minLatencyMs;
    }
    return profiles.front()->targets.front().defaultLatencyMs;
}

QString pathOf(const QUrl& file) {
    return file.isLocalFile() ? file.toLocalFile() : file.toString();
}

} // namespace

SettingsViewModel::SettingsViewModel(AppViewModel& app, FirmwareServices& services,
                                     UiModeController& mode, QObject* parent)
    : QObject(parent), m_app(app), m_services(services), m_mode(mode),
      // Qt parent ownership: the model is a child of this view model.
      m_licenceFiles(new LicensesModel(this)) { // NOLINT(cppcoreguidelines-owning-memory)
    loadSpeed();
    connect(&m_app, &AppViewModel::languageChanged, this, &SettingsViewModel::retranslate);
    connect(&m_app, &AppViewModel::themeChanged, this, &SettingsViewModel::themeChanged);
    connect(m_app.settingsStore(), &SettingsStore::valueChanged, this, [this](const QString& key) {
        if (key == speedKey) {
            loadSpeed();
            valuesChanged(); // signal
        } else if (key == latencyKey || key == autoReconnectKey || key == resetOnOpenKey ||
                   key == toQString(remote::relayUrlSetting.path)) {
            valuesChanged(); // signal
        } else if (key == FirmwareServices::jlinkPathKey) {
            jlinkLibraryChanged(); // signal
        } else if (key == FirmwareServices::nrfUtilPathKey) {
            nrfUtilChanged(); // signal
        }
    });
    // Plan 0045: the mode changes the visible sections (and, in QML, rows).
    connect(&m_mode, &UiModeController::modeChanged, this, [this] {
        modeChanged();     // signal (also the description)
        sectionsChanged(); // signal
    });
    connect(&m_mode, &UiModeController::textsChanged, this, [this] {
        modeTextsChanged(); // signal
        modeChanged();      // signal: the description in the new language
    });
    connect(&m_mode, &UiModeController::writeFailed, this, [this](const QString& message) {
        if (message != m_writeError) {
            m_writeError = message;
            writeErrorChanged(); // signal
        }
    });
    // Plan 0078: J-Link use changes the visible sections and the switch.
    if (JLinkUseController* jlink = m_app.jlinkUse(); jlink != nullptr) {
        connect(jlink, &JLinkUseController::enabledChanged, this, [this] {
            useJLinkChanged(); // signal
            sectionsChanged(); // signal
        });
        connect(jlink, &JLinkUseController::writeFailed, this, [this](const QString& message) {
            if (message != m_writeError) {
                m_writeError = message;
                writeErrorChanged(); // signal
            }
        });
    }
    // ADR-0361: leaving Settings (another tab, or Settings closed) hides the revealed section.
    connect(&m_app, &AppViewModel::globalPageChanged, this, [this] {
        if (m_app.globalPage() != pageId) {
            clearReveal();
        }
    });
    DependencyStatus* status = m_services.dependencies();
    connect(status, &DependencyStatus::jlinkChanged, this, &SettingsViewModel::aboutChanged);
    connect(status, &DependencyStatus::nrfUtilChanged, this, &SettingsViewModel::aboutChanged);
    connect(status, &DependencyStatus::jlinkCandidateChecked, this,
            &SettingsViewModel::onJLinkCandidate);
    connect(status, &DependencyStatus::nrfUtilCandidateChecked, this,
            &SettingsViewModel::onNrfUtilCandidate);
}

bool SettingsViewModel::readOnly() const { return m_app.settingsStore()->readOnly(); }

QVariantList SettingsViewModel::sections() const {
    QVariantList list;
    for (const SettingsSectionDescriptor& section : m_app.pageRegistry().settingsSections()) {
        const bool shownByJLink = shownByJLinkUse(section);
        const bool shown = m_mode.shows(section.minimumMode) && shownByJLink;
        if (!shown && section.id != m_revealedSection) {
            continue; // hidden by the mode (plan 0045) or by J-Link use off (plan 0078)
        }
        list.append(
            QVariantMap{{QStringLiteral("sectionId"), section.id},
                        {QStringLiteral("title"), PageRegistry::title(section)},
                        {QStringLiteral("qml"), section.qml},
                        {QStringLiteral("minimumMode"), static_cast<int>(section.minimumMode)},
                        {QStringLiteral("revealed"), !shown},
                        {QStringLiteral("revealedForJLink"), !shownByJLink}});
    }
    return list;
}

// ---- Mode (plan 0045)
// ----------------------------------------------------------------------------------------

int SettingsViewModel::mode() const { return m_mode.modeValue(); }

bool SettingsViewModel::shows(UiMode needed) const { return m_mode.shows(needed); }

QVariantList SettingsViewModel::modes() { return UiModeController::modes(); }

QString SettingsViewModel::modeDescription() const {
    return UiModeController::description(m_mode.mode());
}

void SettingsViewModel::selectMode(int mode) {
    const std::optional<UiMode> value = uiModeFromInt(mode);
    if (!value) {
        return;
    }
    if (m_mode.choose(*value) && !m_writeError.isEmpty()) {
        m_writeError.clear();
        writeErrorChanged(); // signal
    }
}

bool SettingsViewModel::shownByJLinkUse(const SettingsSectionDescriptor& section) const {
    const JLinkUseController* jlink = m_app.jlinkUse();
    return !section.needsJLink || jlink == nullptr || jlink->enabled();
}

bool SettingsViewModel::useJLink() const {
    const JLinkUseController* jlink = m_app.jlinkUse();
    return jlink == nullptr || jlink->enabled();
}

void SettingsViewModel::setUseJLink(bool on) {
    JLinkUseController* jlink = m_app.jlinkUse();
    if (jlink == nullptr || on == jlink->enabled()) {
        return;
    }
    if (!m_writeError.isEmpty()) {
        m_writeError.clear(); // a failed write sets it again (writeFailed)
        writeErrorChanged();  // signal
    }
    if (on) {
        jlink->turnOn(); // D9
    } else {
        jlink->setEnabled(false);
    }
}

void SettingsViewModel::openAt(const QString& sectionId, const QString& rowId) {
    const SettingsSectionDescriptor* section = m_app.pageRegistry().findSettingsSection(sectionId);
    // ADR-0361; plan 0078 (D13): also a section hidden by J-Link use off.
    const QString revealed =
        section != nullptr && (!m_mode.shows(section->minimumMode) || !shownByJLinkUse(*section))
            ? sectionId
            : QString();
    if (revealed == m_revealedSection && rowId == m_revealedRow) {
        return;
    }
    const bool sectionChanged = revealed != m_revealedSection;
    m_revealedSection = revealed;
    m_revealedRow = rowId;
    revealChanged(); // signal
    if (sectionChanged) {
        sectionsChanged(); // signal
    }
}

void SettingsViewModel::clearReveal() { openAt(QString(), QString()); }

bool SettingsViewModel::write(const QString& key, const QVariant& value) {
    const Status status = m_app.settingsStore()->setValue(key, value);
    const QString error = status ? QString() : toQString(status.error().message);
    if (!status) {
        qCWarning(lcGui) << "Settings: could not store" << key << toQString(status.error().detail);
    }
    if (error != m_writeError) {
        m_writeError = error;
        writeErrorChanged(); // signal
    }
    return static_cast<bool>(status);
}

// ---- General
// ---------------------------------------------------------------------------------------

QString SettingsViewModel::language() const { return m_app.language(); }

void SettingsViewModel::setLanguage(const QString& code) {
    if (code != language()) {
        m_app.setLanguage(code); // live (LanguageManager writes ui/language)
    }
}

QVariantList SettingsViewModel::languages() const {
    QVariantList list;
    for (const QVariant& entry : m_app.availableLanguages()) {
        const QVariantMap map = entry.toMap();
        const QString name = map.value(QStringLiteral("nativeName")).toString();
        list.append(QVariantMap{{QStringLiteral("code"), map.value(QStringLiteral("code"))},
                                {QStringLiteral("name"), name.isEmpty() ? tr("System") : name}});
    }
    return list;
}

int SettingsViewModel::languageIndex() const {
    const QVariantList list = languages();
    for (qsizetype i = 0; i < list.size(); ++i) {
        if (list.at(i).toMap().value(QStringLiteral("code")).toString() == language()) {
            return static_cast<int>(i);
        }
    }
    return 0;
}

void SettingsViewModel::selectLanguage(int index) {
    const QVariantList list = languages();
    if (index >= 0 && index < list.size()) {
        setLanguage(list.at(index).toMap().value(QStringLiteral("code")).toString());
    }
}

void SettingsViewModel::selectTheme(int index) {
    const QVariantList list = themes();
    if (index >= 0 && index < list.size()) {
        setTheme(list.at(index).toMap().value(QStringLiteral("code")).toString());
    }
}

QString SettingsViewModel::theme() const { return m_app.theme(); }

QVariantList SettingsViewModel::themes() {
    return {QVariantMap{{QStringLiteral("code"), QStringLiteral("system")},
                        {QStringLiteral("name"), tr("System")}},
            QVariantMap{{QStringLiteral("code"), QStringLiteral("light")},
                        {QStringLiteral("name"), tr("Light")}},
            QVariantMap{{QStringLiteral("code"), QStringLiteral("dark")},
                        {QStringLiteral("name"), tr("Dark")}}};
}

int SettingsViewModel::themeIndex() const {
    const QVariantList list = themes();
    for (qsizetype i = 0; i < list.size(); ++i) {
        if (list.at(i).toMap().value(QStringLiteral("code")).toString() == theme()) {
            return static_cast<int>(i);
        }
    }
    return 0;
}

void SettingsViewModel::setTheme(const QString& theme) { m_app.setTheme(theme); }

// ---- J-Link
// ----------------------------------------------------------------------------------------

QString SettingsViewModel::jlinkLibraryMode() const {
    return m_jlinkCustomMode || !jlinkLibraryPath().isEmpty() ? QStringLiteral("custom")
                                                              : QStringLiteral("auto");
}

void SettingsViewModel::setJlinkLibraryMode(const QString& mode) {
    m_jlinkPathError.clear();
    m_jlinkCandidate = 0;
    if (mode == QStringLiteral("auto")) {
        m_jlinkCustomMode = false;
        if (!jlinkLibraryPath().isEmpty()) {
            write(FirmwareServices::jlinkPathKey, QString());
        }
    } else {
        m_jlinkCustomMode = true;
    }
    jlinkLibraryChanged(); // signal
}

QString SettingsViewModel::jlinkLibraryPath() const {
    return m_app.settingsStore()->value(FirmwareServices::jlinkPathKey).toString();
}

void SettingsViewModel::setJlinkLibraryPath(const QUrl& file) {
    const QString path = pathOf(file);
    if (path.isEmpty()) {
        return;
    }
    m_jlinkCustomMode = true;
    m_jlinkPathError.clear();
    m_jlinkCandidatePath = path;
    m_jlinkCandidate = m_services.dependencies()->checkJLinkCandidate(
        std::filesystem::path(path.toStdU16String()));
    jlinkLibraryChanged(); // signal
}

void SettingsViewModel::onJLinkCandidate(quint64 generation, const Result<JLinkFound>& result) {
    if (generation != m_jlinkCandidate) {
        return;
    }
    m_jlinkCandidate = 0;
    if (result) {
        m_jlinkPathError.clear();
        write(FirmwareServices::jlinkPathKey, m_jlinkCandidatePath);
    } else {
        // Inline at the control; nothing is saved (plan: dependency.jlink_load_failed, ...).
        m_jlinkPathError = toQString(result.error().message);
    }
    jlinkLibraryChanged(); // signal
}

void SettingsViewModel::loadSpeed() {
    m_speed.applyStoredSpeed(
        ConnectionOptions::storedSpeed(m_app.settingsStore()->value(speedKey)));
}

void SettingsViewModel::setAutoSpeed(bool automatic) {
    if (automatic != m_speed.autoSpeed) {
        m_speed.autoSpeed = automatic;
        write(speedKey, m_speed.speedToStore());
    }
    valuesChanged(); // signal
}

void SettingsViewModel::setDefaultSpeedKhz(int speed) {
    if (speed >= device::minSpeedKhz && speed <= device::maxSpeedKhz && speed != m_speed.speedKhz) {
        m_speed.speedKhz = speed;
        if (!m_speed.autoSpeed) {
            write(speedKey, m_speed.speedToStore());
        }
    }
    valuesChanged(); // signal: an invalid value shows the stored one again
}

int SettingsViewModel::defaultLatencyMs() const {
    const int stored = m_app.settingsStore()->value(latencyKey).toInt();
    return stored != 0 ? stored : profileLatencyMs();
}

void SettingsViewModel::setDefaultLatencyMs(int latency) {
    if (latency >= device::minLatencyMs && latency <= device::maxLatencyMs &&
        latency != defaultLatencyMs()) {
        write(latencyKey, latency);
    }
    valuesChanged(); // signal
}

QString SettingsViewModel::relayUrl() const {
    return m_app.settingsStore()->value(toQString(remote::relayUrlSetting.path)).toString();
}

QString SettingsViewModel::defaultRelayUrl() { return toQString(remote::defaultRelayUrl); }

QString SettingsViewModel::setRelayUrl(const QString& text) {
    const QString trimmed = text.trimmed();
    if (!trimmed.isEmpty()) {
        auto url = remote::parseRelayUrl(toStdString(trimmed));
        if (!url) {
            return toQString(url.error().cause);
        }
        if (url->toString() == defaultRelayUrl()) {
            write(toQString(remote::relayUrlSetting.path), QString());
            return {};
        }
        write(toQString(remote::relayUrlSetting.path), url->toString());
        return {};
    }
    write(toQString(remote::relayUrlSetting.path), QString());
    return {};
}

bool SettingsViewModel::autoReconnect() const {
    return m_app.settingsStore()->value(autoReconnectKey).toBool();
}

void SettingsViewModel::setAutoReconnect(bool value) {
    if (value != autoReconnect()) {
        write(autoReconnectKey, value);
    }
    valuesChanged(); // signal
}

bool SettingsViewModel::resetOnConnect() const {
    return m_app.settingsStore()->value(resetOnOpenKey).toBool();
}

void SettingsViewModel::setResetOnConnect(bool value) {
    if (value != resetOnConnect()) {
        write(resetOnOpenKey, value);
    }
    valuesChanged(); // signal
}

int SettingsViewModel::minSpeedKhz() { return device::minSpeedKhz; }
int SettingsViewModel::maxSpeedKhz() { return device::maxSpeedKhz; }
int SettingsViewModel::minLatencyMs() { return device::minLatencyMs; }
int SettingsViewModel::maxLatencyMs() { return device::maxLatencyMs; }

// ---- nRF Util
// --------------------------------------------------------------------------------------

QString SettingsViewModel::nrfUtilMode() const {
    return m_nrfUtilCustomMode || !nrfUtilPath().isEmpty() ? QStringLiteral("custom")
                                                           : QStringLiteral("auto");
}

void SettingsViewModel::setNrfUtilMode(const QString& mode) {
    m_nrfUtilPathError.clear();
    m_nrfUtilCandidate = 0;
    if (mode == QStringLiteral("auto")) {
        m_nrfUtilCustomMode = false;
        if (!nrfUtilPath().isEmpty()) {
            write(FirmwareServices::nrfUtilPathKey, QString());
        }
    } else {
        m_nrfUtilCustomMode = true;
    }
    nrfUtilChanged(); // signal
}

QString SettingsViewModel::nrfUtilPath() const {
    return m_app.settingsStore()->value(FirmwareServices::nrfUtilPathKey).toString();
}

void SettingsViewModel::setNrfUtilPath(const QUrl& file) {
    const QString path = pathOf(file);
    if (path.isEmpty()) {
        return;
    }
    m_nrfUtilCustomMode = true;
    m_nrfUtilPathError.clear();
    m_nrfUtilCandidatePath = path;
    m_nrfUtilCandidate = m_services.dependencies()->checkNrfUtilCandidate(
        std::filesystem::path(path.toStdU16String()));
    nrfUtilChanged(); // signal
}

void SettingsViewModel::onNrfUtilCandidate(quint64 generation, const NrfUtilStatus& status) {
    if (generation != m_nrfUtilCandidate) {
        return;
    }
    m_nrfUtilCandidate = 0;
    if (status.executable) {
        // An existing nRF Util is saved even when its versions are too old: the status shows that.
        m_nrfUtilPathError.clear();
        write(FirmwareServices::nrfUtilPathKey, m_nrfUtilCandidatePath);
    } else {
        m_nrfUtilPathError = status.info ? QString() : toQString(status.info.error().message);
    }
    nrfUtilChanged(); // signal
}

// ---- detection and About
// -----------------------------------------------------------------------------

DependencyStatus* SettingsViewModel::dependencies() const { return m_services.dependencies(); }

QString SettingsViewModel::jlinkStatusText() const {
    const DependencyStatus* status = m_services.dependencies();
    switch (status->jlinkState()) {
    case DependencyStatus::Found:
        return tr("Detected: %1 · %2 · %3")
            .arg(status->jlinkPath(), status->jlinkVersion(), status->jlinkSourceText());
    case DependencyStatus::Checking:
        return tr("Checking…");
    case DependencyStatus::Problem:
        return status->jlinkError().message() + QLatin1Char(' ') +
               status->jlinkError().suggestion();
    default:
        return {};
    }
}

bool SettingsViewModel::jlinkStatusProblem() const {
    return m_services.dependencies()->jlinkState() == DependencyStatus::Problem;
}

QString SettingsViewModel::nrfUtilStatusText() const {
    const DependencyStatus* status = m_services.dependencies();
    switch (status->nrfUtilState()) {
    case DependencyStatus::Found:
        return tr("Detected: %1 · %2").arg(status->nrfUtilPath(), status->nrfUtilVersion());
    case DependencyStatus::Checking:
        return tr("Checking…");
    case DependencyStatus::Problem:
        if (status->nrfUtilError().code() == QStringLiteral("dependency.nrfutil_not_found")) {
            return tr("Not found — needed only for LTE modem firmware");
        }
        return status->nrfUtilError().message() + QLatin1Char(' ') +
               status->nrfUtilError().suggestion();
    default:
        return {};
    }
}

bool SettingsViewModel::nrfUtilStatusProblem() const {
    return m_services.dependencies()->nrfUtilState() == DependencyStatus::Problem;
}

void SettingsViewModel::pageShown() { m_services.dependencies()->ensureChecked(); }

QString SettingsViewModel::aboutText() const {
    const DependencyStatus* status = m_services.dependencies();
    const auto toolLine = [](const QString& version, const QString& path, int state,
                             const ErrorInfo& error) {
        switch (state) {
        case DependencyStatus::Found:
            return QStringLiteral("%1 (%2)").arg(version, path);
        case DependencyStatus::Checking:
            return tr("checking…");
        case DependencyStatus::Problem:
            return error.message();
        default:
            return tr("not checked");
        }
    };
    QStringList lines;
    // Plan 0016: the version line shows the package kind (plan 0015).
    lines.append(QStringLiteral("HARDWARIO Monitor %1 (%2)")
                     .arg(AppViewModel::version(), toQString(hwio::packageKind())));
    lines.append(tr("Build: %1").arg(AppViewModel::buildInfo()));
    lines.append(tr("J-Link Software: %1")
                     .arg(toolLine(status->jlinkVersion(), status->jlinkPath(),
                                   status->jlinkState(), status->jlinkError())));
    lines.append(tr("nRF Util: %1")
                     .arg(toolLine(status->nrfUtilVersion(), status->nrfUtilPath(),
                                   status->nrfUtilState(), status->nrfUtilError())));
    return lines.join(QLatin1Char('\n'));
}

QString SettingsViewModel::cliCommand() { return hwio::gui::cliCommand(); }

QString SettingsViewModel::cliSymlinkCommand() { return hwio::gui::cliSymlinkCommand(); }

bool SettingsViewModel::cliOnPath() { return hwio::gui::cliOnPath(); }

QString SettingsViewModel::documentationUrl() const { return m_app.documentationUrl(); }

QString SettingsViewModel::catalogUrl() const {
    const device::DeviceProfile* chester = device::ProfileRegistry::find("chester");
    return chester != nullptr ? toQString(device::firmwareDocsUrlFor(
                                    *chester, toStdString(m_services.uiLanguage())))
                              : QString();
}

QString SettingsViewModel::sourceUrl() {
    return QStringLiteral("https://github.com/hardwario/monitor");
}

QString SettingsViewModel::nrfUtilDownloadUrlFor(QStringView os, QStringView cpuArch) {
    // Plan 0038 (ADR-0263): Nordic's install guide, "Installing nRF Util from the web". No Windows
    // ARM64 build exists; the x64 one runs under emulation.
    const QString base = QStringLiteral(
        "https://files.nordicsemi.com/artifactory/swtools/external/nrfutil/executables/");
    if (os == u"windows") {
        return base + QStringLiteral("x86_64-pc-windows-msvc/nrfutil.exe");
    }
    if (os == u"macos") {
        return base + QStringLiteral("universal-apple-darwin/nrfutil");
    }
    if (os == u"linux") {
        if (cpuArch == u"x86_64") {
            return base + QStringLiteral("x86_64-unknown-linux-gnu/nrfutil");
        }
        if (cpuArch == u"arm64") {
            return base + QStringLiteral("aarch64-unknown-linux-gnu/nrfutil");
        }
    }
    return QStringLiteral("https://www.nordicsemi.com/Products/Development-tools/nrf-util");
}

QString SettingsViewModel::nrfUtilDownloadUrl() {
#ifdef Q_OS_WIN
    constexpr QStringView os = u"windows";
#elifdef Q_OS_MACOS
    constexpr QStringView os = u"macos";
#elifdef Q_OS_LINUX
    constexpr QStringView os = u"linux";
#else
    constexpr QStringView os = u"other";
#endif
    return nrfUtilDownloadUrlFor(os, QSysInfo::currentCpuArchitecture());
}

void SettingsViewModel::copyAbout() {
    m_app.copyToClipboard(aboutText()); // + "Copied to clipboard." (ADR-0202)
}

void SettingsViewModel::retranslate() {
    m_licenceFiles->retranslate();
    sectionsChanged();     // signal
    languageChanged();     // signal
    valuesChanged();       // signal: speed warning
    jlinkLibraryChanged(); // signal
    nrfUtilChanged();      // signal
    aboutChanged();        // signal
}

} // namespace hwio::gui
