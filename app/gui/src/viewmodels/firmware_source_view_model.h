#pragma once

// FirmwareSourceViewModel - the source part of the Flash page
// (plan/features/0006-m3-flash-settings.md, D1; amended by 0010: also used by the flash wizard):
// kind-filtered loading of a file, the catalog download by ID (ADR-0037, ADR-0054), the recent
// list, the summary, the kind hint (ADR-0040: the kind never changes silently), hasUicr and
// allowUicr (ADR-0036).
//
// The owner sets the kind (Flash page: FlashViewModel). Files are parsed by the application's
// FirmwareLoader worker; a newer request makes older results stale (generation). A loaded file is
// kept when the kind changes and re-evaluated for the new kind: when it does not fit, the source is
// Invalid with a hint ("This is LTE modem firmware — switch to LTE modem firmware?") and
// acceptSuggestedKind() asks the owner to switch (kindSuggestionAccepted). The recent list gets an
// entry only when a file is loaded or downloaded for a kind it fits, never by a kind change.
//
// Catalog downloads run on the GUI thread (FirmwareCatalog, QtNetwork); the M2 catalog validates
// the downloaded HEX itself (see the Implementation notes of 0006).
//
// Amended by 0021 (ADR-0174 ... ADR-0167): two kinds (the modem is part of LTE firmware; stored
// "modem" recent entries count as LTE). The LTE kind has two sources (lteSource): the designated
// LTE firmware of the profile (default; downloaded, SHA-256 verified and cached by
// FirmwareCatalog::downloadDesignated - started by prepareDesignated(), which the QML calls when
// the designated row is shown, so a tab never downloads before its Flash page is open) or an own
// file (.hex, LTE bundle, modem zip - every LTE input fits the LTE kind). Only the Application kind
// has the catalog ID; a valid ID is looked up on the catalog page (catalogInfo: name, version,
// upload date; "Unknown firmware" when unreadable) and its SHA-256 verifies the download. docsUrl
// is the profile's documentation page of application firmware in the UI language.
//
// Plan 0040 (B1, ADR-0278, ADR-0352): the LoRaWAN module kind (LrwFirmware, target `lrw`) has the
// same two sources as the LTE kind: the designated firmware of its target (lora-modem for CHESTER,
// an Intel HEX: DesignatedDownload::image) or an own .hex / .bin (start address as on the STM32
// card). The designated part (lteSource, designated*) follows the target of the current kind. Kind
// hints by address range (ADR-0040 extended): an Intel HEX starting in the STM32 flash (0x08000000)
// on the application or LTE card, or a .bin there, is LoRaWAN module firmware; an nRF image (below
// 0x08000000) on the LoRaWAN card is suggested for the application card.
//
// Plan 0073 F6 (ADR-0492, amends ADR-0055): each kind keeps its own source - the loaded file or
// download, its state and error, the radio choice (lteSource, the designated firmware by default)
// and allowUicr - while the owner lives; setKind() stores the current kind's source and brings back
// the new kind's. A load or download still running is cancelled by a kind change (never finished
// into another kind). [Switch] (acceptSuggestedKind) moves the file to the suggested kind's source
// (own file there) once the owner switched.
//
// Plan 0040 (B4): the designated state (state, running operation, progress, prepared source,
// error) is kept per target (`lte`, `lrw`) in one map: switching the card neither forgets nor
// cancels the other card's prepared firmware or running download; the designated* properties,
// cancelDesignated() and retryDesignated() act on the entry of the current kind. Another device
// profile of the owner's tab clears every entry. A verified cache file
// (DesignatedOperation::fromCache()) is DesignatedLoading - no "Downloading…" status, no progress.
//
// Ownership: child of its owner (FlashViewModel, the flash wizard). The catalog operation it holds
// never outlives FirmwareServices (see firmware_services.h). GUI thread only.

#include "hwio/device/application_backup.h"
#include "hwio/device/lte_update_procedure.h"
#include "viewmodels/error_info.h"
#include "viewmodels/recent_sources_model.h"
#include "workers/firmware_loader.h"

#include <QObject>
#include <QString>
#include <QStringList>
#include <QUrl>
#include <QVariantList>
#include <QVariantMap>
#include <QtQmlIntegration>
#include <QtTypes>

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <optional>

namespace hwio::device {
struct DeviceProfile;
struct TargetProfile;
} // namespace hwio::device

namespace hwio::firmware {
class CatalogOperation;
class DesignatedOperation;
class LookupOperation;
struct CatalogInfo;
} // namespace hwio::firmware

namespace hwio::gui {

class FirmwareServices;

class FirmwareSourceViewModel : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Owned by FlashViewModel or the flash wizard")

    Q_PROPERTY(int kind READ kind NOTIFY kindChanged)
    Q_PROPERTY(int sourceState READ sourceState NOTIFY sourceChanged)
    Q_PROPERTY(QString sourceName READ sourceName NOTIFY sourceChanged)
    Q_PROPERTY(QString sourceSummary READ sourceSummary NOTIFY sourceChanged)
    // Plan 0073 F8 (ADR-0493): the card of the chosen firmware - title (sourceName), the detail
    // line without the address range ("Catalog · uploaded 2026-09-07 · Intel HEX · 2 MB",
    // "Intel HEX · 2 MB" for a file), the address range ("0x00000000–0x000A6740"; "" below
    // Advanced, see setAdvanced) and the status of a catalog download ("Downloaded and checked",
    // "Downloaded" when the catalog page had no checksum; "" for a file).
    Q_PROPERTY(QString sourceDetail READ sourceDetail NOTIFY sourceChanged)
    Q_PROPERTY(QString addressRange READ addressRange NOTIFY sourceChanged)
    Q_PROPERTY(QString sourceStatus READ sourceStatus NOTIFY sourceChanged)
    // 0..1 while downloading; -1 = unknown size.
    Q_PROPERTY(qreal downloadProgress READ downloadProgress NOTIFY downloadProgressChanged)
    Q_PROPERTY(bool hasUicr READ hasUicr NOTIFY sourceChanged)
    Q_PROPERTY(bool allowUicr READ allowUicr WRITE setAllowUicr NOTIFY allowUicrChanged)
    Q_PROPERTY(QString kindHint READ kindHint NOTIFY sourceChanged)
    Q_PROPERTY(int suggestedKind READ suggestedKind NOTIFY sourceChanged) // -1 = none
    Q_PROPERTY(hwio::gui::ErrorInfo error READ error NOTIFY sourceChanged)
    // The inline validator text of the ID field ("" = valid or empty).
    Q_PROPERTY(QString catalogIdError READ catalogIdError NOTIFY catalogIdErrorChanged)
    Q_PROPERTY(bool catalogAvailable READ catalogAvailable NOTIFY kindChanged)
    // 0021 (ADR-0167): the documentation page of application firmware in the UI language.
    Q_PROPERTY(QUrl docsUrl READ docsUrl NOTIFY kindChanged)
    // 0021 (ADR-0166): {lookupState: "none" | "loading" | "found" | "unknown", name, version,
    // uploaded (date), text ("hio-chester-push-fm v4.0.1 · uploaded 2026-09-07" / "Unknown
    // firmware — it can still be flashed." / "Looking up the firmware…")}.
    Q_PROPERTY(QVariantMap catalogInfo READ catalogInfo NOTIFY catalogInfoChanged)
    // Plan 0073 F8 (ADR-0493): the catalog info is shown until the ID's download is ready (and
    // again when it failed).
    Q_PROPERTY(bool catalogInfoVisible READ catalogInfoVisible NOTIFY catalogInfoChanged)
    // Modem firmware or an LTE bundle: "Modem update takes 1–3 minutes ...".
    Q_PROPERTY(bool modemNoteVisible READ modemNoteVisible NOTIFY sourceChanged)
    Q_PROPERTY(QStringList nameFilters READ nameFilters NOTIFY kindChanged)
    Q_PROPERTY(QString dropText READ dropText NOTIFY kindChanged)
    Q_PROPERTY(hwio::gui::RecentSourcesModel* recent READ recent CONSTANT)
    // Plan 0051 (ADR-0381): the application copies of the guided LTE update (application kind
    // only); the backups folder, for the file dialog when copies exist. Plan 0073 F7 (amends
    // ADR-0381 wording, ADR-0490): [{text: "Backup of <serial> · <local date and time>", path,
    // own}] - first this device's copies (own; none while the serial is unknown), then the copies
    // of other devices ("All backups"), each newest first and at most
    // ApplicationBackup::keepFiles; ownBackupCount of them are own. The button shows the newest
    // own copy, or "Backups of other devices" (backupButtonText). Hidden below Advanced
    // (backupsVisible, setAdvanced).
    Q_PROPERTY(QVariantList backups READ backups NOTIFY backupsChanged)
    Q_PROPERTY(int ownBackupCount READ ownBackupCount NOTIFY backupsChanged)
    Q_PROPERTY(QString backupButtonText READ backupButtonText NOTIFY backupsChanged)
    Q_PROPERTY(bool backupsVisible READ backupsVisible NOTIFY backupsChanged)
    Q_PROPERTY(QUrl backupsFolder READ backupsFolder NOTIFY backupsChanged)
    // 0021 (ADR-0165): the LTE source and the designated LTE firmware.
    Q_PROPERTY(int lteSource READ lteSource WRITE setLteSource NOTIFY lteSourceChanged)
    Q_PROPERTY(bool designatedAvailable READ designatedAvailable NOTIFY kindChanged)
    // "HARDWARIO LTE firmware 1.7.0 (recommended)"
    Q_PROPERTY(QString designatedTitle READ designatedTitle NOTIFY kindChanged)
    Q_PROPERTY(int designatedState READ designatedState NOTIFY designatedChanged)
    // "Ready" / "Downloading… 2.1 / 6.1 MB" / "" (idle, failed)
    Q_PROPERTY(QString designatedStatus READ designatedStatus NOTIFY designatedChanged)
    Q_PROPERTY(qreal designatedProgress READ designatedProgress NOTIFY designatedChanged)
    Q_PROPERTY(hwio::gui::ErrorInfo designatedError READ designatedError NOTIFY designatedChanged)
    // Plan 0039 (ADR-0280 D5): the start address of a .bin file on the STM32 card ("0x08000000"
    // by default: the chip's flash start), its validation text and whether the field is shown.
    Q_PROPERTY(QString binAddress READ binAddress WRITE setBinAddress NOTIFY binAddressChanged)
    Q_PROPERTY(QString binAddressError READ binAddressError NOTIFY binAddressChanged)
    Q_PROPERTY(bool binAddressVisible READ binAddressVisible NOTIFY sourceChanged)
    // The image (placed) has data EEPROM records of the STM32 chip.
    Q_PROPERTY(bool hasEeprom READ hasEeprom NOTIFY sourceChanged)

public:
    // Unscoped: QML compares FirmwareSourceViewModel.AppFirmware etc. with the int properties.
    enum Kind : quint8 { // NOLINT(cppcoreguidelines-use-enum-class)
        AppFirmware,     // application MCU: .hex or catalog ID
        // LTE MCU (0021, ADR-0174): the designated LTE firmware, or an own .hex, LTE bundle .zip or
        // modem firmware mfw_nrf91*.zip (the modem through nRF Util)
        LteFirmware,
        // Plan 0039 (ADR-0274): an STM32 chip (the generic "STM32 chip" device): .hex or .bin
        Stm32Firmware,
        // Plan 0040: the CHESTER LoRaWAN module (target lrw): the designated lora-modem firmware
        // or an own .hex / .bin; flashed by the guided LoRaWAN module procedure
        LrwFirmware,
    };
    Q_ENUM(Kind)

    // 0021 (ADR-0165); plan 0040: the source of every kind with designated firmware (LTE, LoRaWAN).
    enum LteSource : quint8 { // NOLINT(cppcoreguidelines-use-enum-class)
        Designated,
        OwnFile,
    };
    Q_ENUM(LteSource)

    enum DesignatedState : quint8 { // NOLINT(cppcoreguidelines-use-enum-class)
        DesignatedIdle,
        DesignatedDownloading,
        DesignatedReady,
        DesignatedFailed,
        // Plan 0040 (B4): a verified cache file is being handed over (no status text, no progress)
        DesignatedLoading,
    };
    Q_ENUM(DesignatedState)

    enum SourceState : quint8 { // NOLINT(cppcoreguidelines-use-enum-class)
        None,
        Loading,
        Downloading,
        Ready,
        Invalid, // an error or a file of another kind (kindHint)
    };
    Q_ENUM(SourceState)

    // `profile` returns the device profile of the owner's tab (nullptr while none is chosen).
    FirmwareSourceViewModel(FirmwareServices& services,
                            std::function<const device::DeviceProfile*()> profile, QObject* parent);
    ~FirmwareSourceViewModel() override;
    FirmwareSourceViewModel(const FirmwareSourceViewModel&) = delete;
    FirmwareSourceViewModel& operator=(const FirmwareSourceViewModel&) = delete;
    FirmwareSourceViewModel(FirmwareSourceViewModel&&) = delete;
    FirmwareSourceViewModel& operator=(FirmwareSourceViewModel&&) = delete;

    // "app" for AppFirmware, "lte" for LteFirmware, "lrw" for LrwFirmware; Stm32Firmware: "" (the
    // tab's chip, see targetId()).
    [[nodiscard]] static QString targetIdFor(Kind kind);
    // "app", "lte", "stm32", "lrw" (flash/recent; stored "modem" entries are read as "lte").
    [[nodiscard]] static QString kindId(Kind kind);
    // The target of the current kind (Stm32Firmware: the chip set by the owner).
    [[nodiscard]] QString targetId() const;
    // Plan 0039: the STM32 chip (target id) of the owner's tab; resets the .bin address to the
    // chip's flash start.
    void setStm32TargetId(const QString& targetId);
    [[nodiscard]] QString binAddress() const { return m_binAddress; }
    void setBinAddress(const QString& text);
    [[nodiscard]] QString binAddressError() const;
    [[nodiscard]] bool binAddressVisible() const;
    [[nodiscard]] bool hasEeprom() const;
    // The image to flash: the loaded one, a .bin placed at binAddress (nullptr while the address
    // is invalid or nothing is ready).
    [[nodiscard]] std::shared_ptr<const firmware::FirmwareImage> flashImage() const;

    [[nodiscard]] int kind() const noexcept { return m_kind; }
    // Set by the owner; filters loading, the recent list and the hint.
    void setKind(Kind kind);

    // The own file's state, or (designated LTE source) the designated download's.
    [[nodiscard]] int sourceState() const;
    [[nodiscard]] QString sourceName() const;
    [[nodiscard]] QString sourceSummary() const;
    [[nodiscard]] QString sourceDetail() const;
    [[nodiscard]] QString addressRange() const;
    [[nodiscard]] QString sourceStatus() const;
    // Plan 0073 F4, F7, F8 (ADR-0490): the owner's user mode is Advanced or higher (default true:
    // the wizards keep every detail): the backups and the address range are shown.
    void setAdvanced(bool advanced);
    [[nodiscard]] bool advanced() const noexcept { return m_advanced; }
    [[nodiscard]] qreal downloadProgress() const noexcept { return m_downloadProgress; }
    [[nodiscard]] bool hasUicr() const;
    [[nodiscard]] bool allowUicr() const noexcept { return m_allowUicr; }
    void setAllowUicr(bool allow);
    [[nodiscard]] QString kindHint() const;
    [[nodiscard]] int suggestedKind() const;
    [[nodiscard]] ErrorInfo error() const;
    [[nodiscard]] QString catalogIdError() const { return m_catalogIdError; }
    [[nodiscard]] bool catalogAvailable() const;
    [[nodiscard]] QUrl docsUrl() const;
    [[nodiscard]] QVariantMap catalogInfo() const;
    [[nodiscard]] bool catalogInfoVisible() const;
    [[nodiscard]] bool modemNoteVisible() const;
    [[nodiscard]] QStringList nameFilters() const;
    [[nodiscard]] QString dropText() const;
    [[nodiscard]] RecentSourcesModel* recent() const { return m_recent; }
    [[nodiscard]] int lteSource() const noexcept { return m_lteSource; }
    void setLteSource(int source);
    [[nodiscard]] bool designatedAvailable() const;
    [[nodiscard]] QString designatedTitle() const;
    [[nodiscard]] int designatedState() const;
    [[nodiscard]] QString designatedStatus() const;
    [[nodiscard]] qreal designatedProgress() const;
    [[nodiscard]] ErrorInfo designatedError() const;
    // The kind uses its target's designated firmware now (kind LTE or LoRaWAN, source Designated,
    // available).
    [[nodiscard]] bool designatedActive() const;

    Q_INVOKABLE void loadFile(const QUrl& url);
    // Validates (catalogIdError) and starts the download; an invalid ID changes nothing else.
    Q_INVOKABLE void loadCatalogId(const QString& text);
    // Live validation of the ID field: false and catalogIdError for a malformed non-empty ID.
    Q_INVOKABLE bool checkCatalogId(const QString& text);
    Q_INVOKABLE void loadRecent(int row);
    Q_INVOKABLE void removeRecent(int row);
    // Plan 0051 (ADR-0385): called when the Recent list is shown: looks up the catalog names of
    // its entries without one in the background - one request at a time, at most
    // maxNameLookups per run of this object, each ID once; a found name is stored.
    Q_INVOKABLE void resolveRecentNames();
    // ADR-0381: reads the backups folder again (the picker is shown, a copy was saved).
    Q_INVOKABLE void refreshBackups();
    // Loads the copy `index` of `backups` like a file.
    Q_INVOKABLE void loadBackup(int index);
    // Opens the backups folder in the file manager (created when missing).
    Q_INVOKABLE void openBackupsFolder();
    [[nodiscard]] QVariantList backups() const;
    [[nodiscard]] int ownBackupCount() const noexcept { return static_cast<int>(m_ownBackups); }
    [[nodiscard]] QString backupButtonText() const;
    [[nodiscard]] bool backupsVisible() const;
    [[nodiscard]] QUrl backupsFolder() const;
    // The device's serial number ("" = unknown); set by the owner (Flash page, LTE wizard).
    void setDeviceSerial(const QString& serial);
    // Test seam: the folder of the copies (default ApplicationBackup::defaultDirectory()).
    void setBackupDirectory(const std::filesystem::path& directory);
    static constexpr int maxNameLookups = 10;
    Q_INVOKABLE void clear();
    Q_INVOKABLE void cancelDownload();
    // [Switch] of the kind hint: emits kindSuggestionAccepted(suggestedKind).
    Q_INVOKABLE void acceptSuggestedKind();
    // 0021: starts the designated download when it is idle (the QML calls it when the designated
    // row is shown; not after a failure - that needs retryDesignated()).
    Q_INVOKABLE void prepareDesignated();
    // [Try again] after a failed designated download.
    Q_INVOKABLE void retryDesignated();
    Q_INVOKABLE void cancelDesignated();

    // The loaded source when it fits the kind (Ready), else nullptr.
    [[nodiscard]] const LoadedSource* readySource() const;
    // The ready source as the LTE update procedure's input (a modem zip, an LTE bundle or an
    // image; allowUicr as chosen); nullopt while nothing is ready (ADR-0494).
    [[nodiscard]] std::optional<device::LteUpdateProcedure::Source> lteUpdateSource() const;
    // The loaded source whatever the kind (nullptr while none).
    [[nodiscard]] const LoadedSource* loadedSource() const;
    // A live language switch.
    void retranslate();

signals:
    void kindChanged();
    void sourceChanged();
    void downloadProgressChanged();
    void allowUicrChanged();
    void catalogIdErrorChanged();
    void kindSuggestionAccepted(int kind);
    void catalogInfoChanged();
    void lteSourceChanged();
    void designatedChanged();
    void binAddressChanged();
    void backupsChanged();

private:
    void loadPath(const QString& path);
    void onFileLoaded(quint64 generation, const Result<LoadedSource>& result);
    void onDownloadFinished();
    void startCatalogDownload();
    void startDesignated();
    void onDesignatedFinished(const QString& key);
    void startLookup(const QString& id);
    void onLookupFinished();
    void cancelLookup();
    void lookUpNextRecentName();
    void onRecentNameFinished();
    void setLoaded(LoadedSource loaded, QString recentSource);
    void setError(Error error);
    void setState(SourceState state);
    // After an aborted download: the loaded source again (or None).
    void restoreState();
    // The kind the loaded file belongs to, when it does not fit m_kind.
    [[nodiscard]] std::optional<Kind> mismatch() const;
    // Plan 0039: a .bin file outside the STM32 card (no kind to switch to).
    [[nodiscard]] bool binaryElsewhere() const;
    // The loaded file fits the kind (Ready).
    [[nodiscard]] bool fits() const { return !mismatch() && !binaryElsewhere(); }
    [[nodiscard]] std::optional<std::uint32_t> binStart() const;
    [[nodiscard]] const device::TargetProfile* target() const;
    // The target whose designated firmware the kind offers (lte, lrw); nullptr for other kinds.
    [[nodiscard]] const device::TargetProfile* designatedTarget() const;
    // Plan 0040: the profile of the owner's tab has the LoRaWAN module target.
    [[nodiscard]] bool lrwAvailable() const;
    // The kind the image (Intel HEX) belongs to by its address range, when it is not m_kind.
    [[nodiscard]] std::optional<Kind> hexMismatch() const;
    // Plan 0040 (B4): the designated firmware of one target (the map below).
    struct DesignatedEntry {
        DesignatedState state = DesignatedIdle;
        std::unique_ptr<firmware::DesignatedOperation> download; // running (Downloading, Loading)
        std::uint64_t done = 0;
        std::uint64_t total = 0;
        std::optional<LoadedSource> loaded; // when DesignatedReady
        std::optional<Error> error;
    };
    // The key of the current kind's entry: its target id (lte, lrw); "" for other kinds.
    [[nodiscard]] QString designatedKey() const;
    // The current kind's entry (nullptr while none, or the entries belong to another profile).
    [[nodiscard]] const DesignatedEntry* currentDesignated() const;
    [[nodiscard]] DesignatedState currentDesignatedState() const;
    // Clears (and cancels) every entry when the owner's tab has another device profile now;
    // true when an entry was cleared.
    [[nodiscard]] bool forgetDesignatedOfAnotherProfile();
    [[nodiscard]] QString catalogInfoText() const;
    // "hio-chester-push-fm v4.0.1" when the page of `id` was read, else "Catalog ID <id>".
    [[nodiscard]] QString catalogName(const QString& id) const;
    // Plan 0073 F6 (ADR-0492): the stored source of a kind that is not the current one.
    struct KindSource;
    // The current kind's source as stored (the running load or download is not part of it).
    [[nodiscard]] KindSource currentSource() const;
    // Makes `stored` the current kind's source (states other than Ready / Invalid: None).
    void restoreSource(KindSource stored);
    // Plan 0073 F8: what the catalog said about a downloaded source, kept with it (the lookup
    // info is cleared when the ID field changes).
    struct SourceMeta {
        bool catalog = false;  // downloaded from the catalog
        bool verified = false; // against the catalog page's SHA-256
        QString uploaded;      // upload date of the catalog page ("" = unknown)
    };
    // "Intel HEX · 2 MB" etc. of the loaded own file (without the catalog part).
    [[nodiscard]] QString fileDetail(const LoadedSource& loaded) const;
    struct KindSource {
        std::optional<LoadedSource> loaded;
        QString loadedName;
        QString recentSource;
        SourceMeta meta;
        std::optional<Error> error;
        SourceState state = None; // None, Ready or Invalid
        LteSource lteSource = Designated;
        bool allowUicr = false;
    };
    // One entry per Kind (bounded by the enum: AppFirmware ... LrwFirmware).
    static constexpr std::size_t kindCount = static_cast<std::size_t>(LrwFirmware) + 1;
    std::array<KindSource, kindCount> m_kindSources;

    FirmwareServices& m_services;
    std::function<const device::DeviceProfile*()> m_profile;
    RecentSourcesModel* m_recent = nullptr; // child
    Kind m_kind = AppFirmware;
    SourceState m_state = None;     // of the own file / catalog download
    std::uint64_t m_generation = 0; // of the pending load
    std::unique_ptr<firmware::CatalogOperation> m_download;
    QString m_downloadId;
    bool m_downloadWaitsForLookup = false; // review F1: the download waits for the page's hash
    qreal m_downloadProgress = -1;
    std::optional<LoadedSource> m_loaded;
    SourceMeta m_loadedMeta;  // of m_loaded
    SourceMeta m_pendingMeta; // of the running load / download
    bool m_advanced = true;   // plan 0073 F4 (setAdvanced)
    QString m_loadedName;     // file name or "Catalog ID <id>"
    QString m_pendingName;    // of the running load / download
    QString m_recentSource;   // path or "catalog:<id>" of m_loaded
    std::optional<Error> m_error;
    bool m_allowUicr = false;
    QString m_catalogIdError;
    // Plan 0039: the STM32 chip of the tab and the .bin start address text.
    QString m_stm32Target;
    QString m_binAddress = QStringLiteral("0x08000000");
    // 0021: the designated LTE firmware.
    LteSource m_lteSource = Designated;
    // Plan 0040 (B4): the designated firmware per target id. Bounded: keys are only the targets of
    // the kinds with designated firmware (targetIdFor(LteFirmware), targetIdFor(LrwFirmware)) that
    // have designatedFirmware in the profile - at most 2 entries.
    std::map<QString, DesignatedEntry> m_designated;
    // The profile the entries belong to (non-owning; the static ProfileRegistry entry).
    const device::DeviceProfile* m_designatedProfile = nullptr;
    // 0021: the catalog page of the ID in the field.
    std::unique_ptr<firmware::LookupOperation> m_lookup;
    // ADR-0385: the background name lookup of the Recent list (bounded: maxNameLookups).
    std::unique_ptr<firmware::LookupOperation> m_nameLookup;
    QString m_nameLookupId;
    QStringList m_namesTried; // the IDs looked up in this run (<= maxNameLookups)
    // ADR-0381, plan 0073 F7: the copies of m_deviceSerial (the first m_ownBackups, <= keepFiles;
    // none while the serial is empty), then the other devices' copies among the newest keepFiles
    // of the folder: <= 2 * keepFiles entries.
    QString m_deviceSerial;
    std::filesystem::path m_backupDirectory;
    std::vector<device::ApplicationBackup::Entry> m_backups;
    std::size_t m_ownBackups = 0;
    QString m_lookupId;
    QString m_lookupState = QStringLiteral("none");
    std::unique_ptr<firmware::CatalogInfo> m_info; // of m_lookupId when found
};

} // namespace hwio::gui
