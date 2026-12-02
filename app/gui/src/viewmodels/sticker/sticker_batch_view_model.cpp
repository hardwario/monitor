#include "viewmodels/sticker/sticker_batch_view_model.h"

#include "gui_log.h"
#include "hwio/core/error.h"
#include "hwio/core/json.h"
#include "hwio/core/result.h"
#include "hwio/sticker/formats/config_file.h"
#include "hwio/sticker/formats/template.h"
#include "hwio/sticker/proto/messages.h"
#include "hwio/sticker/sticker_client.h"
#include "viewmodels/device_tab_view_model.h"
#include "viewmodels/error_info.h"
#include "viewmodels/sticker/sticker_files.h"
#include "viewmodels/sticker/sticker_template_apply.h"
#include "viewmodels/sticker_tab_view_model.h"

#include <QAbstractListModel>
#include <QByteArray>
#include <QHash>
#include <QLatin1String>
#include <QLoggingCategory>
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
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace hwio::gui {

namespace {

namespace formats = sticker::formats;
namespace files = sticker_files;
namespace apply = sticker_template_apply;
using namespace std::chrono_literals;

constexpr auto reopenDelay = 300ms; // no tag yet: wait again

} // namespace

// ---- StickerBatchDeviceListModel ----------------------------------------------------------------

StickerBatchDeviceListModel::StickerBatchDeviceListModel(StickerBatchViewModel& owner)
    : QAbstractListModel(&owner), m_owner(owner) {}

int StickerBatchDeviceListModel::rowCount(const QModelIndex& parent) const {
    return parent.isValid() ? 0 : static_cast<int>(m_owner.rows().size());
}

QHash<int, QByteArray> StickerBatchDeviceListModel::roleNames() const {
    return {{SerialRole, "serial"}, {NameRole, "name"},     {FirmwareRole, "firmware"},
            {StateRole, "state"},   {StatusRole, "status"}, {ReadsRole, "reads"}};
}

QVariant StickerBatchDeviceListModel::data(const QModelIndex& index, int role) const {
    if (!index.isValid() || index.row() < 0 || index.row() >= rowCount()) {
        return {};
    }
    const StickerBatchViewModel::Row& row =
        m_owner.rows().at(static_cast<std::size_t>(index.row()));
    switch (role) {
    case SerialRole:
        return QString::number(row.serial);
    case NameRole:
        return row.name;
    case FirmwareRole:
        return row.firmware;
    case StateRole:
        return row.state;
    case StatusRole:
        return row.status;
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

StickerBatchViewModel::StickerBatchViewModel(DeviceTabViewModel* tab, QString busyPage,
                                             std::function<std::filesystem::path()> templatesDir,
                                             QObject* parent)
    : QObject(parent), m_tab(tab), m_sticker(tab != nullptr ? tab->sticker() : nullptr),
      m_busyPage(std::move(busyPage)), m_templatesDir(std::move(templatesDir)),
      // Qt parent ownership: this view model.
      m_devices(new StickerBatchDeviceListModel(*this)) { // NOLINT(cppcoreguidelines-owning-memory)
    if (m_sticker) {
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
                .watch = false},
            this);
        connect(m_engine, &StickerTabViewModel::ready, this, &StickerBatchViewModel::readCurrent);
        connect(m_engine, &StickerTabViewModel::resumed, this, &StickerBatchViewModel::readCurrent);
        connect(m_engine, &StickerTabViewModel::changed, this, &StickerBatchViewModel::changed);
        connect(m_engine, &StickerTabViewModel::changed, this,
                &StickerBatchViewModel::releaseReaderWhenFree);
        connect(m_sticker, &StickerTabViewModel::changed, this, &StickerBatchViewModel::changed);
    }
    if (m_tab) {
        connect(m_tab, &DeviceTabViewModel::busyChanged, this, &StickerBatchViewModel::changed);
    }
    refreshTemplates();
}

StickerBatchViewModel::~StickerBatchViewModel() {
    if (m_engine != nullptr) {
        m_engine->shutdown(); // no callbacks into this half-destroyed object
    }
}

bool StickerBatchViewModel::canStart() const {
    if (m_scanning || !m_sticker || m_engine == nullptr || !m_tab || m_tab->isBusy() || full()) {
        return false;
    }
    if (m_sticker->reader().isEmpty() || m_sticker->stopping() || m_sticker->operationRunning() ||
        m_engine->stopping()) {
        return false;
    }
    return !m_applyTemplate || !m_templateName.isEmpty();
}

int StickerBatchViewModel::readCount() const {
    return static_cast<int>(
        std::ranges::count_if(m_rows, [](const Row& row) { return row.config.has_value(); }));
}

QString StickerBatchViewModel::statusText() const {
    if (!m_status.isEmpty()) {
        return m_status;
    }
    if (m_scanning) {
        return tr("Place the STICKERs on the reader one after another.");
    }
    return {};
}

void StickerBatchViewModel::setApplyTemplate(bool apply) {
    if (apply != m_applyTemplate && !m_scanning) {
        m_applyTemplate = apply;
        emit changed();
    }
}

void StickerBatchViewModel::setTemplateName(const QString& name) {
    if (name != m_templateName && !m_scanning) {
        m_templateName = name;
        emit changed();
    }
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
    if (!m_templateNames.contains(m_templateName) && !m_scanning) {
        m_templateName = m_templateNames.isEmpty() ? QString() : m_templateNames.front();
    }
    emit changed();
}

void StickerBatchViewModel::start() {
    if (!canStart()) {
        return;
    }
    m_template.reset();
    if (m_applyTemplate) {
        const formats::TemplateStore store(m_templatesDir ? m_templatesDir()
                                                          : std::filesystem::path());
        auto loaded = store.load(m_templateName.toStdString());
        if (!loaded || !*loaded) {
            m_error = ErrorInfo(loaded ? makeError(ErrorCode::IoFileNotFound,
                                                   "the template is not in the folder any more")
                                       : loaded.error());
            emit changed();
            return;
        }
        m_template = std::move(**loaded);
    }
    m_reader = m_sticker->reader();
    m_scanning = true;
    m_status.clear();
    m_error = ErrorInfo();
    m_busy = true;
    m_tab->setBusy(m_busyPage, tr("Scanning STICKERs"),
                   tr("STICKERs are being scanned. Stop the scan and close the tab?"),
                   [this] { stop(); });
    qCInfo(lcGui) << "STICKER batch: scanning on" << m_reader;
    // Plan 0043 amendment point 10 (merge 2026-12-02): no STICKER tab reads on this reader
    // automatically while the scan holds it (ADR-0459); held before the tab's session is taken.
    m_holdingReader = true;
    m_tab->holdNfcReader(this, m_reader);
    // The tab's STICKER is read first: its session goes to the scan.
    if (m_sticker->hasSession() && m_sticker->basicInfo()) {
        const sticker::proto::BasicInfo basic = *m_sticker->basicInfo();
        m_engine->adopt(m_sticker->takeSession(), basic);
        onIdentified(basic);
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
        m_status = tr("The list is full (%1 STICKERs). Export it and clear it to scan more.")
                       .arg(maxDevices);
        emit changed();
        return;
    }
    Row& r = m_rows.at(static_cast<std::size_t>(row));
    r.name = m_engine->name();
    r.firmware = m_engine->firmware();
    if (m_engine->unknownDevice()) {
        setRow(row, QStringLiteral("unknown"),
               tr("Not in the key file: the configuration cannot be read."));
        return;
    }
    setRow(row, QStringLiteral("reading"), tr("Reading…"));
    // readCurrent() follows on `ready` (the keys were handed to the session).
}

void StickerBatchViewModel::onOpenFailed(const Error& error) {
    if (!m_scanning) {
        return;
    }
    if (error.code == ErrorCode::NfcNoTag || error.code == ErrorCode::NfcTagLost ||
        error.code == ErrorCode::Cancelled || error.code == ErrorCode::NfcReaderInUse) {
        reopenLater(); // keep waiting for the next STICKER
        return;
    }
    qCInfo(lcGui) << "STICKER batch: reading failed:" << toQString(idOf(error.code));
    m_error = ErrorInfo(error);
    stop();
}

void StickerBatchViewModel::reopenLater() {
    if (m_reopenPending) {
        return;
    }
    m_reopenPending = true;
    QTimer::singleShot(reopenDelay, this, [this] {
        m_reopenPending = false;
        if (m_scanning && !m_engine->hasSession() && !m_engine->operationRunning()) {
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
    setRow(row, QStringLiteral("reading"), tr("Reading…"));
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
        setRow(row, QStringLiteral("failed"), ErrorInfo(config.error()).message());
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
    }
    device.config = std::move(*config);
    r.config = std::move(device);
    qCInfo(lcGui) << "STICKER batch:" << serial << "read";
    if (!m_scanning || !m_template) {
        setRow(row, QStringLiteral("read"), tr("Read"));
        return;
    }
    const sticker::proto::ConfigValues values = m_template->config;
    setRow(row, QStringLiteral("applying"), tr("Applying the template…"));
    const QPointer<StickerBatchViewModel> self(this);
    const bool submitted = m_engine->submit<sticker::SetParamResult>(
        QStringLiteral("batch-apply"),
        [values](sticker::StickerClient& client) { return apply::apply(client, values); },
        [this, self, serial](Result<sticker::SetParamResult> result) {
            if (self) {
                onApplied(serial, std::move(result));
            }
        });
    if (!submitted) {
        setRow(row, QStringLiteral("failed"), tr("Read; the template was not applied."));
    }
}

void StickerBatchViewModel::onApplied(std::uint32_t serial,
                                      Result<sticker::SetParamResult> result) {
    const int row = rowOf(serial, false);
    if (row < 0) {
        return;
    }
    if (!result) {
        qCInfo(lcGui) << "STICKER batch:" << serial
                      << "template failed:" << toQString(idOf(result.error().code));
        setRow(row, QStringLiteral("failed"),
               tr("Template not applied: %1").arg(ErrorInfo(result.error()).message()));
        return;
    }
    Row& r = m_rows.at(static_cast<std::size_t>(row));
    if (r.config && m_template) {
        r.config->config.merge(m_template->config); // the device holds the template now
    }
    const bool back = result->restart && result->restart->backOnline;
    setRow(row, QStringLiteral("applied"),
           back ? tr("Template applied; the STICKER restarted.")
                : tr("Template applied; the STICKER has not answered after its restart yet."));
}

int StickerBatchViewModel::rowOf(std::uint32_t serial, bool add) {
    const auto it = std::ranges::find(m_rows, serial, &Row::serial);
    if (it != m_rows.end()) {
        return static_cast<int>(it - m_rows.begin());
    }
    if (!add || full()) {
        return -1;
    }
    m_rows.push_back(Row{.serial = serial,
                         .name = {},
                         .firmware = {},
                         .state = QStringLiteral("reading"),
                         .status = {},
                         .reads = 0,
                         .config = std::nullopt});
    const int row = static_cast<int>(m_rows.size()) - 1;
    m_devices->rowInserted(row);
    return row;
}

void StickerBatchViewModel::setRow(int row, const QString& state, const QString& status) {
    Row& r = m_rows.at(static_cast<std::size_t>(row));
    r.state = state;
    r.status = status;
    m_devices->rowChanged(row);
    emit changed();
}

void StickerBatchViewModel::stop() {
    if (!m_scanning) {
        return;
    }
    m_scanning = false;
    qCInfo(lcGui) << "STICKER batch: stopped;" << m_rows.size() << "STICKERs listed";
    // The tab's own STICKER on the reader: its session goes back to the tab.
    const std::optional<std::uint32_t> own = m_sticker ? m_sticker->serial() : std::nullopt;
    const std::optional<sticker::proto::BasicInfo>& engineBasic = m_engine->basicInfo();
    if (m_engine->hasSession() && !m_engine->operationRunning() && own &&
        m_engine->serial() == own && engineBasic && m_sticker && !m_sticker->hasSession()) {
        const sticker::proto::BasicInfo basic = *engineBasic;
        m_sticker->adopt(m_engine->takeSession(), basic);
    } else {
        m_engine->cancelOperations(); // non-blocking; the reader is free when its worker ended
    }
    releaseReaderWhenFree();
    for (std::size_t i = 0; i < m_rows.size(); ++i) {
        Row& r = m_rows.at(i);
        if (r.state == QLatin1String("reading") || r.state == QLatin1String("applying")) {
            r.state = QStringLiteral("failed");
            r.status = tr("Stopped");
            m_devices->rowChanged(static_cast<int>(i));
        }
    }
    if (m_busy && m_tab) {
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
    if (m_tab) {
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
    m_devices->reset();
    emit changed();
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
    m_devices->reset();
    emit changed();
}

} // namespace hwio::gui
