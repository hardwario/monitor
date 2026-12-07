#include "sticker_store.h"

#include "cli_log.h"
#include "hwio/core/error.h"
#include "hwio/core/json.h"
#include "hwio/core/result.h"
#include "hwio/core/settings.h"
#include "hwio/stickerdb/sticker_database_host.h"
#include "hwio/stickerdb/types.h"

#include <QLoggingCategory>
#include <QString>
#include <QtEnvironmentVariables>

#include <filesystem>
#include <format>
#include <functional>
#include <future>
#include <iostream>
#include <memory>
#include <string>
#include <string_view>
#include <utility>

namespace hwio::cli {

namespace {

// The GUI's former setting of the key file (plan 0042; removed by plan 0068, D22).
constexpr std::string_view oldKeyFileSetting = "sticker/keysFile";

void logRecordFailure(const Status& status) {
    if (!status) {
        qCWarning(lcCli).noquote()
            << "Saved STICKERs: not recorded:" << toQString(idOf(status.error().code))
            << toQString(status.error().detail);
    }
}

} // namespace

StickerStore::StickerStore(std::function<stickerdb::StickerDatabaseHost::Options()> options)
    : m_options(std::move(options)) {}

StickerStore::~StickerStore() {
    flush();
    m_host.reset(); // closes the database on its thread, before QCoreApplication goes
}

std::shared_ptr<stickerdb::StickerDatabaseHost> StickerStore::sharedHost() {
    if (!m_host) {
        m_host = std::make_shared<stickerdb::StickerDatabaseHost>(
            m_options ? m_options() : stickerdb::StickerDatabaseHost::Options{});
    }
    return m_host;
}

stickerdb::StickerDatabaseHost& StickerStore::host() {
    if (!m_migrated) {
        m_migrated = true;
        (void)sharedHost();
        if (!qEnvironmentVariable("HWIO_STICKER_KEYS").isEmpty()) {
            std::cerr << "hwio: $HWIO_STICKER_KEYS is no longer used: the STICKER keys are kept in "
                         "Monitor's database of saved STICKERs. Import the file once with `hwio "
                         "sticker db import FILE`.\n";
        }
        migrateKeyFile();
    }
    return *m_host;
}

void StickerStore::keep(std::future<Status> record) {
    if (m_records.size() >= maxPendingRecords) {
        flush();
    }
    m_records.push_back(std::move(record));
}

void StickerStore::flush() {
    for (std::future<Status>& record : m_records) {
        logRecordFailure(stickerdb::takeResult(std::move(record)));
    }
    m_records.clear();
}

stickerdb::Retention StickerStore::userRetention() {
    auto settings = Settings::openDefault();
    if (!settings) {
        return stickerdb::retentionFromDays(stickerdb::defaultRetentionDays);
    }
    return stickerdb::retentionFromDays(settings->get(SettingKey<int>{
        .path = stickerdb::retentionSettingKey, .defaultValue = stickerdb::defaultRetentionDays}));
}

void StickerStore::migrateKeyFile() {
    auto settings = Settings::openDefault();
    if (!settings) {
        return;
    }
    const std::filesystem::path file = settings->get(
        SettingKey<std::filesystem::path>{.path = oldKeyFileSetting, .defaultValue = {}});
    if (file.empty()) {
        return;
    }
    auto imported = stickerdb::takeResult(m_host->importKeyFileOnce(file));
    if (!imported) {
        // The database cannot be opened: the setting stays for the next run.
        qCWarning(lcCli).noquote() << "Saved STICKERs: the key file was not imported:"
                                   << toQString(imported.error().detail);
        return;
    }
    const std::string path = toUtf8(file);
    switch (imported->outcome) {
    case stickerdb::KeyFileImport::Outcome::Imported:
        std::cerr << std::format(
            "hwio: Your STICKER key file {} was imported into Monitor's database of saved "
            "STICKERs. STICKERs imported: {}. The file was not changed.\n",
            path, imported->stickers);
        break;
    case stickerdb::KeyFileImport::Outcome::NotEmpty:
        std::cerr << std::format(
            "hwio: The STICKER key file {} was not imported: the database of saved STICKERs is "
            "not empty. Import it with `hwio sticker db import FILE` if you need it.\n",
            path);
        break;
    case stickerdb::KeyFileImport::Outcome::Unreadable:
        std::cerr << std::format(
            "hwio: The STICKER key file {} could not be imported ({}). Import it with `hwio "
            "sticker db import FILE` once it can be read.\n",
            path, imported->error ? imported->error->detail : std::string());
        break;
    }
    if (Status removed = settings->remove(oldKeyFileSetting); !removed) {
        qCWarning(lcCli).noquote()
            << "Settings: sticker/keysFile not removed:" << toQString(removed.error().detail);
    } else if (Status synced = settings->sync(); !synced) {
        qCWarning(lcCli).noquote() << "Settings: not written:" << toQString(synced.error().detail);
    }
}

} // namespace hwio::cli
