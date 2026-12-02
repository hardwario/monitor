#include "viewmodels/nfc_picker_view_model.h"

#include "hwio/core/json.h"
#include "hwio/hw/pcsc/types.h"
#include "viewmodels/error_info.h"
#include "viewmodels/nfc_reader_list_model.h"
#include "viewmodels/sticker_tab_view_model.h"
#include "workers/nfc_service.h"

#include <QObject>
#include <QString>

#include <cstddef>
#include <optional>
#include <utility>
#include <vector>

namespace hwio::gui {

NfcPickerViewModel::NfcPickerViewModel(NfcService* service, Hooks hooks, QObject* parent)
    : QObject(parent), m_service(service), m_hooks(std::move(hooks)),
      // Qt parent ownership: the list is a child of this picker.
      m_readers(new NfcReaderListModel(this)) { // NOLINT(cppcoreguidelines-owning-memory)
    if (m_service != nullptr) {
        connect(m_service, &NfcService::changed, this, [this] {
            if (m_active) {
                update();
            }
        });
    }
}

NfcPickerViewModel::~NfcPickerViewModel() {
    if (m_active && m_service != nullptr) {
        m_service->release();
    }
}

void NfcPickerViewModel::setActive(bool active) {
    if (active == m_active) {
        return;
    }
    m_active = active;
    if (m_service != nullptr) {
        if (active) {
            m_service->acquire();
        } else {
            m_service->release();
        }
    }
    if (active) {
        m_armed = true; // a STICKER already on the reader is read when the view shows
        update();
    }
    activeChanged(); // signal
    changed();       // signal
}

bool NfcPickerViewModel::scanned() const { return m_service != nullptr && m_service->scanned(); }

ErrorInfo NfcPickerViewModel::serviceError() const {
    if (m_service == nullptr || !m_service->error()) {
        return {};
    }
    return ErrorInfo(*m_service->error());
}

QString NfcPickerViewModel::statusText() const {
    if (m_reading) {
        return tr("Reading STICKER…");
    }
    if (m_selectedRow < 0) {
        return m_readers->count() > 0 ? tr("Choose the NFC reader in the list above.") : QString();
    }
    return tr("Place the STICKER on the reader.");
}

QString NfcPickerViewModel::selectedReader() const { return m_selected.value_or(QString()); }

void NfcPickerViewModel::setSelectedRow(int row) {
    if (row < -1 || row >= m_readers->count()) {
        return;
    }
    const auto rows = m_readers->rows();
    if (row >= 0 && rows[static_cast<std::size_t>(row)].inUseTab >= 0) {
        return; // used by another tab: choose() switches there
    }
    const std::optional<QString> selected =
        row >= 0 ? std::optional(rows[static_cast<std::size_t>(row)].name) : std::nullopt;
    if (selected != m_selected) {
        m_armed = true;
        m_readError = ErrorInfo();
    }
    m_selected = selected;
    m_selectedRow = row;
    selectionChanged(); // signal
    changed();          // signal
    maybeRequestRead();
}

void NfcPickerViewModel::choose(int row) {
    if (row < 0 || row >= m_readers->count()) {
        return;
    }
    const NfcReaderListModel::Row& chosen = m_readers->rows()[static_cast<std::size_t>(row)];
    if (chosen.inUseTab >= 0) {
        tabActivationRequested(chosen.inUseTab); // signal
        return;
    }
    setSelectedRow(row);
}

void NfcPickerViewModel::refresh() {
    if (m_service != nullptr && m_active) {
        m_service->refresh();
    }
}

void NfcPickerViewModel::retry() {
    m_armed = true;
    m_readError = ErrorInfo();
    changed(); // signal
    maybeRequestRead();
}

void NfcPickerViewModel::setReading(bool reading) {
    if (reading == m_reading) {
        return;
    }
    m_reading = reading;
    if (reading) {
        m_readError = ErrorInfo();
    }
    changed(); // signal
}

void NfcPickerViewModel::setReadError(const std::optional<ErrorInfo>& error) {
    m_readError = error.value_or(ErrorInfo());
    changed(); // signal
}

void NfcPickerViewModel::update() {
    std::vector<NfcReaderListModel::Row> rows;
    if (m_service != nullptr) {
        for (const hw::pcsc::ReaderInfo& reader : m_service->readers()) {
            const QString name = toQString(reader.name);
            if (NfcReaderListModel::isSamSlot(name)) {
                continue;
            }
            rows.push_back(NfcReaderListModel::Row{
                .name = name,
                .tagPresent = reader.tagPresent,
                .inUseTab = m_hooks.tabUsingReader ? m_hooks.tabUsingReader(name) : -1});
        }
    }
    m_readers->setRows(std::move(rows));
    // The selection follows the reader name.
    int row = -1;
    bool tagPresent = false;
    if (m_selected) {
        const auto list = m_readers->rows();
        for (std::size_t i = 0; i < list.size(); ++i) {
            if (list[i].name == *m_selected && list[i].inUseTab < 0) {
                row = static_cast<int>(i);
                tagPresent = list[i].tagPresent;
                break;
            }
        }
        if (row < 0) {
            m_selected.reset(); // unplugged, or a tab uses it now
        }
    }
    if (row != m_selectedRow) {
        m_selectedRow = row;
        selectionChanged(); // signal
    }
    if (m_selected && !tagPresent && !m_reading) {
        m_armed = true; // the tag left: the next one is read
    }
    preselect();
    changed(); // signal
    maybeRequestRead();
}

void NfcPickerViewModel::preselect() {
    if (m_selected) {
        return;
    }
    const auto rows = m_readers->rows();
    int usable = -1;
    int found = 0;
    for (std::size_t i = 0; i < rows.size(); ++i) {
        if (rows[i].inUseTab < 0) {
            usable = static_cast<int>(i);
            ++found;
        }
    }
    if (found == 1) {
        m_selected = rows[static_cast<std::size_t>(usable)].name;
        m_selectedRow = usable;
        m_armed = true;
        selectionChanged(); // signal
    }
}

void NfcPickerViewModel::maybeRequestRead() {
    if (!m_active || m_reading || !m_armed || !m_selected || m_selectedRow < 0) {
        return;
    }
    const NfcReaderListModel::Row& row = m_readers->rows()[static_cast<std::size_t>(m_selectedRow)];
    if (!row.tagPresent || row.inUseTab >= 0) {
        return;
    }
    m_armed = false;
    readRequested(row.name); // signal
}

QString NfcPickerViewModel::readErrorActionText() const {
    return StickerTabViewModel::legacyActionText(m_readError);
}

void NfcPickerViewModel::retranslate() { changed(); } // signal: statusText

} // namespace hwio::gui
