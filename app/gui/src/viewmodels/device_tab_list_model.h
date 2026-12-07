#pragma once

// DeviceTabListModel - the device tabs of the window (plan/features/0004-m3-gui-shell.md, B2;
// ADR-0043): at most maxTabs (= SessionRegistry::maxSessions) DeviceTabViewModels.
//
// Amended by 0021 (ADR-0172): while Settings is open, one non-device row of kind "settings" follows
// the device tabs (row settingsRow(); tab = null). It is not counted in count() / the limit.
// at(i), indexOf() and take() address device tabs only. Plan 0043 (ADR-0457 point 5): the global
// page "STICKER templates" is a row like Settings (kind "global"); the open global rows follow the
// device tabs in the order they were opened (at most maxGlobalRows).
//
// Ownership: the tabs are Qt children of this model; take() hands a removed tab to the caller
// (AppViewModel deletes it on the next event-loop turn, after QML has dropped its delegate).
// Owned by AppViewModel (Qt parent). GUI thread only.

#include "hwio/device/session_registry.h"
#include "viewmodels/device_tab_view_model.h"

#include <QAbstractListModel>
#include <QByteArray>
#include <QHash>
#include <QModelIndex>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QVariant>
#include <QtQmlIntegration>
#include <QtTypes>

#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

namespace hwio::gui {

class DeviceTabViewModel;

class DeviceTabListModel : public QAbstractListModel {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Owned by AppViewModel")

    Q_PROPERTY(int count READ count NOTIFY countChanged) // device tabs
    Q_PROPERTY(bool canAdd READ canAdd NOTIFY countChanged)
    Q_PROPERTY(bool settingsOpen READ settingsOpen NOTIFY settingsOpenChanged)
    // Plan 0043: the ids of the open global rows, in row order.
    Q_PROPERTY(QStringList openGlobalPages READ openGlobalPages NOTIFY settingsOpenChanged)

public:
    static constexpr std::size_t maxTabs = device::SessionRegistry::maxSessions;
    static constexpr std::size_t maxGlobalRows = 4; // Settings, STICKER templates, Saved STICKERs

    // Unscoped: Qt model roles are ints.
    enum Roles : quint16 {          // NOLINT(cppcoreguidelines-use-enum-class)
        TabRole = Qt::UserRole + 1, // DeviceTabViewModel*
        TitleRole,
        StateRole,
        HasErrorRole,
        KindRole,       // 0021: "device" | "settings" | "global" (plan 0043; QML role "tabKind")
        GlobalPageRole, // plan 0043: the global page id ("" for a device tab; QML "globalPage")
    };
    Q_ENUM(Roles)

    explicit DeviceTabListModel(QObject* parent = nullptr);

    [[nodiscard]] int rowCount(const QModelIndex& parent = QModelIndex()) const override;
    [[nodiscard]] QVariant data(const QModelIndex& index, int role) const override;
    [[nodiscard]] QHash<int, QByteArray> roleNames() const override;

    [[nodiscard]] int count() const { return static_cast<int>(m_tabs.size()); }
    [[nodiscard]] bool canAdd() const { return m_tabs.size() < maxTabs; }
    // 0021 (ADR-0172): the Settings row (after the device tabs), -1 while it is closed.
    [[nodiscard]] bool settingsOpen() const { return globalRow(QStringLiteral("settings")) >= 0; }
    [[nodiscard]] int settingsRow() const { return globalRow(QStringLiteral("settings")); }
    // All rows: the device tabs and the global rows.
    [[nodiscard]] int rowTotal() const { return count() + static_cast<int>(m_globals.size()); }
    void openSettings();
    void closeSettings();
    // Plan 0043: a global page as a row (`titleSourceText` in the "Pages" context); nothing when
    // it is open already or maxGlobalRows are open.
    void openGlobal(const QString& pageId, const char* titleSourceText);
    void closeGlobal(const QString& pageId);
    // The row of an open global page, -1 when it is closed.
    [[nodiscard]] int globalRow(const QString& pageId) const;
    // The global page of a row, "" for a device tab or an invalid row.
    [[nodiscard]] QString globalAt(int row) const;
    [[nodiscard]] QStringList openGlobalPages() const;
    // A live language switch (the Settings row's title).
    void retranslate();
    // nullptr for an invalid index.
    Q_INVOKABLE [[nodiscard]] hwio::gui::DeviceTabViewModel* at(int index) const;
    [[nodiscard]] int indexOf(const DeviceTabViewModel* tab) const;

    // Takes ownership (Qt parent = this). False (and the tab is deleted) when full.
    bool append(std::unique_ptr<DeviceTabViewModel> tab);
    // Removes the row and returns the tab without a parent.
    [[nodiscard]] std::unique_ptr<DeviceTabViewModel> take(int index);

signals:
    void countChanged();
    void settingsOpenChanged();

private:
    struct GlobalRow {
        QString id;
        const char* titleSourceText = "";
    };
    void watch(DeviceTabViewModel* tab);

    std::vector<DeviceTabViewModel*> m_tabs; // children
    std::vector<GlobalRow> m_globals;        // ≤ maxGlobalRows, in row order
};

} // namespace hwio::gui
