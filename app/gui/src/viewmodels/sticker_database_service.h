#pragma once

// StickerDatabaseService - the GUI's access to the database of saved STICKERs (plan 0068 phase C,
// ADR-0463..0468). Replaces the key file of plan 0042 (StickerKeyFile, setting sticker/keysFile).
//
// Owns the process's one stickerdb::StickerDatabaseHost (created with the service; the database
// itself is opened on the host's thread by the first request - a STICKER placed on the reader,
// the Settings → STICKER status, the one-time import). The GUI thread never waits for it: every
// request returns a future that this service polls with a timer (pollInterval while anything is
// pending) and whose result it hands to the caller's callback on the GUI thread - unless the
// callback's context object was destroyed first.
//
// Keys leave this class only as sticker::DeviceKeys (SecretKey clones) in findKeys() callbacks,
// for the STICKER tab that hands them to the session's worker; QML sees only counts, where the
// keys are protected and errors (never a key).
//
// D22: migrateKeyFile() imports a key file still set in the settings (sticker/keysFile) once into
// an empty database with "use the file's keys", shows the one-time notice and removes the setting
// (kept when the database cannot be opened, for the next start).
//
// Ownership: a child of AppViewModel (property `stickers`). GUI thread only (mcpAccess() hands the
// MCP tools functions that are thread-safe).

#include "hwio/core/error.h"
#include "hwio/core/result.h"
#include "hwio/crypto/secret_key.h"
#include "hwio/mcp/tools/tools_context.h"
#include "hwio/sticker/key_provider.h"
#include "hwio/sticker/proto/messages.h"
#include "hwio/stickerdb/sticker_database_host.h"
#include "hwio/stickerdb/types.h"
#include "viewmodels/error_info.h"

#include <QObject>
#include <QPointer>
#include <QString>
#include <QTimer>
#include <QtQmlIntegration>

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <future>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace hwio::gui {

class SettingsStore;

class StickerDatabaseService : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Owned by AppViewModel")

    // "Saved STICKERs: 128 (with a key: 117)", "" before refresh() answered, or the error's
    // message when the database cannot be opened.
    Q_PROPERTY(QString statusText READ statusText NOTIFY changed)
    // "System keychain" / "Key file in Monitor's data folder — less protected" / "" (none yet).
    Q_PROPERTY(QString protectionText READ protectionText NOTIFY changed)
    Q_PROPERTY(bool lessProtected READ lessProtected NOTIFY changed)
    Q_PROPERTY(hwio::gui::ErrorInfo error READ error NOTIFY changed)
    // D22: the one-time notice of the key-file import ("" when there is none).
    Q_PROPERTY(QString notice READ notice NOTIFY changed)
    // Plan 0068 phase D, Settings → STICKER:
    // "Protect with the system keychain" is offered (the keys are in the key file).
    Q_PROPERTY(bool canProtectWithKeychain READ canProtectWithKeychain NOTIFY changed)
    // D12: "Last export with keys: 2026-11-30 — keys added or changed since: 5" / "No export
    // with keys yet." / "" (no database).
    Q_PROPERTY(QString lastExportText READ lastExportText NOTIFY changed)
    // True when keys were added or changed since the last export with keys (or none was made).
    Q_PROPERTY(bool exportReminder READ exportReminder NOTIFY changed)
    // Change-log retention in days: 0 (Off: no age limit), 30, 60, 90 (setting
    // sticker/logRetentionDays, default 90).
    Q_PROPERTY(int retentionDays READ retentionDays WRITE setRetentionDays NOTIFY changed)
    // ADR-0469: the batch result sound (setting sticker/batchSound, default off).
    Q_PROPERTY(bool batchSound READ batchSound WRITE setBatchSound NOTIFY changed)

public:
    static constexpr std::chrono::milliseconds pollInterval{15};
    // Requests waiting for their result (more are refused with internal.queue_full; the host's
    // queue holds stickerdb::StickerDatabaseHost::queueCapacity).
    static constexpr std::size_t maxPending = 256;

    using HostOptions = std::function<stickerdb::StickerDatabaseHost::Options()>;

    // Plan 0068 phase D: the change-log retention (0 = Off, 30, 60, 90 days). The CLI reads the
    // same key of the shared settings file (stickerdb::retentionSettingKey).
    static constexpr const char* retentionKey = stickerdb::retentionSettingKey.data();
    static constexpr int defaultRetentionDays = stickerdb::defaultRetentionDays;
    [[nodiscard]] static stickerdb::Retention retentionOf(int days) noexcept;
    // The keys sticker/logRetentionDays (and, with StickerBatchViewModel, sticker/batchSound).
    static void registerKeys(SettingsStore& store);

    // `options` null: no database in this process (every request fails with
    // stickerdb.unavailable) - tests of other parts.
    StickerDatabaseService(const HostOptions& options, QObject* parent);
    ~StickerDatabaseService() override;
    StickerDatabaseService(const StickerDatabaseService&) = delete;
    StickerDatabaseService& operator=(const StickerDatabaseService&) = delete;
    StickerDatabaseService(StickerDatabaseService&&) = delete;
    StickerDatabaseService& operator=(StickerDatabaseService&&) = delete;

    [[nodiscard]] QString statusText() const;
    [[nodiscard]] QString protectionText() const;
    [[nodiscard]] bool lessProtected() const;
    [[nodiscard]] ErrorInfo error() const { return m_error; }
    [[nodiscard]] QString notice() const { return m_notice; }
    [[nodiscard]] bool canProtectWithKeychain() const;
    [[nodiscard]] QString lastExportText() const;
    [[nodiscard]] bool exportReminder() const;
    [[nodiscard]] const std::optional<stickerdb::DatabaseInfo>& info() const noexcept {
        return m_info;
    }
    [[nodiscard]] int retentionDays() const;
    void setRetentionDays(int days);
    [[nodiscard]] bool batchSound() const;
    void setBatchSound(bool on);

    // The settings the section reads and writes (sticker_pages.cpp; null in tests of other
    // parts: the defaults).
    void setSettings(SettingsStore* store);

    // Reads the counts and the key protection again (Settings → STICKER).
    Q_INVOKABLE void refresh();
    Q_INVOKABLE void dismissNotice();
    // ADR-0464: re-encrypts the keys under a new master key in the system keychain; the result
    // is a toast (toastRequested) and the protection line.
    Q_INVOKABLE void protectWithKeychain();

    // D22, at the start of the application.
    void migrateKeyFile(SettingsStore& settings);

    // ---- C++ (GUI thread; `done` runs on the GUI thread, never when `context` is gone) --------
    using KeysDone = std::function<void(Result<std::optional<sticker::DeviceKeys>>)>;
    using StatusDone = std::function<void(Status)>;
    void findKeys(std::uint32_t serial, QObject* context, KeysDone done);
    // ADR-0344 / ADR-0463: stageNewSecret answers only after the new key is saved durably.
    void stageNewSecret(std::uint32_t serial, crypto::SecretKey next, QObject* context,
                        StatusDone done);
    void commitNewSecret(std::uint32_t serial, QObject* context, StatusDone done);
    void rollbackNewSecret(std::uint32_t serial, QObject* context, StatusDone done);
    // ADR-0466: not waited for; a failure is logged.
    void recordRead(std::uint32_t serial, const sticker::proto::BasicInfo& basic,
                    std::optional<sticker::proto::ConfigValues> config);
    void recordResult(std::uint32_t serial, std::string resultId,
                      std::optional<sticker::proto::ConfigValues> written);

    // ---- the Saved STICKERs page (plan 0068 D1, D2) ---------------------------------------------
    // Every mutating request that succeeds refresh()es and emits databaseChanged(); keysChanged()
    // too when keys may have been added.
    using ListDone = std::function<void(Result<std::vector<stickerdb::StickerSummary>>)>;
    void list(stickerdb::ListQuery query, QObject* context, ListDone done);
    // Add… / "Add its key…": the row is created when missing (an existing row, such as one a
    // read recorded without a key, is kept); a non-empty name and the tags are set, and the keys
    // given. A secret key that would replace a saved one needs `replaceKey` (else
    // AddOutcome::KeyExists, nothing changed); an unfinished key change is never touched
    // (usage.invalid_argument).
    enum class AddOutcome : std::uint8_t { Added, Updated, KeyExists };
    struct AddRequest {
        std::uint32_t serial = 0;
        std::string name;
        std::vector<std::string> tags;
        std::optional<crypto::SecretKey> secretKey;
        std::optional<crypto::SecretKey> vendorKey;
        bool replaceKey = false;
    };
    void addSticker(AddRequest request, QObject* context,
                    std::function<void(Result<AddOutcome>)> done);
    void rename(std::uint32_t serial, std::string name, QObject* context, StatusDone done);
    void setTags(std::uint32_t serial, std::vector<std::string> tags, QObject* context,
                 StatusDone done);
    void remove(std::vector<std::uint32_t> serials, QObject* context,
                std::function<void(Result<std::size_t>)> done);
    void changeLog(std::uint32_t serial, QObject* context,
                   std::function<void(Result<std::vector<stickerdb::LogEntry>>)> done);
    using PlanDone = std::function<void(Result<std::shared_ptr<const stickerdb::ImportPlan>>)>;
    void planImport(std::filesystem::path file, QObject* context, PlanDone done);
    void applyImport(std::shared_ptr<const stickerdb::ImportPlan> plan,
                     stickerdb::KeyConflictChoice choice, QObject* context,
                     std::function<void(Result<stickerdb::ImportResult>)> done);
    void exportCsv(std::filesystem::path file, stickerdb::ExportOptions options, QObject* context,
                   std::function<void(Result<stickerdb::ExportResult>)> done);

    // The MCP tools' only access (ADR-0466): key lookup and recordRead, both thread-safe.
    [[nodiscard]] std::shared_ptr<mcp::tools::StickerKeyAccess> mcpAccess();
    // Plan 0068 E2: the host for the Doctor checks (they run on the diagnostics thread; the host
    // is thread-safe).
    [[nodiscard]] std::shared_ptr<stickerdb::StickerDatabaseHost> host() const { return m_host; }

#ifdef HWIO_STICKERDB_TEST_KEYS
    // Test builds only (D7, D18: not compiled into a packaged build): the keys come from the key
    // CSV `file` (ADR-0468; empty: the database again); keysChanged() follows.
    void setTestKeyFile(const std::filesystem::path& file);
#endif

    // Requests not answered yet (tests).
    [[nodiscard]] std::size_t pendingCount() const noexcept { return m_pending.size(); }

    void retranslate();

signals:
    void changed();
    // Keys may have been added (an import): STICKERs without a key are looked up again.
    void keysChanged();
    // D22: the one-time notice, once (AppViewModel shows it as a toast; `notice` keeps it for
    // Settings → STICKER until dismissed).
    void noticeShown(const QString& text);
    // A row, a key or the change log may have changed (the Saved STICKERs page reloads).
    void databaseChanged();
    // A short result for the user (AppViewModel shows it as a toast).
    void toastRequested(const QString& text);

private:
    struct Pending {
        // Delivers the result when it is ready; true when done (removed).
        std::function<bool()> deliver;
    };

    template <class T>
    void track(std::future<Result<T>> future, QObject* context,
               std::function<void(Result<T>)> done);
    void poll();
    void onInfo(Result<stickerdb::DatabaseInfo> info);
    // After a mutating request: refresh(), databaseChanged() (and keysChanged() when `keys`).
    void afterChange(bool keys);

    // Shared with the MCP tools' access (mcpAccess()), so a tool call that outlives the service
    // never reaches a destroyed host.
    std::shared_ptr<stickerdb::StickerDatabaseHost> m_host;
    std::vector<Pending> m_pending; // at most maxPending
    QTimer m_poll;
    std::optional<stickerdb::DatabaseInfo> m_info;
    std::optional<Error> m_errorSource; // kept to translate again
    ErrorInfo m_error;
    QString m_notice;
    // D22 notice, kept to translate again.
    std::optional<stickerdb::KeyFileImport> m_imported;
    QString m_importedFile;
    QPointer<SettingsStore> m_settings;
    bool m_protecting = false;
};

} // namespace hwio::gui
