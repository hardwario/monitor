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
#include "hwio/stickerdb/sticker_database.h"
#include "hwio/stickerdb/sticker_database_host.h"
#include "hwio/stickerdb/types.h"
#include "settings_store.h"
#include "viewmodels/error_info.h"

#include <QDir>
#include <QLoggingCategory>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QStringLiteral>
#include <QtTypes>

#include <chrono>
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
