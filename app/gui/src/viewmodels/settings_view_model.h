#pragma once

// SettingsViewModel - the global Settings page (plan/features/0006-m3-flash-settings.md, E1;
// ADR-0025, ADR-0027, ADR-0047, ADR-0052, ADR-0059, ADR-0061, ADR-0090, ADR-0110, ADR-0111).
//
// One typed property per item; changes apply immediately (no OK/Cancel) and are written through
// the SettingsStore (validated; an invalid value shows an inline error and is not saved). The page
// hosts the sections of the PageRegistry (General, J-Link, nRF Util and About of this plan, the
// Console section of 0005) in their order.
//   - General: language (live), theme (live). Plan 0053 (ADR-0388): no "reopen tabs at start".
//   - J-Link: library Automatic / Custom path (jlink/libraryPath; a custom path is checked -
//   located
//     and loaded once - before it is saved), the defaults of the ⋯ Advanced popover for probes
//     without their own values: speed with "Automatic speed" (ADR-0111: jlink/speedKhz, 0 =
//     automatic; the kHz box keeps the last fixed value, the ADR-0110 warning below 125 kHz; the
//     same ConnectionOptions logic as the popover), RTT latency (rtt/latencyMs, 0 = the profile's),
//     auto-reconnect, reset on connect.
//   - nRF Util: Automatic / Custom path (nrfutil/path, checked before it is saved).
//   - Expert (plan 0033, renamed by plan 0045 / ADR-0362): the support server (remote/relayUrl).
//   - Mode (plan 0045, ADR-0359): Basic / Advanced / Expert (UiModeController); `sections` holds
//     only the sections the mode shows, plus a section an error or a guide opened (openAt,
//     ADR-0361: shown until Settings is left). Rows declare their minimum mode in QML.
//   - About: versions, licences, links; Copy.
// A settings file of a newer schema is read-only (readOnly: the page disables every control).
//
// Ownership: child of AppViewModel (global page view model). GUI thread only.

#include "viewmodels/connection_view_model.h"
#include "viewmodels/dependency_status.h"
#include "viewmodels/licenses_model.h"
#include "viewmodels/ui_mode.h"

#include <QObject>
#include <QString>
#include <QStringLiteral>
#include <QStringView>
#include <QUrl>
#include <QVariantList>
#include <QtQmlIntegration>
#include <QtTypes>

#include <cstdint>

namespace hwio::gui {

class AppViewModel;
class FirmwareServices;
class UiModeController;
struct SettingsSectionDescriptor;

class SettingsViewModel : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Created by the page registry")

    Q_PROPERTY(bool readOnly READ readOnly CONSTANT)
    Q_PROPERTY(QVariantList sections READ sections NOTIFY sectionsChanged)
    // An error of the last write ("" = none), shown at the top of the page.
    Q_PROPERTY(QString writeError READ writeError NOTIFY writeErrorChanged)

    // General
    Q_PROPERTY(QString language READ language WRITE setLanguage NOTIFY languageChanged)
    Q_PROPERTY(QVariantList languages READ languages NOTIFY languageChanged)
    Q_PROPERTY(int languageIndex READ languageIndex NOTIFY languageChanged)
    Q_PROPERTY(QString theme READ theme WRITE setTheme NOTIFY themeChanged)
    Q_PROPERTY(QVariantList themes READ themes NOTIFY languageChanged) // [{code, name}]
    Q_PROPERTY(int themeIndex READ themeIndex NOTIFY themeChanged)

    // J-Link
    Q_PROPERTY(QString jlinkLibraryMode READ jlinkLibraryMode WRITE setJlinkLibraryMode NOTIFY
                   jlinkLibraryChanged) // "auto" | "custom"
    Q_PROPERTY(QString jlinkLibraryPath READ jlinkLibraryPath NOTIFY jlinkLibraryChanged)
    Q_PROPERTY(QString jlinkPathError READ jlinkPathError NOTIFY jlinkLibraryChanged)
    Q_PROPERTY(bool jlinkPathChecking READ jlinkPathChecking NOTIFY jlinkLibraryChanged)
    Q_PROPERTY(bool autoSpeed READ autoSpeed WRITE setAutoSpeed NOTIFY valuesChanged)
    Q_PROPERTY(
        int defaultSpeedKhz READ defaultSpeedKhz WRITE setDefaultSpeedKhz NOTIFY valuesChanged)
    Q_PROPERTY(QString speedWarning READ speedWarning NOTIFY valuesChanged)
    Q_PROPERTY(
        int defaultLatencyMs READ defaultLatencyMs WRITE setDefaultLatencyMs NOTIFY valuesChanged)
    Q_PROPERTY(bool autoReconnect READ autoReconnect WRITE setAutoReconnect NOTIFY valuesChanged)
    Q_PROPERTY(bool resetOnConnect READ resetOnConnect WRITE setResetOnConnect NOTIFY valuesChanged)
    Q_PROPERTY(int minSpeedKhz READ minSpeedKhz CONSTANT)
    Q_PROPERTY(int maxSpeedKhz READ maxSpeedKhz CONSTANT)
    Q_PROPERTY(int minLatencyMs READ minLatencyMs CONSTANT)
    Q_PROPERTY(int maxLatencyMs READ maxLatencyMs CONSTANT)

    // Plan 0045 (ADR-0359): the user mode (UiMode.Basic / Advanced / Expert), the choices
    // [{mode, name, description}] and the description of the selected mode.
    Q_PROPERTY(int mode READ mode NOTIFY modeChanged)
    Q_PROPERTY(QVariantList modes READ modes NOTIFY modeTextsChanged)
    Q_PROPERTY(QString modeDescription READ modeDescription NOTIFY modeChanged)
    // Plan 0078 (ADR-0507): Settings › General "J-Link" - the switch "Use a SEGGER J-Link probe"
    // (JLinkUseController). `sections` also leaves out the J-Link sections while it is off
    // (revealed for one visit like a mode-hidden one, D13; "revealedForJLink" in the map).
    Q_PROPERTY(bool useJLink READ useJLink NOTIFY useJLinkChanged)
    // ADR-0361: the section / row hidden by the mode that was opened for this visit ("" = none).
    Q_PROPERTY(QString revealedSection READ revealedSection NOTIFY revealChanged)
    Q_PROPERTY(QString revealedRow READ revealedRow NOTIFY revealChanged)
    // Plan 0044 (ADR-0330): remote/relayUrl, "" = the default server; an https URL.
    Q_PROPERTY(QString relayUrl READ relayUrl NOTIFY valuesChanged)
    Q_PROPERTY(QString defaultRelayUrl READ defaultRelayUrl CONSTANT)

    // nRF Util
    Q_PROPERTY(QString nrfUtilMode READ nrfUtilMode WRITE setNrfUtilMode NOTIFY nrfUtilChanged)
    Q_PROPERTY(QString nrfUtilPath READ nrfUtilPath NOTIFY nrfUtilChanged)
    Q_PROPERTY(QString nrfUtilPathError READ nrfUtilPathError NOTIFY nrfUtilChanged)
    Q_PROPERTY(bool nrfUtilPathChecking READ nrfUtilPathChecking NOTIFY nrfUtilChanged)

    // Detection (shared with the Flash page) and the setup wizard (0008: hidden until registered)
    Q_PROPERTY(hwio::gui::DependencyStatus* dependencies READ dependencies CONSTANT)
    Q_PROPERTY(QString setupWizardId READ setupWizardId CONSTANT)
    // "Detected: <path> · <version> · <source>", "Checking…" or the problem (translated).
    Q_PROPERTY(QString jlinkStatusText READ jlinkStatusText NOTIFY aboutChanged)
    Q_PROPERTY(bool jlinkStatusProblem READ jlinkStatusProblem NOTIFY aboutChanged)
    Q_PROPERTY(QString nrfUtilStatusText READ nrfUtilStatusText NOTIFY aboutChanged)
    Q_PROPERTY(bool nrfUtilStatusProblem READ nrfUtilStatusProblem NOTIFY aboutChanged)

    // About
    Q_PROPERTY(QString aboutText READ aboutText NOTIFY aboutChanged)
    // Plan 0016 C2 (ADR-0119): the licence files of this installation, each opens its file.
    Q_PROPERTY(hwio::gui::LicensesModel* licenceFiles READ licenceFiles CONSTANT)
    // Plan 0016 C2 (ADR-0122): the CLI of this installation (install_paths.h).
    Q_PROPERTY(QString cliCommand READ cliCommand CONSTANT)
    Q_PROPERTY(QString cliSymlinkCommand READ cliSymlinkCommand CONSTANT)
    Q_PROPERTY(bool cliOnPath READ cliOnPath CONSTANT)
    Q_PROPERTY(QString documentationUrl READ documentationUrl NOTIFY languageChanged)
    // 0021 (ADR-0167): the documentation page of application firmware in the UI language.
    Q_PROPERTY(QString catalogUrl READ catalogUrl NOTIFY languageChanged)
    Q_PROPERTY(QString sourceUrl READ sourceUrl CONSTANT)
    // Plan 0038 A0 (ADR-0263): Nordic's direct nrfutil download for this OS / CPU. "How to install"
    // opens our docs topic install-nrf-util (AppViewModel.docsLink).
    Q_PROPERTY(QString nrfUtilDownloadUrl READ nrfUtilDownloadUrl CONSTANT)

public:
    static inline const QString pageId = QStringLiteral("settings");

    // `mode` is owned by AppViewModel and outlives this object.
    SettingsViewModel(AppViewModel& app, FirmwareServices& services, UiModeController& mode,
                      QObject* parent);

    [[nodiscard]] bool readOnly() const;
    [[nodiscard]] QVariantList sections() const;
    [[nodiscard]] QString writeError() const { return m_writeError; }

    [[nodiscard]] QString language() const;
    void setLanguage(const QString& code);
    [[nodiscard]] QVariantList languages() const;
    [[nodiscard]] int languageIndex() const;
    // The ComboBoxes' choices (index into languages / themes).
    Q_INVOKABLE void selectLanguage(int index);
    Q_INVOKABLE void selectTheme(int index);
    [[nodiscard]] QString theme() const;
    [[nodiscard]] static QVariantList themes();
    [[nodiscard]] int themeIndex() const;
    void setTheme(const QString& theme);

    [[nodiscard]] QString jlinkLibraryMode() const;
    void setJlinkLibraryMode(const QString& mode);
    [[nodiscard]] QString jlinkLibraryPath() const;
    [[nodiscard]] QString jlinkPathError() const { return m_jlinkPathError; }
    [[nodiscard]] bool jlinkPathChecking() const { return m_jlinkCandidate != 0; }
    // Checks the file and saves it as jlink/libraryPath when it loads (inline error otherwise).
    Q_INVOKABLE void setJlinkLibraryPath(const QUrl& file);
    [[nodiscard]] bool autoSpeed() const noexcept { return m_speed.autoSpeed; }
    void setAutoSpeed(bool automatic);
    [[nodiscard]] int defaultSpeedKhz() const noexcept { return m_speed.speedKhz; }
    void setDefaultSpeedKhz(int speed);
    [[nodiscard]] QString speedWarning() const { return m_speed.speedWarning(); }
    [[nodiscard]] int defaultLatencyMs() const;
    void setDefaultLatencyMs(int latency);
    [[nodiscard]] bool autoReconnect() const;
    void setAutoReconnect(bool value);
    [[nodiscard]] bool resetOnConnect() const;
    void setResetOnConnect(bool value);
    [[nodiscard]] static int minSpeedKhz();
    [[nodiscard]] static int maxSpeedKhz();
    [[nodiscard]] static int minLatencyMs();
    [[nodiscard]] static int maxLatencyMs();

    [[nodiscard]] int mode() const;
    [[nodiscard]] bool shows(UiMode needed) const;
    [[nodiscard]] static QVariantList modes();
    [[nodiscard]] QString modeDescription() const;
    // The segmented control (UiMode values; others are ignored). A failed write shows writeError;
    // the mode then applies for this run only.
    Q_INVOKABLE void selectMode(int mode);
    [[nodiscard]] bool useJLink() const;
    // The switch: on = JLinkUseController::turnOn (D9: the setup wizard at the J-Link Software
    // step when it is not found), off = setEnabled(false). A failed write shows writeError.
    Q_INVOKABLE void setUseJLink(bool on);
    [[nodiscard]] QString revealedSection() const { return m_revealedSection; }
    [[nodiscard]] QString revealedRow() const { return m_revealedRow; }
    // Settings is opened at `sectionId` (and `rowId`, "" = none) by an error, a guide or a link
    // (AppViewModel::openSettings): a section hidden by the mode (plan 0078: or by J-Link use
    // off) is shown until Settings is left;
    // the row is remembered (its QML knows whether the mode hides it).
    void openAt(const QString& sectionId, const QString& rowId);
    // Settings was left: the revealed section / row are hidden again.
    void clearReveal();
    // Plan 0078: not hidden by J-Link use off.
    [[nodiscard]] bool shownByJLinkUse(const SettingsSectionDescriptor& section) const;

    [[nodiscard]] QString relayUrl() const;
    [[nodiscard]] static QString defaultRelayUrl();
    // "" when stored (or cleared: the default server), else why the text is not a valid server.
    Q_INVOKABLE QString setRelayUrl(const QString& text);

    [[nodiscard]] QString nrfUtilMode() const;
    void setNrfUtilMode(const QString& mode);
    [[nodiscard]] QString nrfUtilPath() const;
    [[nodiscard]] QString nrfUtilPathError() const { return m_nrfUtilPathError; }
    [[nodiscard]] bool nrfUtilPathChecking() const { return m_nrfUtilCandidate != 0; }
    Q_INVOKABLE void setNrfUtilPath(const QUrl& file);

    [[nodiscard]] DependencyStatus* dependencies() const;
    [[nodiscard]] static QString setupWizardId() { return QStringLiteral("first-run-setup"); }
    [[nodiscard]] QString jlinkStatusText() const;
    [[nodiscard]] bool jlinkStatusProblem() const;
    [[nodiscard]] QString nrfUtilStatusText() const;
    [[nodiscard]] bool nrfUtilStatusProblem() const;

    [[nodiscard]] QString aboutText() const;
    [[nodiscard]] LicensesModel* licenceFiles() const noexcept { return m_licenceFiles; }
    [[nodiscard]] static QString cliCommand();
    [[nodiscard]] static QString cliSymlinkCommand();
    [[nodiscard]] static bool cliOnPath();
    [[nodiscard]] QString documentationUrl() const;
    [[nodiscard]] QString catalogUrl() const;
    [[nodiscard]] static QString sourceUrl();
    [[nodiscard]] static QString nrfUtilDownloadUrl();
    // `os`: the compile-time token of nrfUtilDownloadUrl() ("windows", "macos", "linux", else
    // "other"); `cpuArch`: QSysInfo::currentCpuArchitecture() ("x86_64", "arm64", ...). Unknown →
    // Nordic's product page.
    [[nodiscard]] static QString nrfUtilDownloadUrlFor(QStringView os, QStringView cpuArch);

    // The page became visible: detect the tools once (cached afterwards).
    Q_INVOKABLE void pageShown();
    Q_INVOKABLE void copyAbout();

signals:
    void sectionsChanged();
    void modeChanged();
    void modeTextsChanged();
    void revealChanged();
    void useJLinkChanged(); // plan 0078
    void writeErrorChanged();
    void languageChanged();
    void themeChanged();
    void valuesChanged();
    void jlinkLibraryChanged();
    void nrfUtilChanged();
    void aboutChanged();

private:
    // Writes a value; a failure is shown in writeError (and logged).
    bool write(const QString& key, const QVariant& value);
    void loadSpeed();
    void onJLinkCandidate(quint64 generation, const Result<JLinkFound>& result);
    void onNrfUtilCandidate(quint64 generation, const NrfUtilStatus& status);
    void retranslate();

    AppViewModel& m_app;
    FirmwareServices& m_services;
    UiModeController& m_mode;
    LicensesModel* m_licenceFiles = nullptr; // child
    ConnectionOptions m_speed;               // the default speed: automatic + the last fixed value
    bool m_jlinkCustomMode = false;
    bool m_nrfUtilCustomMode = false;
    std::uint64_t m_jlinkCandidate = 0;
    std::uint64_t m_nrfUtilCandidate = 0;
    QString m_jlinkCandidatePath;
    QString m_nrfUtilCandidatePath;
    QString m_jlinkPathError;
    QString m_nrfUtilPathError;
    QString m_writeError;
    QString m_revealedSection;
    QString m_revealedRow;
};

} // namespace hwio::gui
