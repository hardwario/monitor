#include "viewmodels/sticker/sticker_batch_view_model.h"

#include "gui_log.h"
#include "hwio/core/error.h"
#include "hwio/core/json.h"
#include "hwio/core/result.h"
#include "hwio/device/sticker_batch_change.h"
#include "hwio/hw/pcsc/types.h"
#include "hwio/sticker/formats/config_file.h"
#include "hwio/sticker/formats/config_migration.h"
#include "hwio/sticker/formats/template.h"
#include "hwio/sticker/proto/messages.h"
#include "hwio/sticker/sticker_client.h"
#include "settings_store.h"
#include "viewmodels/device_tab_view_model.h"
#include "viewmodels/error_info.h"
#include "viewmodels/sticker/sticker_files.h"
#include "viewmodels/sticker_config_view_model.h"
#include "viewmodels/sticker_database_service.h"
#include "viewmodels/sticker_tab_view_model.h"
#include "workers/nfc_service.h"

#include <QAbstractListModel>
#include <QByteArray>
#include <QDateTime>
#include <QHash>
#include <QLatin1String>
#include <QLoggingCategory>
#include <QMetaType>
#include <QModelIndex>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QStringList>
#include <QStringLiteral>
#include <QTimer>
#include <QUrl>
#include <QVariant>
#include <QtCore/qnamespace.h>
#include <QtCore/qtmetamacros.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <format>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace hwio::gui {

namespace {

namespace formats = sticker::formats;
namespace files = sticker_files;
using namespace std::chrono_literals;

constexpr auto reopenDelay = 300ms; // no tag yet: wait again

const QString stateReading = QStringLiteral("reading");
const QString stateRead = QStringLiteral("read");
const QString stateUnknown = QStringLiteral("unknown");
const QString stateUnchanged = QStringLiteral("unchanged");
const QString stateWritten = QStringLiteral("written");
const QString stateNotConfirmed = QStringLiteral("notConfirmed");
const QString stateFailed = QStringLiteral("failed");

QString stateOf(device::StickerBatchOutcome outcome) {
    switch (outcome) {
    case device::StickerBatchOutcome::Unchanged:
        return stateUnchanged;
    case device::StickerBatchOutcome::Written:
        return stateWritten;
    case device::StickerBatchOutcome::NotConfirmed:
        return stateNotConfirmed;
    case device::StickerBatchOutcome::Failed:
        break;
    }
    return stateFailed;
}

} // namespace

// ---- StickerBatchDeviceListModel ----------------------------------------------------------------

StickerBatchDeviceListModel::StickerBatchDeviceListModel(StickerBatchViewModel& owner)
    : QAbstractListModel(&owner), m_owner(owner) {}

int StickerBatchDeviceListModel::rowCount(const QModelIndex& parent) const {
    return parent.isValid() ? 0 : static_cast<int>(m_owner.rows().size());
}

QHash<int, QByteArray> StickerBatchDeviceListModel::roleNames() const {
    return {{SerialRole, "serial"}, {NameRole, "name"},     {FirmwareRole, "firmware"},
            {StateRole, "state"},   {StatusRole, "status"}, {HintRole, "hint"},
            {ReadsRole, "reads"}};
}

QVariant StickerBatchDeviceListModel::data(const QModelIndex& index, int role) const {
    if (!index.isValid() || index.row() < 0 || index.row() >= rowCount()) {
        return {};
    }
    const StickerBatchViewModel::Row& row =
        m_owner.rows().at(static_cast<std::size_t>(index.row()));
    switch (role) {
    case SerialRole:
        return row.serial ? QString::number(*row.serial) : QString();
    case NameRole:
        return row.name;
    case FirmwareRole:
        return row.firmware;
    case StateRole:
        return row.state;
    case StatusRole:
        return row.status;
    case HintRole:
        return row.hint;
    case ReadsRole:
        return row.reads;
    default:
        return {};
    }
}

void StickerBatchDeviceListModel::rowChanged(int row) { emit dataChanged(index(row), index(row)); }

void StickerBatchDeviceListModel::rowInserted(int row) {
    beginInsertRows({}, row, row);
    endInsertRows();
    emit countChanged();
}

void StickerBatchDeviceListModel::reset() {
    beginResetModel();
    endResetModel();
    emit countChanged();
}

// ---- StickerBatchViewModel ----------------------------------------------------------------------

// ADR-0466: the results of a Change run go to the database of saved STICKERs (not waited for).
class StickerBatchViewModel::Recorder final : public device::IStickerBatchRecorder {
public:
    explicit Recorder(StickerDatabaseService* stickers) : m_stickers(stickers) {}
    void recordBatchResult(const device::StickerBatchResult& result,
                           const device::StickerBatchSelection& selection) override {
        if (m_stickers.isNull()) {
            return;
        }
        if (auto record = device::batchResultRecord(result, selection)) {
            m_stickers->recordResult(record->serial, std::move(record->resultId),
                                     std::move(record->written));
        }
    }

private:
    QPointer<StickerDatabaseService> m_stickers;
};

StickerBatchViewModel::StickerBatchViewModel(DeviceTabViewModel* tab, QString busyPage,
                                             std::function<std::filesystem::path()> templatesDir,
                                             std::function<bool()> sound, QObject* parent)
    : QObject(parent), m_tab(tab), m_sticker(tab != nullptr ? tab->sticker() : nullptr),
      // Qt parent ownership: this view model.
      // NOLINTNEXTLINE(cppcoreguidelines-owning-memory)
      m_form(new StickerConfigViewModel(this, StickerConfigViewModel::BatchForm{})),
      m_busyPage(std::move(busyPage)), m_templatesDir(std::move(templatesDir)),
      m_sound(std::move(sound)),
      // Qt parent ownership: this view model.
      m_devices(new StickerBatchDeviceListModel(*this)) { // NOLINT(cppcoreguidelines-owning-memory)
    connect(m_form, &StickerConfigViewModel::changed, this, &StickerBatchViewModel::changed);
    m_recorder =
        std::make_unique<Recorder>(!m_sticker.isNull() ? m_sticker->hooks().keys : nullptr);
    if (!m_tab.isNull() && m_tab->wizard() != nullptr) {
        m_form->setAlarmWizardHost(m_tab->wizard(), QStringLiteral("sticker-batch-alarm"));
    }
    if (!m_sticker.isNull()) {
        const StickerTabViewModel::Hooks& services = m_sticker->hooks();
        // NOLINTNEXTLINE(cppcoreguidelines-owning-memory): Qt parent ownership (this).
        m_engine = new StickerTabViewModel(
            StickerTabViewModel::Hooks{
                .registry = services.registry,
                .nfc = services.nfc,
                .keys = services.keys,
                .identified =
                    [this](const sticker::proto::BasicInfo& basic) { onIdentified(basic); },
                .openFailed = [this](const Error& error) { onOpenFailed(error); },
                .tagWait = services.tagWait,
                .readerBusy = {},
                .readerHeld = {},
                // Plan 0043 (merge 2026-12-02): the engine reads only while the scan runs; it never
                // reads a placed STICKER on its own (ADR-0459 is the tab's).
                .watch = false,
                // Plan 0068: a refused key is a failed row (both modes).
                .keysRefused = [this](const Error& error) { onKeysRefused(error); },
                // Plan 0068: no saved key, or the database failed: a row too.
                .noKeys = [this](const std::optional<Error>& error) { onNoKeys(error); }},
            this);
        connect(m_engine, &StickerTabViewModel::ready, this, &StickerBatchViewModel::readCurrent);
        connect(m_engine, &StickerTabViewModel::resumed, this, &StickerBatchViewModel::readCurrent);
        connect(m_engine, &StickerTabViewModel::changed, this, &StickerBatchViewModel::changed);
        connect(m_engine, &StickerTabViewModel::changed, this,
                &StickerBatchViewModel::releaseReaderWhenFree);
        connect(m_sticker, &StickerTabViewModel::changed, this, &StickerBatchViewModel::changed);
        if (services.nfc != nullptr) {
            connect(services.nfc, &NfcService::changed, this, &StickerBatchViewModel::onReaders);
        }
    }
    if (!m_tab.isNull()) {
        connect(m_tab, &DeviceTabViewModel::busyChanged, this, &StickerBatchViewModel::changed);
    }
    refreshTemplates();
}

StickerBatchViewModel::~StickerBatchViewModel() {
    if (m_engine != nullptr) {
        m_engine->shutdown(); // no callbacks into this half-destroyed object
    }
    holdNfc(false);
}

void StickerBatchViewModel::registerKeys(SettingsStore& store) {
    const std::array keys{SettingKey{.path = QString::fromLatin1(soundKey),
                                     .type = QMetaType::Bool,
                                     .defaultValue = false,
                                     .validator = {}}};
    store.registerKeys(keys);
}

QString StickerBatchViewModel::mode() const {
    return m_change ? QStringLiteral("change") : QStringLiteral("read");
}

void StickerBatchViewModel::setMode(const QString& mode) {
    const bool change = mode == QLatin1String("change");
    if (change != m_change && !m_scanning) {
        m_change = change;
        m_status.clear();
        emit changed();
    }
}

bool StickerBatchViewModel::canStart() const {
    if (m_scanning || m_sticker.isNull() || m_engine == nullptr || m_tab.isNull() ||
        m_tab->isBusy() || full()) {
        return false;
    }
    if (m_sticker->reader().isEmpty() || m_sticker->stopping() || m_sticker->operationRunning() ||
        m_engine->stopping()) {
        return false;
    }
    // Plan 0068: something valid is selected and no alarm is being edited.
    return !m_change ||
           (m_form->valid() && !m_form->batchSelection().empty() && !m_form->alarmWizardOpen());
}

int StickerBatchViewModel::readCount() const {
    return static_cast<int>(
        std::ranges::count_if(m_rows, [](const Row& row) { return row.config.has_value(); }));
}

QString StickerBatchViewModel::statusText() const {
    if (!m_status.isEmpty()) {
        return m_status;
    }
    if (m_scanning && m_change && m_waitingForRemoval) {
        return tr("Lift the STICKER, then place the next one on the reader.");
    }
    if (m_scanning && m_change && m_rows.empty()) {
        return tr("Place the first STICKER on the reader.");
    }
    if (m_scanning) {
        return tr("Place the STICKERs on the reader one after another.");
    }
    return {};
}

void StickerBatchViewModel::refreshTemplates() {
    m_templateNames.clear();
    if (m_templatesDir) {
        const formats::TemplateStore store(m_templatesDir());
        if (auto listing = store.list(); listing) {
            for (const formats::ConfigTemplate& t : listing->templates) {
                m_templateNames.append(QString::fromStdString(t.name));
            }
        }
    }
    emit changed();
}

void StickerBatchViewModel::start() {
    if (!canStart()) {
        return;
    }
    m_run.reset();
    if (m_change) {
        auto run = device::StickerBatchChange::create(device::StickerBatchChange::Options{
            .selection = m_form->batchSelection(),
            .keys = nullptr,                // the engine looks the keys up (StickerTabViewModel)
            .recorder = m_recorder.get()}); // ADR-0466: the database of saved STICKERs
        if (!run) {
            m_error = ErrorInfo(run.error());
            emit changed();
            return;
        }
        m_run.emplace(std::move(*run));
        m_form->setLocked(true);
    }
    m_reader = m_sticker->reader();
    m_scanning = true;
    m_status.clear();
    m_error = ErrorInfo();
    m_waitingForRemoval = false;
    m_busy = true;
    m_tab->setBusy(m_busyPage, m_change ? tr("Changing STICKERs") : tr("Scanning STICKERs"),
                   m_change ? tr("STICKERs are being changed. Stop and close the tab?")
                            : tr("STICKERs are being scanned. Stop the scan and close the tab?"),
                   [this] { stop(); });
    qCInfo(lcGui) << "STICKER batch:" << (m_change ? "changing" : "scanning") << "on" << m_reader;
    holdNfc(true);
    // Plan 0043 amendment point 10 (merge 2026-12-02): no STICKER tab reads on this reader
    // automatically while the scan holds it (ADR-0459); held before the tab's session is taken.
    m_holdingReader = true;
    m_tab->holdNfcReader(this, m_reader);
    // The tab's STICKER is read first: its session goes to the scan.
    if (m_sticker->hasSession() && m_sticker->basicInfo()) {
        const sticker::proto::BasicInfo basic = *m_sticker->basicInfo();
        const bool present = m_sticker->state() == StickerTabViewModel::Ready;
        m_engine->adopt(m_sticker->takeSession(), basic);
        if (present) {
            onIdentified(basic);
        } else {
            // Its STICKER is not on the reader: the session only frees the reader.
            m_engine->cancelOperations();
            reopenLater();
        }
    } else if (!m_engine->openOn(m_reader)) {
        reopenLater();
    }
    emit changed();
}

void StickerBatchViewModel::onIdentified(const sticker::proto::BasicInfo& basic) {
    if (!m_scanning) {
        return;
    }
    // The engine keeps the session (also of a STICKER without a key: the tag leaving and the
    // next one are noticed the same way).
    if (m_engine->serial() != basic.serialNumber ||
        m_engine->state() != StickerTabViewModel::Ready) {
        m_engine->accept(basic);
    }
    const int row = rowOf(basic.serialNumber, true);
    if (row < 0) {
        m_status =
            tr("The list is full (limit: %1). Export it and clear it to go on.").arg(maxDevices);
        emit changed();
        return;
    }
    Row& r = m_rows.at(static_cast<std::size_t>(row));
    r.firmware = m_engine->firmware();
    setRow(row, stateReading, tr("Reading…"));
    // The keys are looked up in the database: readCurrent() follows on `ready` (the keys were
    // handed to the session), onNoKeys() when there is none.
}

void StickerBatchViewModel::onNoKeys(const std::optional<Error>& error) {
    const std::optional<std::uint32_t> serial = m_engine->serial();
    if (!m_scanning || !serial) {
        return;
    }
    const int row = rowOf(*serial, false);
    if (row < 0) {
        return;
    }
    Row& r = m_rows.at(static_cast<std::size_t>(row));
    r.name = m_engine->name();
    if (m_change || error) {
        // Out of the engine's delivery: the session may be cancelled.
        const QPointer<StickerBatchViewModel> self(this);
        device::StickerBatchResult result = device::StickerBatchChange::failed(
            error ? *error
                  : makeError(ErrorCode::StickerUnknownDevice, std::format("serial {}", *serial)),
            serial, r.name.toStdString(), r.firmware.toStdString());
        QTimer::singleShot(0, this, [this, self, row, result = std::move(result)]() mutable {
            if (self && m_scanning) {
                finishRow(row, std::move(result), m_change);
            }
        });
        return;
    }
    setRow(row, stateUnknown, tr("No key saved: the configuration cannot be read."));
}

void StickerBatchViewModel::onOpenFailed(const Error& error) {
    if (!m_scanning) {
        return;
    }
    switch (device::classifyBatchOpenError(error.code)) {
    case device::BatchOpenError::Wait:
        reopenLater(); // keep waiting for the next STICKER
        return;
    case device::BatchOpenError::Device: {
        // Plan 0068: this STICKER cannot be read; a failed row, then the next one.
        qCInfo(lcGui) << "STICKER batch: a STICKER failed:" << toQString(idOf(error.code));
        const int row = addUnknownRow();
        if (row >= 0) {
            finishRow(row, device::StickerBatchChange::failed(error), false);
        }
        waitForRemoval();
        return;
    }
    case device::BatchOpenError::Reader:
        break;
    }
    qCInfo(lcGui) << "STICKER batch: reading failed:" << toQString(idOf(error.code));
    m_error = ErrorInfo(error);
    stop();
}

void StickerBatchViewModel::onKeysRefused(const Error& error) {
    const std::optional<std::uint32_t> serial = m_engine->serial();
    if (!m_scanning || !serial ||
        device::classifyBatchOpenError(error.code) == device::BatchOpenError::Wait) {
        return; // the tag left: the engine notices the next one
    }
    const int row = rowOf(*serial, true);
    if (row < 0) {
        return;
    }
    const Row& r = m_rows.at(static_cast<std::size_t>(row));
    qCInfo(lcGui) << "STICKER batch:" << *serial << "key refused";
    // Out of the engine's delivery: the session may be cancelled.
    const QPointer<StickerBatchViewModel> self(this);
    device::StickerBatchResult result = device::StickerBatchChange::failed(
        error, serial, r.name.toStdString(), r.firmware.toStdString());
    QTimer::singleShot(0, this, [this, self, row, result = std::move(result)]() mutable {
        if (self && m_scanning) {
            finishRow(row, std::move(result), m_change);
        }
    });
}

void StickerBatchViewModel::reopenLater() {
    if (m_reopenPending || m_waitingForRemoval) {
        return;
    }
    m_reopenPending = true;
    QTimer::singleShot(reopenDelay, this, [this] {
        m_reopenPending = false;
        if (m_scanning && !m_waitingForRemoval && !m_engine->hasSession() &&
            !m_engine->operationRunning()) {
            if (!m_engine->openOn(m_reader)) {
                reopenLater();
            }
        }
    });
}

void StickerBatchViewModel::readCurrent() {
    const std::optional<std::uint32_t> serial = m_engine->serial();
    if (!m_scanning || !serial || !m_engine->canRun()) {
        return;
    }
    const int row = rowOf(*serial, true);
    if (row < 0) {
        return;
    }
    m_rows.at(static_cast<std::size_t>(row)).name = m_engine->name();
    setRow(row, stateReading, tr("Reading…"));
    if (m_change) {
        changeCurrent(*serial);
        return;
    }
    const QPointer<StickerBatchViewModel> self(this);
    const std::uint32_t current = *serial;
    (void)m_engine->submit<sticker::proto::ConfigValues>(
        QStringLiteral("batch-config"),
        [](sticker::StickerClient& client) { return client.config(); },
        [this, self, current](Result<sticker::proto::ConfigValues> config) {
            if (self) {
                onRead(current, std::move(config));
            }
        });
}

void StickerBatchViewModel::onRead(std::uint32_t serial,
                                   Result<sticker::proto::ConfigValues> config) {
    const int row = rowOf(serial, false);
    if (row < 0) {
        return;
    }
    Row& r = m_rows.at(static_cast<std::size_t>(row));
    if (!config) {
        qCInfo(lcGui) << "STICKER batch:" << serial
                      << "read failed:" << toQString(idOf(config.error().code));
        finishRow(row,
                  device::StickerBatchChange::failed(config.error(), serial, r.name.toStdString(),
                                                     r.firmware.toStdString()),
                  false);
        return;
    }
    ++r.reads;
    formats::DeviceConfig device;
    device.serial = serial;
    if (!r.name.isEmpty()) {
        device.name = r.name.toStdString();
    }
    device.firmware = r.firmware.toStdString();
    if (const auto& basic = m_engine->basicInfo(); basic && basic->serialNumber == serial) {
        device.configVersion = basic->configVersion;
        if (StickerDatabaseService* stickers =
                !m_sticker.isNull() ? m_sticker->hooks().keys : nullptr;
            stickers != nullptr) {
            stickers->recordRead(serial, *basic, *config); // ADR-0466: with the configuration
        }
    }
    device.config = std::move(*config);
    r.config = std::move(device);
    qCInfo(lcGui) << "STICKER batch:" << serial << "read";
    setRow(row, stateRead, tr("Read"));
}

void StickerBatchViewModel::changeCurrent(std::uint32_t serial) {
    if (!m_run) {
        return;
    }
    const QPointer<StickerBatchViewModel> self(this);
    const device::StickerBatchSelection selection = m_run->selection();
    const bool submitted = m_engine->submit<device::StickerBatchResult>(
        QStringLiteral("batch-change"),
        [selection](sticker::StickerClient& client) -> Result<device::StickerBatchResult> {
            return device::changeSticker(client, selection);
        },
        [this, self, serial](Result<device::StickerBatchResult> result) {
            if (self) {
                // Out of the engine's delivery: the session is cancelled next.
                QTimer::singleShot(0, this, [this, self, serial, result = std::move(result)] {
                    if (self) {
                        onChanged(serial, result);
                    }
                });
            }
        });
    if (!submitted) {
        reopenLater();
    }
}

void StickerBatchViewModel::onChanged(std::uint32_t serial,
                                      Result<device::StickerBatchResult> result) {
    const int row = rowOf(serial, false);
    if (row < 0 || !m_scanning) {
        return;
    }
    const Row& r = m_rows.at(static_cast<std::size_t>(row));
    device::StickerBatchResult got =
        result ? std::move(*result)
               : device::StickerBatchChange::failed(std::move(result).error(), serial);
    got.serial = serial;
    got.name = r.name.toStdString();
    got.firmware = r.firmware.toStdString();
    got.at = std::chrono::system_clock::now();
    finishRow(row, std::move(got), true);
}

QString StickerBatchViewModel::resultText(const device::StickerBatchResult& result) {
    switch (result.outcome) {
    case device::StickerBatchOutcome::Unchanged:
        return tr("Already has these settings.");
    case device::StickerBatchOutcome::Written:
        return tr("Settings changed: %1. The STICKER restarts.").arg(result.changed.size());
    case device::StickerBatchOutcome::NotConfirmed:
        return tr("Not confirmed — place it again to check.");
    case device::StickerBatchOutcome::Failed:
        break;
    }
    return result.error ? ErrorInfo(*result.error).message() : tr("Failed");
}

void StickerBatchViewModel::finishRow(int row, device::StickerBatchResult result, bool endSession) {
    Row& r = m_rows.at(static_cast<std::size_t>(row));
    const QString state = stateOf(result.outcome);
    const QString hint = result.error && result.outcome == device::StickerBatchOutcome::Failed
                             ? ErrorInfo(*result.error).suggestion()
                             : QString();
    if (result.outcome == device::StickerBatchOutcome::Unchanged ||
        result.outcome == device::StickerBatchOutcome::Written) {
        ++r.reads;
    }
    qCInfo(lcGui) << "STICKER batch:" << (result.serial ? *result.serial : 0U)
                  << toQString(device::batchOutcomeId(result.outcome))
                  << (result.error ? toQString(idOf(result.error->code)) : QString());
    const QString status = resultText(result);
    if (m_run) {
        m_run->record(result); // ADR-0466: the database of saved STICKERs
    }
    r.result = std::move(result);
    setRow(row, state, status, hint);
    m_lastResult = state;
    ++m_resultCount;
    if (m_sound && m_sound()) {
        emit soundRequested(state);
    }
    if (endSession) {
        // D14: no wait for the restart; MB_EN is cleared as the session ends. Out of the
        // engine's delivery (this may run inside it).
        const QPointer<StickerBatchViewModel> self(this);
        QTimer::singleShot(0, this, [this, self] {
            if (self && m_scanning) {
                m_engine->cancelOperations();
            }
        });
        waitForRemoval();
    }
    emit changed();
}

void StickerBatchViewModel::holdNfc(bool hold) {
    NfcService* nfc = !m_sticker.isNull() ? m_sticker->hooks().nfc : nullptr;
    if (nfc == nullptr || hold == m_nfcHeld) {
        return;
    }
    m_nfcHeld = hold;
    if (hold) {
        nfc->acquire();
    } else {
        nfc->release();
    }
}

void StickerBatchViewModel::waitForRemoval() {
    if (!m_scanning) {
        return;
    }
    m_waitingForRemoval = true;
    emit changed();
    onReaders(); // already lifted (the snapshot changes no more)
}

void StickerBatchViewModel::onReaders() {
    if (!m_waitingForRemoval || !m_scanning || m_sticker.isNull()) {
        return;
    }
    const NfcService* nfc = m_sticker->hooks().nfc;
    const hw::pcsc::ReaderInfo* info =
        nfc != nullptr ? nfc->reader(m_reader.toStdString()) : nullptr;
    if (info != nullptr && info->tagPresent) {
        return;
    }
    m_waitingForRemoval = false; // lifted: the next STICKER is read
    qCInfo(lcGui) << "STICKER batch: the STICKER was lifted";
    emit changed();
    reopenLater();
}

int StickerBatchViewModel::rowOf(std::uint32_t serial, bool add) {
    const auto it =
        std::ranges::find_if(m_rows, [serial](const Row& row) { return row.serial == serial; });
    if (it != m_rows.end()) {
        return static_cast<int>(it - m_rows.begin());
    }
    if (!add || full()) {
        return -1;
    }
    m_rows.push_back(Row{.serial = serial,
                         .name = {},
                         .firmware = {},
                         .state = stateReading,
                         .status = {},
                         .hint = {},
                         .reads = 0,
                         .config = std::nullopt,
                         .result = std::nullopt});
    const int row = static_cast<int>(m_rows.size()) - 1;
    m_devices->rowInserted(row);
    return row;
}

int StickerBatchViewModel::addUnknownRow() {
    if (full()) {
        return -1;
    }
    m_rows.push_back(Row{.serial = std::nullopt,
                         .name = {},
                         .firmware = {},
                         .state = stateFailed,
                         .status = {},
                         .hint = {},
                         .reads = 0,
                         .config = std::nullopt,
                         .result = std::nullopt});
    const int row = static_cast<int>(m_rows.size()) - 1;
    m_devices->rowInserted(row);
    return row;
}

void StickerBatchViewModel::setRow(int row, const QString& state, const QString& status,
                                   const QString& hint) {
    Row& r = m_rows.at(static_cast<std::size_t>(row));
    r.state = state;
    r.status = status;
    r.hint = hint;
    m_devices->rowChanged(row);
    emit changed();
}

void StickerBatchViewModel::stop() {
    if (!m_scanning) {
        return;
    }
    m_scanning = false;
    m_waitingForRemoval = false;
    qCInfo(lcGui) << "STICKER batch: stopped;" << m_rows.size() << "STICKERs listed";
    // The tab's own STICKER on the reader: its session goes back to the tab.
    const std::optional<std::uint32_t> own =
        !m_sticker.isNull() ? m_sticker->serial() : std::nullopt;
    const std::optional<sticker::proto::BasicInfo>& engineBasic = m_engine->basicInfo();
    if (m_engine->hasSession() && !m_engine->operationRunning() && !m_engine->stopping() && own &&
        m_engine->serial() == own && engineBasic && !m_sticker.isNull() &&
        !m_sticker->hasSession()) {
        const sticker::proto::BasicInfo basic = *engineBasic;
        m_sticker->adopt(m_engine->takeSession(), basic);
    } else {
        m_engine->cancelOperations(); // non-blocking; the reader is free when its worker ended
    }
    releaseReaderWhenFree();
    holdNfc(false);
    for (std::size_t i = 0; i < m_rows.size(); ++i) {
        Row& r = m_rows.at(i);
        if (r.state == stateReading) {
            r.state = stateFailed;
            r.status = tr("Stopped");
            r.hint.clear();
            m_devices->rowChanged(static_cast<int>(i));
        }
    }
    m_form->setLocked(false);
    if (m_busy && !m_tab.isNull()) {
        m_busy = false;
        m_tab->clearBusy(m_busyPage);
    }
    emit changed();
}

void StickerBatchViewModel::releaseReaderWhenFree() {
    if (!m_holdingReader || m_scanning || m_engine->hasSession() || m_engine->stopping()) {
        return;
    }
    m_holdingReader = false;
    if (!m_tab.isNull()) {
        // The tab's watch starts again unarmed: a STICKER still lying there is not read
        // (amendment point 10: the tab waits for its own STICKER to be placed back).
        m_tab->holdNfcReader(this, {});
    }
}

void StickerBatchViewModel::clear() {
    if (m_scanning) {
        return;
    }
    m_rows.clear();
    m_status.clear();
    m_lastResult.clear();
    m_devices->reset();
    emit changed();
}

int StickerBatchViewModel::rowsInState(const QString& state) const {
    return static_cast<int>(std::ranges::count(m_rows, state, &Row::state));
}

int StickerBatchViewModel::changedCount() const { return rowsInState(stateWritten); }

int StickerBatchViewModel::unchangedCount() const { return rowsInState(stateUnchanged); }

int StickerBatchViewModel::failedCount() const {
    return rowsInState(stateFailed) + rowsInState(stateNotConfirmed);
}

QString StickerBatchViewModel::countersText() const {
    if (m_resultCount == 0 && changedCount() + unchangedCount() + failedCount() == 0) {
        return {};
    }
    return tr("Changed %1 · Already set %2 · Failed %3")
        .arg(changedCount())
        .arg(unchangedCount())
        .arg(failedCount());
}

bool StickerBatchViewModel::canExportReport() const {
    return std::ranges::any_of(m_rows, [](const Row& row) { return row.result.has_value(); });
}

QString StickerBatchViewModel::reportFileName() {
    return QStringLiteral("sticker-batch-report-%1.csv")
        .arg(QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss")));
}

bool StickerBatchViewModel::exportReport(const QUrl& url) {
    std::vector<device::StickerBatchResult> results;
    for (const Row& row : m_rows) {
        if (row.result) {
            results.push_back(*row.result);
        }
    }
    if (results.empty()) {
        return false;
    }
    const QString path = files::localPath(url);
    if (const Status written = files::writeTextFile(path, device::buildBatchReportCsv(results));
        !written) {
        m_error = ErrorInfo(written.error());
        emit changed();
        return false;
    }
    m_status = tr("The report was written to %1. STICKERs in it: %2.")
                   .arg(files::fileName(path))
                   .arg(results.size());
    emit changed();
    return true;
}

bool StickerBatchViewModel::fillFromTemplate(const QString& name) {
    if (m_scanning || !m_templatesDir) {
        return false;
    }
    const formats::TemplateStore store(m_templatesDir());
    auto loaded = store.load(name.toStdString());
    if (!loaded || !*loaded) {
        m_error = ErrorInfo(loaded ? makeError(ErrorCode::IoFileNotFound,
                                               "the template is not in the folder any more")
                                   : loaded.error());
        emit changed();
        return false;
    }
    const int filled = m_form->fillFrom((**loaded).config);
    m_error = ErrorInfo();
    m_status = tr("Filled from the template %1: %2 settings.").arg(name).arg(filled);
    emit changed();
    return true;
}

bool StickerBatchViewModel::fillFromFile(const QUrl& url) {
    if (m_scanning) {
        return false;
    }
    Result<formats::ConfigFile> file = formats::readConfigFile(files::fsPath(url));
    if (!file) {
        m_error = ErrorInfo(file.error());
        emit changed();
        return false;
    }
    if (file->devices.size() != 1) {
        m_error = ErrorInfo(
            makeError(ErrorCode::UsageInvalidArgument,
                      std::format("the file has {} configurations; choose a file with one",
                                  file->devices.size())));
        emit changed();
        return false;
    }
    QStringList notes;
    for (const formats::ConfigNote& note : file->devices.front().notes) {
        notes.append(QString::fromStdString(formats::configNoteText(note)));
    }
    const int filled = m_form->fillFrom(file->devices.front().config, notes);
    m_error = ErrorInfo();
    m_status =
        tr("Filled from %1: %2 settings.").arg(files::fileName(files::localPath(url))).arg(filled);
    emit changed();
    return true;
}

std::vector<formats::DeviceConfig> StickerBatchViewModel::exportDevices() const {
    std::vector<formats::DeviceConfig> devices;
    for (const Row& row : m_rows) {
        if (row.config) {
            devices.push_back(*row.config);
        }
    }
    return devices;
}

QString StickerBatchViewModel::exportFileName() const {
    const std::vector<formats::DeviceConfig> devices = exportDevices();
    return devices.empty() ? QString()
                           : QString::fromStdString(formats::configExportFilename(
                                 devices, std::chrono::system_clock::now()));
}

bool StickerBatchViewModel::exportAll(const QUrl& url) {
    const std::vector<formats::DeviceConfig> devices = exportDevices();
    if (devices.empty()) {
        return false;
    }
    const QString path = files::localPath(url);
    // Every section: a LoRaWAN-only export would carry the keys (config_file.h).
    const std::string text =
        path.endsWith(QLatin1String(".csv"), Qt::CaseInsensitive)
            ? formats::buildConfigExportCsv(devices, formats::allExportSections())
            : formats::buildConfigExportJson(devices, files::isoNow(),
                                             formats::allExportSections());
    if (const Status written = files::writeTextFile(path, text); !written) {
        m_error = ErrorInfo(written.error());
        emit changed();
        return false;
    }
    m_status =
        tr("%1 configurations exported to %2.").arg(devices.size()).arg(files::fileName(path));
    emit changed();
    return true;
}

void StickerBatchViewModel::dismissError() {
    m_error = ErrorInfo();
    emit changed();
}

void StickerBatchViewModel::retranslate() {
    for (Row& row : m_rows) {
        if (row.result) {
            row.status = resultText(*row.result);
            row.hint =
                row.result->error && row.result->outcome == device::StickerBatchOutcome::Failed
                    ? ErrorInfo(*row.result->error).suggestion()
                    : QString();
        }
    }
    m_form->retranslate();
    m_devices->reset();
    emit changed();
}

} // namespace hwio::gui
