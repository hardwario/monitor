#include "viewmodels/nfc_reader_list_model.h"

#include "hwio/hw/pcsc/types.h"

#include <QAbstractListModel>
#include <QByteArray>
#include <QHash>
#include <QModelIndex>
#include <QObject>
#include <QString>
#include <QStringLiteral>
#include <QVariant>

#include <cstddef>
#include <utility>
#include <vector>

namespace hwio::gui {

NfcReaderListModel::NfcReaderListModel(QObject* parent) : QAbstractListModel(parent) {}

int NfcReaderListModel::rowCount(const QModelIndex& parent) const {
    return parent.isValid() ? 0 : count();
}

QVariant NfcReaderListModel::data(const QModelIndex& index, int role) const {
    if (!index.isValid() || index.row() < 0 || index.row() >= count()) {
        return {};
    }
    const Row& row = m_rows.at(static_cast<std::size_t>(index.row()));
    switch (role) {
    case NameRole:
        return row.name;
    case TagPresentRole:
        return row.tagPresent;
    case InUseTabRole:
        return row.inUseTab < 0 ? -1 : row.inUseTab + 1;
    default:
        return {};
    }
}

QHash<int, QByteArray> NfcReaderListModel::roleNames() const {
    return {{NameRole, "name"}, {TagPresentRole, "tagPresent"}, {InUseTabRole, "inUseTab"}};
}

void NfcReaderListModel::setRows(std::vector<Row> rows) {
    if (rows.size() > hw::pcsc::maxReaders) {
        rows.resize(hw::pcsc::maxReaders);
    }
    if (rows == m_rows) {
        return;
    }
    bool sameNames = rows.size() == m_rows.size();
    for (std::size_t i = 0; sameNames && i < rows.size(); ++i) {
        sameNames = rows[i].name == m_rows[i].name;
    }
    if (sameNames) {
        m_rows = std::move(rows);
        if (!m_rows.empty()) {
            dataChanged(index(0), index(count() - 1)); // signal
        }
        return;
    }
    const int before = count();
    beginResetModel();
    m_rows = std::move(rows);
    endResetModel();
    if (count() != before) {
        countChanged(); // signal
    }
}

bool NfcReaderListModel::isSamSlot(const QString& name) {
    return name.contains(QStringLiteral(" SAM]"));
}

} // namespace hwio::gui
