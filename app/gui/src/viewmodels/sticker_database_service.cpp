#include "viewmodels/sticker_database_service.h"

#include "gui_log.h"
#include "hwio/core/error.h"
#include "hwio/core/json.h"
#include "hwio/core/result.h"
#include "hwio/core/settings.h"
#include "hwio/crypto/secret_key.h"
#include "hwio/mcp/tools/tools_context.h"
#include "hwio/sticker/key_provider.h"
#include "hwio/sticker/proto/messages.h"
#include "hwio/stickerdb/csv_transfer.h"
#include "hwio/stickerdb/sticker_database.h"
#include "hwio/stickerdb/sticker_database_host.h"
#include "hwio/stickerdb/types.h"
#include "settings_store.h"
#include "viewmodels/error_info.h"

#include <QDateTime>
#include <QDir>
#include <QLoggingCategory>
#include <QMetaType>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QStringLiteral>
#include <QVariant>
#include <QtTypes>

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <functional>
#include <future>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace hwio::gui {

namespace {

// The setting of plan 0042's key file (removed by plan 0068, D22).
constexpr std::string_view oldKeyFileSetting = "sticker/keysFile";

void logFailure(const char* what, const Status& status) {
    if (!status) {
        qCWarning(lcGui).noquote()
            << "Saved STICKERs:" << what << "failed:" << toQString(idOf(status.error().code))
            << toQString(status.error().detail);
    }
}

using AddRequest = StickerDatabaseService::AddRequest;
using AddOutcome = StickerDatabaseService::AddOutcome;

// The name (if given) and the appended tags of a row that is already saved. Host thread.
Status updateSavedRow(stickerdb::StickerDatabase& db, const AddRequest& r,
                      const stickerdb::StickerSummary& found) {
    if (!r.name.empty()) {
        if (Status renamed = stickerdb::takeResult(db.rename(r.serial, r.name)); !renamed) {
            return renamed;
        }
    }
    if (r.tags.empty()) {
        return {};
    }
    std::vector<std::string> tags = found.tags;
    tags.insert(tags.end(), r.tags.begin(), r.tags.end());
    return stickerdb::takeResult(db.setTags(r.serial, std::move(tags)));
}

// StickerDatabaseService::addSticker() on the host thread.
Result<AddOutcome> addOnTheHost(stickerdb::StickerDatabase& db, AddRequest& r) {
    Result<std::optional<stickerdb::StickerSummary>> found =
        stickerdb::takeResult(db.find(r.serial));
    if (!found) {
        return std::unexpected(std::move(found).error());
    }
    const bool keys = r.secretKey.has_value() || r.vendorKey.has_value();
    if (*found && keys && (*found)->keyState == stickerdb::KeyState::KeyChangeNotFinished) {
        return std::unexpected(
            makeError(ErrorCode::UsageInvalidArgument,
                      "the key change of this STICKER is not finished: its keys are not replaced"));
    }
    if (*found && r.secretKey && (*found)->keyState == stickerdb::KeyState::KeySaved &&
        !r.replaceKey) {
        return AddOutcome::KeyExists;
    }
    const Status row = *found ? updateSavedRow(db, r, **found)
                              : stickerdb::takeResult(db.add(stickerdb::NewSticker{
                                    .serial = r.serial, .name = r.name, .tags = r.tags}));
    if (!row) {
        return std::unexpected(row.error());
    }
    if (keys) {
        if (Status set = stickerdb::takeResult(
                db.setKeys(r.serial, std::move(r.secretKey), std::move(r.vendorKey)));
            !set) {
            return std::unexpected(std::move(set).error());
        }
    }
    return *found ? AddOutcome::Updated : AddOutcome::Added;
}

} // namespace

StickerDatabaseService::StickerDatabaseService(const HostOptions& options, QObject* parent)
    : QObject(parent), m_host(std::make_shared<stickerdb::StickerDatabaseHost>(
                           options ? options() : stickerdb::StickerDatabaseHost::Options{})) {
    m_poll.setInterval(pollInterval);
    connect(&m_poll, &QTimer::timeout, this, &StickerDatabaseService::poll);
}

StickerDatabaseService::~StickerDatabaseService() {
    m_poll.stop();
    m_pending.clear();
    m_host.reset(); // the last owner stops and joins the host thread; the database closes there
}

template <class T>
void StickerDatabaseService::track(std::future<Result<T>> future, QObject* context,
                                   std::function<void(Result<T>)> done) {
    if (m_pending.size() >= maxPending) {
        if (done) {
            done(std::unexpected(
                makeError(ErrorCode::InternalQueueFull, "saved STICKERs: too many requests")));
        }
        return;
    }
    auto shared = std::make_shared<std::future<Result<T>>>(std::move(future));
    const bool contextless = context == nullptr;
    m_pending.push_back(Pending{.deliver = [shared, guard = QPointer<QObject>(context), contextless,
                                            done = std::move(done)]() -> bool {
        if (shared->wait_for(std::chrono::seconds(0)) != std::future_status::ready) {
            return false;
        }
        Result<T> result = stickerdb::takeResult(std::move(*shared));
        if (done && (contextless || guard)) {
            done(std::move(result));
        }
        return true;
    }});
    if (!m_poll.isActive()) {
        m_poll.start();
    }
}

void StickerDatabaseService::poll() {
    // A callback may add requests: deliver from a moved-out list, keep what is not ready.
    std::vector<Pending> pending = std::move(m_pending);
    m_pending.clear();
    std::vector<Pending> waiting;
    for (Pending& p : pending) {
        if (!p.deliver()) {
            waiting.push_back(std::move(p));
        }
    }
    for (Pending& p : m_pending) { // added by the callbacks
        waiting.push_back(std::move(p));
    }
    m_pending = std::move(waiting);
    if (m_pending.empty()) {
        m_poll.stop();
    }
}

QString StickerDatabaseService::statusText() const {
    if (m_error.valid()) {
        return m_error.message();
    }
    if (!m_info) {
        return {};
    }
    return tr("Saved STICKERs: %1 (with a key: %2)")
        .arg(static_cast<qulonglong>(m_info->stickers))
        .arg(static_cast<qulonglong>(m_info->withKey));
}

QString StickerDatabaseService::protectionText() const {
    if (!m_info) {
        return {};
    }
    switch (m_info->keySource) {
    case stickerdb::KeySource::Keychain:
        return tr("The keys are protected by the system keychain.");
    case stickerdb::KeySource::File:
        return tr("The keys are protected by a key file in Monitor's data folder — less "
                  "protected than the system keychain.");
    case stickerdb::KeySource::None:
        break;
    }
    return {};
}

bool StickerDatabaseService::canProtectWithKeychain() const {
    return m_info && m_info->keySource == stickerdb::KeySource::File && !m_protecting;
}

QString StickerDatabaseService::lastExportText() const {
    if (!m_info || m_info->stickers == 0) {
        return {};
    }
    if (!m_info->lastExportWithKeys) {
        return tr("No export with keys yet. Export the saved STICKERs with their keys and keep "
                  "the file safe: without it, a lost database means lost keys.");
    }
    const QString date =
        QDateTime::fromSecsSinceEpoch(std::chrono::duration_cast<std::chrono::seconds>(
                                          m_info->lastExportWithKeys->time_since_epoch())
                                          .count())
            .toLocalTime()
            .toString(QStringLiteral("yyyy-MM-dd"));
    if (m_info->keysChangedSinceExport == 0) {
        return tr("Last export with keys: %1").arg(date);
    }
    return tr("Last export with keys: %1 — keys added or changed since: %2")
        .arg(date)
        .arg(static_cast<qulonglong>(m_info->keysChangedSinceExport));
}

bool StickerDatabaseService::exportReminder() const {
    return m_info && m_info->withKey > 0 &&
           (!m_info->lastExportWithKeys || m_info->keysChangedSinceExport > 0);
}

stickerdb::Retention StickerDatabaseService::retentionOf(int days) noexcept {
    switch (days) {
    case 0:
        return stickerdb::Retention::Off;
    case 30:
        return stickerdb::Retention::Days30;
    case 60:
        return stickerdb::Retention::Days60;
    default:
        return stickerdb::Retention::Days90;
    }
}

void StickerDatabaseService::registerKeys(SettingsStore& store) {
    const std::array keys{SettingKey{.path = QString::fromLatin1(retentionKey),
                                     .type = QMetaType::Int,
                                     .defaultValue = defaultRetentionDays,
                                     .validator = [](const QVariant& value) {
                                         const int days = value.toInt();
                                         return days == 0 || days == 30 || days == 60 || days == 90;
                                     }}};
    store.registerKeys(keys);
}

void StickerDatabaseService::setSettings(SettingsStore* store) {
    m_settings = store;
    changed(); // signal
}

int StickerDatabaseService::retentionDays() const {
    if (!m_settings || !m_settings->isRegistered(QString::fromLatin1(retentionKey))) {
        return defaultRetentionDays;
    }
    return m_settings->value(QString::fromLatin1(retentionKey)).toInt();
}

void StickerDatabaseService::setRetentionDays(int days) {
    if (days != 0 && days != 30 && days != 60 && days != 90) {
        return;
    }
    if (m_settings) {
        if (Status saved = m_settings->setValue(QString::fromLatin1(retentionKey), days); !saved) {
            logFailure("saving the change-log retention", saved);
            return;
        }
    }
    // The database prunes every change log at once (ADR-0466).
    const stickerdb::Retention retention = retentionOf(days);
    track<void>(m_host->run<void>([retention](stickerdb::StickerDatabase& db) {
        return stickerdb::takeResult(db.setRetention(retention));
    }),
                this, [this](const Status& status) {
                    logFailure("setting the change-log retention", status);
                    if (status) {
                        databaseChanged(); // signal
                    }
                });
    changed(); // signal
}

bool StickerDatabaseService::batchSound() const {
    // sticker/batchSound is registered by StickerBatchViewModel::registerKeys.
    constexpr const char* key = "sticker/batchSound";
    return m_settings && m_settings->isRegistered(QString::fromLatin1(key)) &&
           m_settings->value(QString::fromLatin1(key)).toBool();
}

void StickerDatabaseService::setBatchSound(bool on) {
    constexpr const char* key = "sticker/batchSound";
    if (m_settings && on != batchSound()) {
        logFailure("saving the batch sound", m_settings->setValue(QString::fromLatin1(key), on));
        changed(); // signal
    }
}

void StickerDatabaseService::protectWithKeychain() {
    if (!canProtectWithKeychain()) {
        return;
    }
    m_protecting = true;
    changed(); // signal
    track<void>(m_host->run<void>([](stickerdb::StickerDatabase& db) {
        return stickerdb::takeResult(db.protectWithKeychain());
    }),
                this, [this](const Status& status) {
                    m_protecting = false;
                    if (status) {
                        toastRequested(tr("The saved keys are now protected by the system "
                                          "keychain.")); // signal
                        afterChange(false);
                    } else {
                        logFailure("protecting with the keychain", status);
                        toastRequested(ErrorInfo(status.error()).message()); // signal
                        refresh();
                    }
                });
}

void StickerDatabaseService::afterChange(bool keys) {
    refresh();
    databaseChanged(); // signal
    if (keys) {
        keysChanged(); // signal
    }
}

void StickerDatabaseService::list(stickerdb::ListQuery query, QObject* context, ListDone done) {
    track<std::vector<stickerdb::StickerSummary>>(
        m_host->run<std::vector<stickerdb::StickerSummary>>(
            [query = std::move(query)](stickerdb::StickerDatabase& db) {
                return stickerdb::takeResult(db.list(query));
            }),
        context, std::move(done));
}

void StickerDatabaseService::addSticker(AddRequest request, QObject* context,
                                        std::function<void(Result<AddOutcome>)> done) {
    auto shared = std::make_shared<AddRequest>(std::move(request));
    track<AddOutcome>(m_host->run<AddOutcome>([shared](stickerdb::StickerDatabase& db) {
        return addOnTheHost(db, *shared);
    }),
                      context, [this, done = std::move(done)](Result<AddOutcome> outcome) {
                          if (outcome && *outcome != AddOutcome::KeyExists) {
                              afterChange(true);
                          }
                          if (done) {
                              done(std::move(outcome));
                          }
                      });
}

void StickerDatabaseService::rename(std::uint32_t serial, std::string name, QObject* context,
                                    StatusDone done) {
    track<void>(m_host->run<void>([serial, name = std::move(name)](stickerdb::StickerDatabase& db) {
        return stickerdb::takeResult(db.rename(serial, name));
    }),
                context, [this, done = std::move(done)](const Status& status) {
                    if (status) {
                        afterChange(false);
                    }
                    if (done) {
                        done(status);
                    }
                });
}

void StickerDatabaseService::setTags(std::uint32_t serial, std::vector<std::string> tags,
                                     QObject* context, StatusDone done) {
    track<void>(m_host->run<void>([serial, tags = std::move(tags)](stickerdb::StickerDatabase& db) {
        return stickerdb::takeResult(db.setTags(serial, tags));
    }),
                context, [this, done = std::move(done)](const Status& status) {
                    if (status) {
                        afterChange(false);
                    }
                    if (done) {
                        done(status);
                    }
                });
}

void StickerDatabaseService::remove(std::vector<std::uint32_t> serials, QObject* context,
                                    std::function<void(Result<std::size_t>)> done) {
    track<std::size_t>(
        m_host->run<std::size_t>([serials = std::move(serials)](stickerdb::StickerDatabase& db) {
            return stickerdb::takeResult(db.remove(serials));
        }),
        context, [this, done = std::move(done)](Result<std::size_t> removed) {
            if (removed) {
                afterChange(false);
            }
            if (done) {
                done(std::move(removed));
            }
        });
}

void StickerDatabaseService::changeLog(
    std::uint32_t serial, QObject* context,
    std::function<void(Result<std::vector<stickerdb::LogEntry>>)> done) {
    track<std::vector<stickerdb::LogEntry>>(
        m_host->run<std::vector<stickerdb::LogEntry>>([serial](stickerdb::StickerDatabase& db) {
            return stickerdb::takeResult(db.changeLog(serial));
        }),
        context, std::move(done));
}

void StickerDatabaseService::planImport(std::filesystem::path file, QObject* context,
                                        PlanDone done) {
    track<std::shared_ptr<const stickerdb::ImportPlan>>(m_host->planImportFile(std::move(file)),
                                                        context, std::move(done));
}

void StickerDatabaseService::applyImport(
    std::shared_ptr<const stickerdb::ImportPlan> plan, stickerdb::KeyConflictChoice choice,
    QObject* context, std::function<void(Result<stickerdb::ImportResult>)> done) {
    track<stickerdb::ImportResult>(
        m_host->run<stickerdb::ImportResult>(
            [plan = std::move(plan), choice](stickerdb::StickerDatabase& db) {
                return stickerdb::takeResult(db.applyImport(plan, choice));
            }),
        context, [this, done = std::move(done)](Result<stickerdb::ImportResult> result) {
            if (result) {
                afterChange(true);
            }
            if (done) {
                done(std::move(result));
            }
        });
}

void StickerDatabaseService::exportCsv(std::filesystem::path file, stickerdb::ExportOptions options,
                                       QObject* context,
                                       std::function<void(Result<stickerdb::ExportResult>)> done) {
    track<stickerdb::ExportResult>(
        m_host->run<stickerdb::ExportResult>(
            [file = std::move(file), options = std::move(options)](stickerdb::StickerDatabase& db) {
                return stickerdb::takeResult(db.exportCsv(file, options));
            }),
        context, [this, done = std::move(done)](Result<stickerdb::ExportResult> result) {
            if (result) {
                refresh(); // the "last export with keys" line
            }
            if (done) {
                done(std::move(result));
            }
        });
}

bool StickerDatabaseService::lessProtected() const {
    return m_info && m_info->keySource == stickerdb::KeySource::File;
}

void StickerDatabaseService::refresh() {
    track<stickerdb::DatabaseInfo>(
        m_host->run<stickerdb::DatabaseInfo>(
            [](stickerdb::StickerDatabase& db) { return stickerdb::takeResult(db.info()); }),
        this, [this](Result<stickerdb::DatabaseInfo> info) { onInfo(std::move(info)); });
}

void StickerDatabaseService::onInfo(Result<stickerdb::DatabaseInfo> info) {
    if (info) {
        m_info = *info;
        m_error = ErrorInfo();
    } else {
        m_info.reset();
        m_error = ErrorInfo(info.error());
    }
    changed(); // signal
}

void StickerDatabaseService::dismissNotice() {
    if (!m_notice.isEmpty()) {
        m_notice.clear();
        m_imported.reset();
        changed(); // signal
    }
}

void StickerDatabaseService::migrateKeyFile(SettingsStore& settings) {
    const Settings* raw = settings.settings();
    if (raw == nullptr) {
        return;
    }
    const std::filesystem::path file = raw->get(
        hwio::SettingKey<std::filesystem::path>{.path = oldKeyFileSetting, .defaultValue = {}});
    if (file.empty()) {
        return;
    }
    const QPointer<SettingsStore> store(&settings);
    track<stickerdb::KeyFileImport>(
        m_host->importKeyFileOnce(file), this,
        [this, store, file](Result<stickerdb::KeyFileImport> imported) {
            if (!imported) {
                // The database cannot be opened: the setting stays for the next start.
                logFailure("key file import", Status(std::unexpected(imported.error())));
                return;
            }
            m_imported = *imported;
            m_importedFile = QDir::toNativeSeparators(QString::fromStdU16String(file.u16string()));
            retranslate();
            noticeShown(m_notice); // signal
            qCInfo(lcGui) << "Saved STICKERs: key file import:"
                          << static_cast<int>(imported->outcome) << imported->stickers;
            if (store) {
                if (Status removed = store->removeGroup(QString::fromLatin1(oldKeyFileSetting));
                    !removed) {
                    logFailure("removing sticker/keysFile", removed);
                }
            }
            if (imported->outcome == stickerdb::KeyFileImport::Outcome::Imported) {
                keysChanged(); // signal
            }
            refresh();
        });
}

void StickerDatabaseService::findKeys(std::uint32_t serial, QObject* context, KeysDone done) {
    track<std::optional<sticker::DeviceKeys>>(m_host->findKeys(serial), context, std::move(done));
}

void StickerDatabaseService::stageNewSecret(std::uint32_t serial, crypto::SecretKey next,
                                            QObject* context, StatusDone done) {
    track<void>(m_host->stageNewSecret(serial, std::move(next)), context, std::move(done));
}

void StickerDatabaseService::commitNewSecret(std::uint32_t serial, QObject* context,
                                             StatusDone done) {
    track<void>(m_host->commitNewSecret(serial), context, std::move(done));
}

void StickerDatabaseService::rollbackNewSecret(std::uint32_t serial, QObject* context,
                                               StatusDone done) {
    track<void>(m_host->rollbackNewSecret(serial), context, std::move(done));
}

void StickerDatabaseService::recordRead(std::uint32_t serial,
                                        const sticker::proto::BasicInfo& basic,
                                        std::optional<sticker::proto::ConfigValues> config) {
    track<void>(m_host->recordRead(serial, basic, std::move(config)), nullptr,
                [](const Status& status) { logFailure("recording a read", status); });
}

void StickerDatabaseService::recordResult(std::uint32_t serial, std::string resultId,
                                          std::optional<sticker::proto::ConfigValues> written) {
    track<void>(m_host->recordResult(serial, std::move(resultId), std::move(written)), nullptr,
                [](const Status& status) { logFailure("recording a result", status); });
}

std::shared_ptr<mcp::tools::StickerKeyAccess> StickerDatabaseService::mcpAccess() {
    // The functions share the host. Results of recordRead are not waited for here: the host's
    // own queue bounds them.
    const std::shared_ptr<stickerdb::StickerDatabaseHost> host = m_host;
    return std::make_shared<mcp::tools::StickerKeyAccess>(mcp::tools::StickerKeyAccess{
        .findKeys = [host](std::uint32_t serial) { return host->findKeys(serial); },
        .recordRead =
            [host](const sticker::proto::BasicInfo& basic) {
                (void)host->recordRead(basic.serialNumber, basic, std::nullopt);
            }});
}

#ifdef HWIO_STICKERDB_TEST_KEYS
void StickerDatabaseService::setTestKeyFile(const std::filesystem::path& file) {
    track<void>(m_host->setTestKeyFile(file), this, [this](const Status& /*status*/) {
        keysChanged(); // signal
    });
}
#endif

void StickerDatabaseService::retranslate() {
    if (m_imported) {
        switch (m_imported->outcome) {
        case stickerdb::KeyFileImport::Outcome::Imported:
            m_notice = tr("Your STICKER key file %1 was imported into Monitor's database of saved "
                          "STICKERs. STICKERs imported: %2. The file was not changed.")
                           .arg(m_importedFile)
                           .arg(static_cast<qulonglong>(m_imported->stickers));
            break;
        case stickerdb::KeyFileImport::Outcome::NotEmpty:
            m_notice = tr("Your STICKER key file %1 was not imported: Monitor's database of saved "
                          "STICKERs already has STICKERs. The file was not changed.")
                           .arg(m_importedFile);
            break;
        case stickerdb::KeyFileImport::Outcome::Unreadable:
            m_notice = tr("Your STICKER key file %1 could not be read, so it was not imported "
                          "into Monitor's database of saved STICKERs.")
                           .arg(m_importedFile);
            break;
        }
    }
    if (m_error.valid() || m_info) {
        refresh(); // the error texts are translated when the error is created
    }
    changed(); // signal
}

} // namespace hwio::gui
