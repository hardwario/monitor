#pragma once

// StickerBatchViewModel - the "Scan many" tool of a STICKER tab's Tools page
// (plan/features/0043-sticker-nfc-gui-tools.md goal 2 and step 3; ADR-0457 point 1; ADR-0350; the
// Manager's sticker_batch_config_screen.dart; `hwio sticker batch` is the behavioural reference).
//
// While the scan runs, every STICKER placed on the tab's reader is read (basic info and the
// configuration) and listed once per serial; placing a listed STICKER again reads it again and
// refreshes its row. Optionally the chosen template is applied to each STICKER after it was read
// (written with `save`, the STICKER restarts), with the result per row. "Export all" writes the
// configurations read as the Manager's batch export (JSON envelope or CSV by extension; never the
// LoRaWAN keys). The list lives for the session only.
//
// The reader: the scan reads with its own StickerTabViewModel (the "engine", same services as the
// tab: registry, NFC service, key file), so a STICKER placed during the scan is listed here and
// never opens a tab of its own. Start takes the tab's open session (the tab's STICKER is read
// first; the tab shows "Not on the reader" meanwhile and is busy: closing it asks); Stop gives the
// session back when the tab's own STICKER is the one on the reader, else the engine's session is
// cancelled (non-blocking) and the tab keeps its data until "Read again". The scan continues while
// another tab or page is shown.
//
// Ownership: child of StickerToolsViewModel (Qt parent); the engine and the list model are its
// children. GUI thread only. Bounded: maxDevices rows (1000), the template list by
// TemplateStore::maxTemplates.

#include "hwio/core/result.h"
#include "hwio/sticker/formats/config_file.h"
#include "hwio/sticker/formats/template.h"
#include "hwio/sticker/proto/messages.h"
#include "hwio/sticker/sticker_client.h"
#include "viewmodels/error_info.h"

#include <QAbstractListModel>
#include <QByteArray>
#include <QHash>
#include <QModelIndex>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QStringList>
#include <QUrl>
#include <QVariant>
#include <QtQmlIntegration>

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <vector>

namespace hwio::gui {

class DeviceTabViewModel;
class StickerBatchViewModel;
class StickerTabViewModel;

class StickerBatchDeviceListModel : public QAbstractListModel {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Owned by StickerBatchViewModel")

    Q_PROPERTY(int count READ count NOTIFY countChanged)

public:
    enum Role : std::uint16_t { // NOLINT(cppcoreguidelines-use-enum-class): Qt model roles are ints
        SerialRole = Qt::UserRole + 1, // "2162190413"
        NameRole,                      // from the key file, "" = none
        FirmwareRole,                  // "2.0.0"
        StateRole,  // "reading" | "read" | "applying" | "applied" | "failed" | "unknown"
        StatusRole, // translated ("Read", "Template applied", the error)
        ReadsRole,  // how often it was read in this scan
    };
    Q_ENUM(Role)

    explicit StickerBatchDeviceListModel(StickerBatchViewModel& owner);

    [[nodiscard]] int rowCount(const QModelIndex& parent = QModelIndex()) const override;
    [[nodiscard]] QVariant data(const QModelIndex& index, int role) const override;
    [[nodiscard]] QHash<int, QByteArray> roleNames() const override;
    [[nodiscard]] int count() const { return rowCount(); }

    void rowChanged(int row);
    void rowInserted(int row);
    void reset();

signals:
    void countChanged();

private:
    StickerBatchViewModel& m_owner;
};

class StickerBatchViewModel : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Owned by StickerToolsViewModel")

    Q_PROPERTY(bool scanning READ scanning NOTIFY changed)
    Q_PROPERTY(bool canStart READ canStart NOTIFY changed)
    Q_PROPERTY(bool full READ full NOTIFY changed)
    Q_PROPERTY(int count READ count NOTIFY changed)
    Q_PROPERTY(int readCount READ readCount NOTIFY changed) // rows with a configuration
    Q_PROPERTY(QString statusText READ statusText NOTIFY changed)
    Q_PROPERTY(bool applyTemplate READ applyTemplate WRITE setApplyTemplate NOTIFY changed)
    Q_PROPERTY(QString templateName READ templateName WRITE setTemplateName NOTIFY changed)
    Q_PROPERTY(QStringList templateNames READ templateNames NOTIFY changed)
    Q_PROPERTY(bool canExport READ canExport NOTIFY changed)
    Q_PROPERTY(QString exportFileName READ exportFileName NOTIFY changed)
    Q_PROPERTY(hwio::gui::StickerBatchDeviceListModel* devices READ devices CONSTANT)
    Q_PROPERTY(hwio::gui::ErrorInfo error READ error NOTIFY changed)

public:
    static constexpr std::size_t maxDevices = 1000; // plan 0043: session only, ≤ 1000

    struct Row {
        std::uint32_t serial = 0;
        QString name;
        QString firmware;
        QString state;
        QString status;
        int reads = 0;
        std::optional<sticker::formats::DeviceConfig> config; // read
    };

    // `busyPage`: the page the tab is busy with while scanning; `templatesDir`: the template
    // folder (setting sticker/templatesDir).
    StickerBatchViewModel(DeviceTabViewModel* tab, QString busyPage,
                          std::function<std::filesystem::path()> templatesDir, QObject* parent);
    ~StickerBatchViewModel() override;
    StickerBatchViewModel(const StickerBatchViewModel&) = delete;
    StickerBatchViewModel& operator=(const StickerBatchViewModel&) = delete;
    StickerBatchViewModel(StickerBatchViewModel&&) = delete;
    StickerBatchViewModel& operator=(StickerBatchViewModel&&) = delete;

    [[nodiscard]] bool scanning() const noexcept { return m_scanning; }
    [[nodiscard]] bool canStart() const;
    [[nodiscard]] bool full() const noexcept { return m_rows.size() >= maxDevices; }
    [[nodiscard]] int count() const { return static_cast<int>(m_rows.size()); }
    [[nodiscard]] int readCount() const;
    [[nodiscard]] QString statusText() const;
    [[nodiscard]] bool applyTemplate() const noexcept { return m_applyTemplate; }
    void setApplyTemplate(bool apply);
    [[nodiscard]] QString templateName() const { return m_templateName; }
    void setTemplateName(const QString& name);
    [[nodiscard]] QStringList templateNames() const { return m_templateNames; }
    [[nodiscard]] bool canExport() const { return readCount() > 0; }
    [[nodiscard]] QString exportFileName() const;
    [[nodiscard]] StickerBatchDeviceListModel* devices() const { return m_devices; }
    [[nodiscard]] ErrorInfo error() const { return m_error; }
    [[nodiscard]] const std::vector<Row>& rows() const noexcept { return m_rows; }

    Q_INVOKABLE void start();
    Q_INVOKABLE void stop();
    // Empties the list (not while scanning).
    Q_INVOKABLE void clear();
    // The template list again (the folder may have changed).
    Q_INVOKABLE void refreshTemplates();
    // "Export all": .csv the config CSV, else the JSON envelope. False and the error set when it
    // fails.
    Q_INVOKABLE bool exportAll(const QUrl& url);
    Q_INVOKABLE void dismissError();
    void retranslate();

signals:
    void changed();

private:
    void onIdentified(const sticker::proto::BasicInfo& basic);
    void onOpenFailed(const Error& error);
    void readCurrent();
    void onRead(std::uint32_t serial, Result<sticker::proto::ConfigValues> config);
    void onApplied(std::uint32_t serial, Result<sticker::SetParamResult> result);
    void reopenLater();
    // Plan 0043 (merge 2026-12-02): the tab's hold on the reader ends once the engine let it go.
    void releaseReaderWhenFree();
    // The row of `serial` (added when new and not full); -1 when the list is full.
    int rowOf(std::uint32_t serial, bool add);
    void setRow(int row, const QString& state, const QString& status);
    [[nodiscard]] std::vector<sticker::formats::DeviceConfig> exportDevices() const;

    QPointer<DeviceTabViewModel> m_tab;
    QPointer<StickerTabViewModel> m_sticker; // the tab's
    StickerTabViewModel* m_engine = nullptr; // child: reads the STICKERs of the scan
    QString m_busyPage;
    std::function<std::filesystem::path()> m_templatesDir;
    StickerBatchDeviceListModel* m_devices = nullptr; // child
    std::vector<Row> m_rows;                          // ≤ maxDevices, in the order first read
    QString m_reader;
    bool m_scanning = false;
    bool m_busy = false;
    bool m_reopenPending = false;
    bool m_holdingReader = false; // the tab holds m_reader for the scan (DeviceTabViewModel)
    bool m_applyTemplate = false;
    QString m_templateName;
    QStringList m_templateNames;                                // ≤ TemplateStore::maxTemplates
    std::optional<sticker::formats::ConfigTemplate> m_template; // loaded at start
    QString m_status;
    ErrorInfo m_error;
};

} // namespace hwio::gui
