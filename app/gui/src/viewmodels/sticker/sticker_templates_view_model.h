#pragma once

// StickerTemplatesViewModel - the global page "STICKER templates"
// (plan/features/0043-sticker-nfc-gui-tools.md goal 1 and step 2 as amended 2026-12-01; ADR-0457
// points 4 and 5, ADR-0350; the Manager's sticker_templates_screen.dart and
// sticker_template_edit_screen.dart; `hwio sticker template` is the behavioural reference).
//
// A page like Settings (a global row), reachable without a device. The templates are files in the
// folder of the setting `sticker/templatesDir` (empty: <AppData>/templates; formats::TemplateStore,
// ≤ 1000 templates of ≤ 64 KiB, never a secret key). The page lists them and creates one:
//   - from a STICKER: reads the configuration of a STICKER tab's STICKER (`source`, a tab index);
//   - from its form: the working values of that tab's Configuration page;
//   - empty ("manual"): the editor opens with an empty form, saved once it has a value;
//   - from hex: the Manager's share string (an inline field; validated as typed).
// A row is renamed inline (the name validated as typed), deleted (the page asks with
// ConfirmDialog), exported as a file or as hex (copied), and edited: the editor is the 0042
// Configuration form in template mode (`editor`), its alarms edited with the alarm wizard on the
// global wizard instance ("sticker-template-alarm"). A template from older firmware shows what the
// migration changed (migration notes) until dismissed or saved. "Import" reads a template file.
//
// Ownership: a global page view model, child of AppViewModel (Qt parent); the models are its
// children. GUI thread only. Bounded: TemplateStore::maxTemplates rows, the migration notes of a
// template (≤ 9 kinds plus the ignored fields, at most maxNotes shown).

#include "hwio/core/result.h"
#include "hwio/sticker/formats/template.h"
#include "hwio/sticker/proto/messages.h"
#include "viewmodels/error_info.h"
#include "viewmodels/sticker_config_view_model.h"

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
#include <QVariantList>
#include <QtQmlIntegration>

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <vector>

namespace hwio::gui {

class AppViewModel;
class DeviceTabViewModel;
class SettingsStore;
class StickerTemplatesViewModel;

class StickerTemplateListModel : public QAbstractListModel {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Owned by StickerTemplatesViewModel")

    Q_PROPERTY(int count READ count NOTIFY countChanged)

public:
    enum Role : std::uint16_t { // NOLINT(cppcoreguidelines-use-enum-class): Qt model roles are ints
        NameRole = Qt::UserRole + 1,
        SettingsRole,  // the number of settings
        SectionsRole,  // "LoRaWAN, Intervals, Alarms"
        CreatedRole,   // "2026-11-06T10:00:00Z"
        SourceRole,    // "2162190413" or ""
        MigrationRole, // what the migration changed (QStringList, empty = nothing)
    };
    Q_ENUM(Role)

    explicit StickerTemplateListModel(StickerTemplatesViewModel& owner);

    [[nodiscard]] int rowCount(const QModelIndex& parent = QModelIndex()) const override;
    [[nodiscard]] QVariant data(const QModelIndex& index, int role) const override;
    [[nodiscard]] QHash<int, QByteArray> roleNames() const override;
    [[nodiscard]] int count() const { return rowCount(); }

    void reset();

signals:
    void countChanged();

private:
    StickerTemplatesViewModel& m_owner;
};

class StickerTemplatesViewModel : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Owned by AppViewModel")

    Q_PROPERTY(QString directory READ directory NOTIFY changed)
    Q_PROPERTY(hwio::gui::StickerTemplateListModel* templates READ templates CONSTANT)
    Q_PROPERTY(int skippedCount READ skippedCount NOTIFY changed) // files that are no template
    Q_PROPERTY(bool full READ full NOTIFY changed)
    // The STICKER tabs a new template can come from: [{index, title, canRead, hasForm}].
    Q_PROPERTY(QVariantList sources READ sources NOTIFY sourcesChanged)
    Q_PROPERTY(int source READ source WRITE setSource NOTIFY sourcesChanged) // a tab index, -1
    Q_PROPERTY(bool reading READ reading NOTIFY changed) // "From a STICKER" runs
    Q_PROPERTY(QString statusText READ statusText NOTIFY changed)
    Q_PROPERTY(hwio::gui::ErrorInfo error READ error NOTIFY changed)
    // The editor (ADR-0457: a part of this page, no dialog).
    Q_PROPERTY(bool editing READ editing NOTIFY changed)
    Q_PROPERTY(QString editingName READ editingName NOTIFY changed)
    Q_PROPERTY(bool editingNew READ editingNew NOTIFY changed)
    Q_PROPERTY(hwio::gui::StickerConfigViewModel* editor READ editor CONSTANT)
    Q_PROPERTY(QStringList editorNotes READ editorNotes NOTIFY changed) // migration notes
    Q_PROPERTY(bool canSaveEdit READ canSaveEdit NOTIFY changed)
    Q_PROPERTY(QString editErrorText READ editErrorText NOTIFY changed)

public:
    static constexpr const char* pageId = "sticker-templates";
    static constexpr const char* alarmWizardId = "sticker-template-alarm";
    static constexpr const char* directoryKey = "sticker/templatesDir";
    static constexpr std::size_t maxNotes = 20;

    explicit StickerTemplatesViewModel(AppViewModel& app);

    // The setting sticker/templatesDir (a path, "" = the default folder).
    static void registerKeys(SettingsStore& store);
    // The folder of the templates.
    [[nodiscard]] static std::filesystem::path directoryOf(const SettingsStore* store);

    [[nodiscard]] QString directory() const;
    [[nodiscard]] StickerTemplateListModel* templates() const { return m_list; }
    [[nodiscard]] int skippedCount() const { return static_cast<int>(m_skipped); }
    [[nodiscard]] bool full() const;
    [[nodiscard]] QVariantList sources() const;
    [[nodiscard]] int source() const { return m_source; }
    void setSource(int tabIndex);
    [[nodiscard]] bool reading() const noexcept { return m_reading; }
    [[nodiscard]] QString statusText() const { return m_status; }
    [[nodiscard]] ErrorInfo error() const { return m_error; }
    [[nodiscard]] bool editing() const noexcept { return m_editing.has_value(); }
    [[nodiscard]] QString editingName() const;
    [[nodiscard]] bool editingNew() const noexcept { return m_editingNew; }
    [[nodiscard]] StickerConfigViewModel* editor() const { return m_editor; }
    [[nodiscard]] QStringList editorNotes() const;
    [[nodiscard]] bool canSaveEdit() const;
    [[nodiscard]] QString editErrorText() const;
    [[nodiscard]] const std::vector<sticker::formats::ConfigTemplate>& list() const noexcept {
        return m_templates;
    }

    // Validation of the inline fields ("" = valid). `current`: the template being renamed.
    Q_INVOKABLE [[nodiscard]] QString nameError(const QString& name,
                                                const QString& current = QString()) const;
    Q_INVOKABLE [[nodiscard]] QString hexError(const QString& hex) const;

    // The list again (the folder may have changed on disk).
    Q_INVOKABLE void refresh();
    // A new template: from the source tab's STICKER, from its Configuration form, empty (the
    // editor opens), from a hex string. False when refused (the error / validation says why).
    Q_INVOKABLE bool newFromDevice(const QString& name);
    Q_INVOKABLE bool newFromForm(const QString& name);
    Q_INVOKABLE bool newEmpty(const QString& name);
    Q_INVOKABLE bool newFromHex(const QString& name, const QString& hex);
    // A template of the same name is not replaced silently: replaceConfirmationNeeded asks first
    // (ConfirmDialog Replace / Cancel -> importFile(url, true)).
    Q_INVOKABLE bool importFile(const QUrl& url, bool replace = false);
    Q_INVOKABLE bool rename(const QString& current, const QString& newName);
    Q_INVOKABLE bool remove(const QString& name);
    Q_INVOKABLE bool exportFile(const QString& name, const QUrl& url);
    // The share string of a template ("" when there is none); "Copy hex" copies it.
    Q_INVOKABLE [[nodiscard]] QString hexOf(const QString& name) const;
    Q_INVOKABLE void copyHex(const QString& name);
    // The template file name the export dialog proposes ("Front door.json").
    Q_INVOKABLE [[nodiscard]] QString exportFileName(const QString& name) const;
    // The migration notes were seen: they are removed from the stored template.
    Q_INVOKABLE void dismissNotes(const QString& name);
    // The editor: opens a template, saves it (under its name), closes. Closing with unsaved
    // changes asks first (discardConfirmationNeeded) unless `discard`.
    Q_INVOKABLE bool edit(const QString& name);
    Q_INVOKABLE bool saveEdit();
    Q_INVOKABLE void closeEditor(bool discard = false);
    // A folder chosen in the page (a local URL) or "" (the default folder).
    Q_INVOKABLE void setDirectory(const QUrl& url);
    Q_INVOKABLE void dismissError();
    void retranslate();

    [[nodiscard]] static QString sectionsText(const sticker::formats::ConfigTemplate& t);

signals:
    void changed();
    void sourcesChanged();
    // The editor has unsaved changes and is to be closed: [Discard] -> closeEditor(true).
    void discardConfirmationNeeded(const QString& text);
    // Importing `url` would replace the template `name`.
    void replaceConfirmationNeeded(const QUrl& url, const QString& name);

private:
    [[nodiscard]] sticker::formats::TemplateStore store() const;
    [[nodiscard]] DeviceTabViewModel* sourceTab() const;
    [[nodiscard]] std::optional<sticker::formats::ConfigTemplate> find(const QString& name) const;
    bool saveNew(const sticker::formats::ConfigTemplate& t);
    void setError(const Error& error);
    void defaultSource();

    AppViewModel& m_app;
    StickerTemplateListModel* m_list = nullptr;                // child
    StickerConfigViewModel* m_editor = nullptr;                // child (template form)
    std::vector<sticker::formats::ConfigTemplate> m_templates; // ≤ TemplateStore::maxTemplates
    std::size_t m_skipped = 0;
    int m_source = -1;
    bool m_reading = false;
    std::optional<sticker::formats::ConfigTemplate> m_editing; // as stored (or new)
    bool m_editingNew = false;
    QString m_status;
    ErrorInfo m_error;
};

} // namespace hwio::gui
