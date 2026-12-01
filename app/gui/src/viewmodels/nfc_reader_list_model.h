#pragma once

// NfcReaderListModel - the PC/SC readers of the NFC view of "Choose device"
// (plan/features/0042-sticker-nfc-gui-core.md, ADR-0348): name, "tag present" / "no tag" and who
// uses the reader (another tab: "In use (tab 2)"). The SAM slot of a combined reader is not listed:
// it never talks ISO 15693 (as `hwio sticker`'s reader choice, plan 0041). At most
// hw::pcsc::maxReaders rows.
//
// Ownership: child of its NfcPickerViewModel (Qt parent). GUI thread only.

#include "hwio/hw/pcsc/types.h"

#include <QAbstractListModel>
#include <QByteArray>
#include <QHash>
#include <QModelIndex>
#include <QObject>
#include <QString>
#include <QVariant>
#include <QtQmlIntegration>
#include <QtTypes>

#include <span>
#include <vector>

namespace hwio::gui {

class NfcReaderListModel : public QAbstractListModel {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Owned by NfcPickerViewModel")

    Q_PROPERTY(int count READ count NOTIFY countChanged)

public:
    // Unscoped: Qt model roles are ints.
    enum Roles : quint16 {           // NOLINT(cppcoreguidelines-use-enum-class)
        NameRole = Qt::UserRole + 1, // the PC/SC reader name
        TagPresentRole,              // a tag is on the reader
        InUseTabRole,                // 1-based tab number, -1 = none
    };
    Q_ENUM(Roles)

    struct Row {
        QString name;
        bool tagPresent = false;
        int inUseTab = -1; // 0-based

        [[nodiscard]] bool operator==(const Row& other) const = default;
    };

    explicit NfcReaderListModel(QObject* parent);

    [[nodiscard]] int rowCount(const QModelIndex& parent = QModelIndex()) const override;
    [[nodiscard]] QVariant data(const QModelIndex& index, int role) const override;
    [[nodiscard]] QHash<int, QByteArray> roleNames() const override;

    [[nodiscard]] int count() const { return static_cast<int>(m_rows.size()); }
    [[nodiscard]] std::span<const Row> rows() const { return m_rows; }
    // Replaces the rows (in place when only the values changed: the delegates keep their focus).
    void setRows(std::vector<Row> rows);

    // A combined reader's SAM slot ("... [... SAM] ...").
    [[nodiscard]] static bool isSamSlot(const QString& name);

signals:
    void countChanged();

private:
    std::vector<Row> m_rows;
};

} // namespace hwio::gui
