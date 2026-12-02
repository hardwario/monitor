#include "viewmodels/device_tab_list_model.h"

#include "viewmodels/device_tab_view_model.h"

#include <QAbstractListModel>
#include <QByteArray>
#include <QCoreApplication>
#include <QHash>
#include <QLatin1String>
#include <QModelIndex>
#include <QObject>
#include <QQmlEngine>
#include <QString>
#include <QStringList>
#include <QStringLiteral>
#include <QVariant>
#include <QtContainerFwd>
#include <QtCore/qttranslation.h>

#include <algorithm>
#include <cstddef>
#include <memory>
#include <utility>

namespace hwio::gui {

DeviceTabListModel::DeviceTabListModel(QObject* parent) : QAbstractListModel(parent) {}

int DeviceTabListModel::rowCount(const QModelIndex& parent) const {
    return parent.isValid() ? 0 : rowTotal();
}

QVariant DeviceTabListModel::data(const QModelIndex& index, int role) const {
    if (const QString global = index.isValid() ? globalAt(index.row()) : QString();
        !global.isEmpty()) {
        const GlobalRow& row = m_globals.at(static_cast<std::size_t>(index.row() - count()));
        switch (role) {
        case TabRole:
            return QVariant::fromValue(static_cast<DeviceTabViewModel*>(nullptr));
        case TitleRole:
            return QCoreApplication::translate("Pages", row.titleSourceText);
        case StateRole:
            return 0;
        case HasErrorRole:
            return false;
        case KindRole:
            return global == QLatin1String("settings") ? QStringLiteral("settings")
                                                       : QStringLiteral("global");
        case GlobalPageRole:
            return global;
        default:
            return {};
        }
    }
    DeviceTabViewModel* tab = at(index.row());
    if (!index.isValid() || tab == nullptr) {
        return {};
    }
    switch (role) {
    case TabRole:
        return QVariant::fromValue(tab);
    case TitleRole:
        return tab->title();
    case StateRole:
        return static_cast<int>(tab->state());
    case HasErrorRole:
        return tab->hasError();
    case KindRole:
        return QStringLiteral("device");
    case GlobalPageRole:
        return QString();
    default:
        return {};
    }
}

QHash<int, QByteArray> DeviceTabListModel::roleNames() const {
    return {{TabRole, "tab"},           {TitleRole, "title"},  {StateRole, "state"},
            {HasErrorRole, "hasError"}, {KindRole, "tabKind"}, {GlobalPageRole, "globalPage"}};
}

void DeviceTabListModel::openSettings() {
    openGlobal(QStringLiteral("settings"), QT_TRANSLATE_NOOP("Pages", "Settings"));
}

void DeviceTabListModel::closeSettings() { closeGlobal(QStringLiteral("settings")); }

void DeviceTabListModel::openGlobal(const QString& pageId, const char* titleSourceText) {
    if (globalRow(pageId) >= 0 || m_globals.size() >= maxGlobalRows) {
        return;
    }
    const int row = rowTotal();
    beginInsertRows({}, row, row);
    m_globals.push_back(GlobalRow{.id = pageId, .titleSourceText = titleSourceText});
    endInsertRows();
    settingsOpenChanged(); // signal
}

void DeviceTabListModel::closeGlobal(const QString& pageId) {
    const int row = globalRow(pageId);
    if (row < 0) {
        return;
    }
    beginRemoveRows({}, row, row);
    m_globals.erase(m_globals.begin() + (row - count()));
    endRemoveRows();
    settingsOpenChanged(); // signal
}

int DeviceTabListModel::globalRow(const QString& pageId) const {
    const auto it = std::ranges::find(m_globals, pageId, &GlobalRow::id);
    return it == m_globals.end() ? -1 : count() + static_cast<int>(it - m_globals.begin());
}

QString DeviceTabListModel::globalAt(int row) const {
    const int global = row - count();
    if (global < 0 || std::cmp_greater_equal(global, m_globals.size())) {
        return {};
    }
    return m_globals.at(static_cast<std::size_t>(global)).id;
}

QStringList DeviceTabListModel::openGlobalPages() const {
    QStringList ids;
    for (const GlobalRow& row : m_globals) {
        ids.append(row.id);
    }
    return ids;
}

void DeviceTabListModel::retranslate() {
    if (!m_globals.empty()) {
        dataChanged(index(count()), index(rowTotal() - 1), {TitleRole}); // signal
    }
}

DeviceTabViewModel* DeviceTabListModel::at(int index) const {
    if (index < 0 || index >= count()) {
        return nullptr;
    }
    return m_tabs.at(static_cast<std::size_t>(index));
}

int DeviceTabListModel::indexOf(const DeviceTabViewModel* tab) const {
    const auto it = std::ranges::find(m_tabs, tab);
    return it == m_tabs.end() ? -1 : static_cast<int>(it - m_tabs.begin());
}

bool DeviceTabListModel::append(std::unique_ptr<DeviceTabViewModel> tab) {
    if (!canAdd() || !tab) {
        return false;
    }
    beginInsertRows({}, count(), count());
    // Qt parent ownership from here on.
    DeviceTabViewModel* raw = tab.release();
    raw->setParent(this);
    // Returned to QML through roles and properties: never owned by the JavaScript engine.
    QQmlEngine::setObjectOwnership(raw, QQmlEngine::CppOwnership);
    m_tabs.push_back(raw);
    endInsertRows();
    watch(raw);
    countChanged(); // signal
    return true;
}

std::unique_ptr<DeviceTabViewModel> DeviceTabListModel::take(int index) {
    DeviceTabViewModel* tab = at(index);
    if (tab == nullptr) {
        return nullptr;
    }
    beginRemoveRows({}, index, index);
    m_tabs.erase(m_tabs.begin() + index);
    tab->disconnect(this);
    tab->setParent(nullptr);
    endRemoveRows();
    countChanged(); // signal
    return std::unique_ptr<DeviceTabViewModel>(tab);
}

void DeviceTabListModel::watch(DeviceTabViewModel* tab) {
    const auto changed = [this, tab](int role) {
        const int row = indexOf(tab);
        if (row >= 0) {
            dataChanged(index(row), index(row), {role}); // signal
        }
    };
    connect(tab, &DeviceTabViewModel::titleChanged, this, [changed] { changed(TitleRole); });
    connect(tab, &DeviceTabViewModel::stateChanged, this, [changed] {
        changed(StateRole);
        changed(HasErrorRole);
    });
}

} // namespace hwio::gui
