#pragma once

// StickerConfigViewModel - the Configuration page of a STICKER tab
// (plan/features/0042-sticker-nfc-gui-core.md, "Configuration page", step 5 as amended 2026-11-24
// and 2026-12-01; ADR-0411, ADR-0456; the Manager's sticker_config_screen.dart).
//
// Schema-driven form (config_schema.h): "Read from device" (paged get_config) fills it; the
// sections LoRaWAN, Measurement & reporting, Sensors, History, Alarms and Keys are one
// StickerConfigSectionModel each (roles value, readValue, changed, valid, error, ...), the alarm
// rules alarm_0..15 a StickerAlarmListModel, History also the recorded values
// (history_channels) and the coverage estimate. The form keeps the read values and the working
// values (sticker::proto::ConfigValues); a field is changed when they differ; a text that does not
// parse is kept as text and is invalid (validation from the schema: ranges, enums, hex lengths).
// "Save to device" writes only the changed fields in as few set_param frames as fit, `save` on the
// last (StickerClient::setParam; the STICKER restarts); invalid fields block it. Settings that are
// not writable over NFC (vendor_reset_allow, p2p_*) and the root identity fields are not in the
// form (sectionOf() lists them as excluded).
//
// Keys: the LoRaWAN keys (Setting::secret) show masked until revealed on this page; their values
// are never logged and never in any other model.
//
// Unsaved changes (hasChanges() or an open alarm wizard, ADR-0456): "Read from device" and
// "Revert to read values" ask first (discardConfirmationNeeded, ConfirmDialog Discard / Stay);
// leaving the page asks only for form changes (DeviceTabViewModel::setCurrentPage ->
// guardPageLeave(); moving to and from the wizard view never asks); closing the tab asks through
// AppViewModel (DeviceTabViewModel::unsavedChangesText). Discard cancels the alarm wizard and
// reverts the form.
//
// The alarm wizard (StickerAlarmWizard, "sticker-alarm") edits one rule through alarm() /
// setAlarm(): Finish changes the form only.
//
// Plan 0043 step 4: "Export to file" writes the read configuration as a Manager config file (JSON
// envelope or CSV by extension; the LoRaWAN keys are never in it); "Import from file" reads a
// Manager config file (or batch export) into the form only (migrated to v2.0.0, the migration
// notes shown), the entry of this STICKER's serial; nothing is sent until "Save to device".
//
// Plan 0043 step 2 (template form, StickerConfigViewModel(parent, TemplateForm)): the same form
// for a configuration template on the global STICKER templates page - no tab and no STICKER; only
// the fields a template carries (formats::templateSectionFields); the "read" values are the
// template as stored; an emptied number / hex field is removed from the template; the alarm wizard
// runs on the global wizard instance (setAlarmWizardHost; ADR-0457 point 5).
//
// Plan 0068 step A3 (batch form, StickerConfigViewModel(parent, BatchForm), ADR-0465): the blank
// form of the Batch tool's Change mode - no tab, no STICKER, no read values. Rows are the settings
// a batch may change (device::batchSelectable: no Keys section, no 1-Wire addresses or slot
// types); a row is *selected* when it has a value (a filled-in setting is ticked and can be
// unticked: SelectedRole, setSelected()); "Fill from template / file" selects what the source has
// (fillFrom()). The alarm table is one selection, "Replace all alarms with the ones below"
// (replaceAlarms), edited with the alarm wizard on the tab's "sticker-batch-alarm" instance.
// batchSelection() is what the Batch tool writes; the frame meter counts the frames of one
// STICKER. setLocked() makes the form read-only while a run uses it.
//
// Ownership: a page view model, child of its DeviceTabViewModel (Qt parent); the models are its
// children. GUI thread only. Bounded: 75 settings, 16 alarm rules, 24 history entries, 50
// migration notes.

#include "hwio/core/result.h"
#include "hwio/device/sticker_batch_change.h"
#include "hwio/sticker/config_schema.h"
#include "hwio/sticker/formats/alarm_rules.h"
#include "hwio/sticker/formats/config_file.h"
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
#include <QVariantList>
#include <QtQmlIntegration>

#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace hwio::gui {

class DeviceTabViewModel;
class StickerConfigViewModel;
class StickerTabViewModel;
class WizardViewModel;

// The sections of the page (plan 0042). No underlying type: Qt 6.8 lupdate loses the namespace
// after "enum X : type" and files the strings under the wrong context (also the Role enums).
enum class StickerConfigSection { // NOLINT(performance-enum-size): lupdate 6.8
    Lorawan,
    Measurement,
    Sensors,
    History,
    Alarms,
    Keys,
    None, // not a form row (history_channels and alarm rules have their own models)
};

// The rows of one section.
class StickerConfigSectionModel : public QAbstractListModel {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Owned by StickerConfigViewModel")

    Q_PROPERTY(QString title READ title NOTIFY titleChanged)
    Q_PROPERTY(int count READ count CONSTANT)

public:
    enum Role { // NOLINT(cppcoreguidelines-use-enum-class,performance-enum-size): Qt roles
        KeyRole = Qt::UserRole + 1, // "lorawan.lrw_region"
        LabelRole,                  // translated
        EditorRole,                 // "bool" | "enum" | "number" | "hex" | "sensorType"
        ValueRole,     // bool | int (enum, sensorType) | text (number, hex; masked when secret)
        ReadValueRole, // display text of the read value ("" = not read)
        ChangedRole,
        ValidRole,
        ErrorRole,    // translated, "" when valid
        OptionsRole,  // enum / sensorType: [{value, text}]
        UnitRole,     // "s", "mV", ""
        HintRole,     // "60–86400", "16 hexadecimal digits"
        SecretRole,   // a LoRaWAN key
        RevealedRole, // the key is shown (this page only)
        SelectedRole, // plan 0068 (batch form): the setting has a value and will be written
    };
    Q_ENUM(Role)

    StickerConfigSectionModel(StickerConfigViewModel& owner, StickerConfigSection section,
                              std::vector<const sticker::Setting*> rows);

    [[nodiscard]] int rowCount(const QModelIndex& parent = QModelIndex()) const override;
    [[nodiscard]] QVariant data(const QModelIndex& index, int role) const override;
    [[nodiscard]] QHash<int, QByteArray> roleNames() const override;

    [[nodiscard]] QString title() const;
    [[nodiscard]] int count() const { return static_cast<int>(m_rows.size()); }
    [[nodiscard]] StickerConfigSection section() const noexcept { return m_section; }
    [[nodiscard]] const std::vector<const sticker::Setting*>& settings() const noexcept {
        return m_rows;
    }
    // The row of `key` ("lorawan.lrw_region" or the unique name), -1 when not here.
    Q_INVOKABLE [[nodiscard]] int rowOf(const QString& key) const;

    // A bool, an enum / sensor type value (int) or a text.
    Q_INVOKABLE void setValue(int row, const QVariant& value);
    Q_INVOKABLE void reveal(int row, bool shown);
    // Plan 0068 (batch form): untick (the value goes) or tick (a switch or a choice gets its
    // shown value; a number or a hex field is ticked by typing).
    Q_INVOKABLE void setSelected(int row, bool selected);

    void refresh(); // every row's data changed
    void retranslate();

signals:
    void titleChanged();

private:
    StickerConfigViewModel& m_owner;
    StickerConfigSection m_section;
    std::vector<const sticker::Setting*> m_rows;
};

// The 16 alarm rules: rows for the occupied rules of the form and the read rules deleted in it.
class StickerAlarmListModel : public QAbstractListModel {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Owned by StickerConfigViewModel")

    Q_PROPERTY(int count READ count NOTIFY countChanged)

public:
    enum Role { // NOLINT(cppcoreguidelines-use-enum-class,performance-enum-size): Qt roles
        IndexRole = Qt::UserRole + 1, // the rule 0..15
        TitleRole,                    // "Alarm 3"
        TargetRole,                   // "Built-in sensors · Temperature (SHT4x)"
        ConditionRole,                // "10–30 °C"
        EnabledRole,
        ChangedRole,
        DeletedRole, // read from the device, deleted in the form (saved by "Save to device")
        StaleRole,   // its slot expects another sensor type now (never evaluated)
    };
    Q_ENUM(Role)

    explicit StickerAlarmListModel(StickerConfigViewModel& owner);

    [[nodiscard]] int rowCount(const QModelIndex& parent = QModelIndex()) const override;
    [[nodiscard]] QVariant data(const QModelIndex& index, int role) const override;
    [[nodiscard]] QHash<int, QByteArray> roleNames() const override;
    [[nodiscard]] int count() const { return static_cast<int>(m_indexes.size()); }

    void rebuild();

signals:
    void countChanged();

private:
    StickerConfigViewModel& m_owner;
    std::vector<std::uint32_t> m_indexes; // rule numbers in order (≤ 16)
};

class StickerConfigViewModel : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Owned by DeviceTabViewModel")

    Q_PROPERTY(hwio::gui::StickerConfigSectionModel* lorawan READ lorawan CONSTANT)
    Q_PROPERTY(hwio::gui::StickerConfigSectionModel* measurement READ measurement CONSTANT)
    Q_PROPERTY(hwio::gui::StickerConfigSectionModel* sensors READ sensors CONSTANT)
    Q_PROPERTY(hwio::gui::StickerConfigSectionModel* history READ history CONSTANT)
    Q_PROPERTY(hwio::gui::StickerConfigSectionModel* alarms READ alarms CONSTANT)
    Q_PROPERTY(hwio::gui::StickerConfigSectionModel* keys READ keys CONSTANT)
    Q_PROPERTY(hwio::gui::StickerAlarmListModel* alarmList READ alarmList CONSTANT)
    // History: [{entry, text, checked, enabled}] of the values that can be recorded.
    Q_PROPERTY(QVariantList historyChannels READ historyChannels NOTIFY changed)
    Q_PROPERTY(bool historyChannelsChanged READ historyChannelsChanged NOTIFY changed)
    // "Estimated history: about 97 d" / "3 B per record · 9360 records · 900 s interval"; "" when
    // there is nothing to estimate.
    Q_PROPERTY(QString coverageText READ coverageText NOTIFY changed)
    Q_PROPERTY(QString coverageDetail READ coverageDetail NOTIFY changed)
    Q_PROPERTY(bool hasForm READ hasForm NOTIFY changed) // read from the device at least once
    Q_PROPERTY(bool editable READ editable NOTIFY changed)
    Q_PROPERTY(bool reading READ reading NOTIFY changed)
    Q_PROPERTY(bool saving READ saving NOTIFY changed)
    Q_PROPERTY(bool hasChanges READ hasChanges NOTIFY changed)
    Q_PROPERTY(int changedCount READ changedCount NOTIFY changed)
    Q_PROPERTY(bool valid READ valid NOTIFY changed) // no invalid field
    Q_PROPERTY(bool canRead READ canRead NOTIFY changed)
    Q_PROPERTY(bool canSave READ canSave NOTIFY changed)
    Q_PROPERTY(bool canRevert READ canRevert NOTIFY changed)
    Q_PROPERTY(bool canAddAlarm READ canAddAlarm NOTIFY changed)
    Q_PROPERTY(int framesNeeded READ framesNeeded NOTIFY changed) // set_param frames of a save
    Q_PROPERTY(QString framesText READ framesText NOTIFY changed)
    Q_PROPERTY(QString changesText READ changesText NOTIFY changed)
    // "Saved. The STICKER restarted." etc. ("" = none).
    Q_PROPERTY(QString statusText READ statusText NOTIFY changed)
    Q_PROPERTY(bool alarmWizardOpen READ alarmWizardOpen NOTIFY changed)
    Q_PROPERTY(hwio::gui::ErrorInfo error READ error NOTIFY changed)
    // Plan 0043 step 4: the config file of the Configuration bar.
    Q_PROPERTY(bool canExport READ canExport NOTIFY changed)
    Q_PROPERTY(bool canImport READ canImport NOTIFY changed)
    Q_PROPERTY(QString exportFileName READ exportFileName NOTIFY changed) // "sticker-<serial>-…"
    // What the migration of the imported file changed or dropped ("" lines; empty = none).
    Q_PROPERTY(QStringList importNotes READ importNotes NOTIFY changed)
    // Plan 0043 step 2: the form of a template (no tab, no STICKER).
    Q_PROPERTY(bool templateMode READ templateMode CONSTANT)
    // Plan 0068 A3: the blank form of the Batch tool.
    Q_PROPERTY(bool batchMode READ batchMode CONSTANT)
    // "Replace all alarms with the ones below" is selected (the alarm table is written).
    Q_PROPERTY(bool replaceAlarms READ replaceAlarms WRITE setReplaceAlarms NOTIFY changed)
    Q_PROPERTY(int alarmCount READ alarmCount NOTIFY changed)
    Q_PROPERTY(QString replaceAlarmsText READ replaceAlarmsText NOTIFY changed)
    Q_PROPERTY(bool historyChannelsSelected READ historyChannelsSelected NOTIFY changed)
    // Selected settings (the alarm table counts as one).
    Q_PROPERTY(int selectedCount READ selectedCount NOTIFY changed)
    // "Settings to change on every STICKER: 3" / "Nothing is selected yet. …".
    Q_PROPERTY(QString selectionText READ selectionText NOTIFY changed)
    // What a fill left out or converted ("" lines; empty = none).
    Q_PROPERTY(QStringList fillNotes READ fillNotes NOTIFY changed)

public:
    static constexpr const char* pageId = "sticker-config";
    static constexpr const char* alarmWizardId = "sticker-alarm";
    static constexpr std::size_t maxImportNotes = 50;

    // The template form (plan 0043): no tab.
    struct TemplateForm {};
    // The blank form of the Batch tool (plan 0068): no tab.
    struct BatchForm {};

    explicit StickerConfigViewModel(DeviceTabViewModel* tab);
    StickerConfigViewModel(QObject* parent, TemplateForm form);
    StickerConfigViewModel(QObject* parent, BatchForm form);

    // The section of a setting (None: not a form row or excluded).
    [[nodiscard]] static StickerConfigSection sectionOf(const sticker::Setting& setting);
    // On-wire, NFC-readable settings the form leaves out on purpose (not NFC-writable).
    [[nodiscard]] static bool excluded(const sticker::Setting& setting);

    [[nodiscard]] StickerConfigSectionModel* lorawan() const { return m_sections.at(0); }
    [[nodiscard]] StickerConfigSectionModel* measurement() const { return m_sections.at(1); }
    [[nodiscard]] StickerConfigSectionModel* sensors() const { return m_sections.at(2); }
    [[nodiscard]] StickerConfigSectionModel* history() const { return m_sections.at(3); }
    [[nodiscard]] StickerConfigSectionModel* alarms() const { return m_sections.at(4); }
    [[nodiscard]] StickerConfigSectionModel* keys() const { return m_sections.at(5); }
    [[nodiscard]] StickerAlarmListModel* alarmList() const { return m_alarmList; }
    [[nodiscard]] QVariantList historyChannels() const;
    [[nodiscard]] bool historyChannelsChanged() const;
    [[nodiscard]] QString coverageText() const;
    [[nodiscard]] QString coverageDetail() const;
    [[nodiscard]] bool hasForm() const noexcept { return m_read.has_value(); }
    [[nodiscard]] bool editable() const;
    [[nodiscard]] bool reading() const noexcept { return m_reading; }
    [[nodiscard]] bool saving() const noexcept { return m_saving; }
    [[nodiscard]] bool hasChanges() const;
    [[nodiscard]] int changedCount() const;
    [[nodiscard]] bool valid() const;
    [[nodiscard]] bool canRead() const;
    [[nodiscard]] bool canSave() const;
    [[nodiscard]] bool canRevert() const;
    [[nodiscard]] bool canAddAlarm() const;
    [[nodiscard]] int framesNeeded() const;
    [[nodiscard]] QString framesText() const;
    [[nodiscard]] QString changesText() const;
    [[nodiscard]] QString statusText() const { return m_status; }
    [[nodiscard]] bool alarmWizardOpen() const;
    [[nodiscard]] ErrorInfo error() const { return m_error; }

    [[nodiscard]] bool canExport() const;
    [[nodiscard]] bool canImport() const;
    [[nodiscard]] QString exportFileName() const;
    [[nodiscard]] QStringList importNotes() const { return m_importNotes; }
    [[nodiscard]] bool templateMode() const noexcept { return m_templateMode; }

    // ---- plan 0068 A3: the batch form ----------------------------------------------------------
    [[nodiscard]] bool batchMode() const noexcept { return m_batchMode; }
    [[nodiscard]] bool replaceAlarms() const noexcept { return m_replaceAlarms; }
    void setReplaceAlarms(bool replace);
    [[nodiscard]] int alarmCount() const;
    [[nodiscard]] QString replaceAlarmsText() const;
    [[nodiscard]] bool historyChannelsSelected() const;
    Q_INVOKABLE void clearHistoryChannels();
    [[nodiscard]] int selectedCount() const;
    [[nodiscard]] QString selectionText() const;
    [[nodiscard]] QStringList fillNotes() const { return m_fillNotes; }
    Q_INVOKABLE void dismissFillNotes();
    // What the Batch tool writes (the selected, valid settings and the alarm table if selected).
    [[nodiscard]] device::StickerBatchSelection batchSelection() const;
    // "Fill from template / file": the selectable settings of `config` go into the form (they
    // replace the values of those settings); its alarm rules replace the form's and select the
    // alarm table. `notes` (migration notes of a file) and the settings left out become
    // fillNotes. Returns the number of settings filled in.
    int fillFrom(const sticker::proto::ConfigValues& config, const QStringList& notes = {});
    // While a batch run uses the selection: not editable.
    void setLocked(bool locked);

    // ---- plan 0043 step 4: config files (local file URLs from the native file dialogs) --------
    // Writes the read configuration (.csv: the config CSV, else the JSON envelope). False and the
    // error set when it fails.
    Q_INVOKABLE bool exportToFile(const QUrl& url);
    // Reads the file's entry for this STICKER into the form (not sent). False and the error set
    // when the file cannot be read or has no entry for this STICKER.
    Q_INVOKABLE bool importFromFile(const QUrl& url);
    Q_INVOKABLE void dismissImportNotes();

    // ---- plan 0043 step 2: the template form ---------------------------------------------------
    // The template's configuration becomes the read values and the form.
    void loadTemplate(const sticker::proto::ConfigValues& config);
    // The form as a template (curated, formats::curateTemplate).
    [[nodiscard]] sticker::proto::ConfigValues templateValues() const;
    // The working values of the form (plan 0043: "new template from the current form").
    [[nodiscard]] const sticker::proto::ConfigValues& formValues() const noexcept { return m_form; }
    // The instance and id of the alarm wizard of this form (a tab's: its wizard, "sticker-alarm").
    void setAlarmWizardHost(WizardViewModel* host, const QString& wizardId);
    // Forgets the form (the template editor closes).
    void clearForm();

    // Form changes or an open alarm wizard (ADR-0456).
    [[nodiscard]] bool unsavedChanges() const;
    // The question of the guard ("" = nothing unsaved).
    [[nodiscard]] QString unsavedText() const;
    // The fields "Save to device" would write (changed, writable, valid ones).
    [[nodiscard]] sticker::proto::ConfigValues pendingChanges() const;

    // "Read from device"; asks first when there are unsaved changes.
    Q_INVOKABLE void readFromDevice();
    // "Revert to read values"; asks first (the changes or the open alarm wizard go).
    Q_INVOKABLE void revert();
    // "Save to device": only the changed fields, `save` on the last frame.
    Q_INVOKABLE void save();
    // [Discard] of the guard: cancels the alarm wizard, reverts the form, then does `action`
    // ("read", "revert", "page:<id>").
    Q_INVOKABLE void confirmDiscard(const QString& action);
    // History: record the value of `entry` (slot << 5 | channel) or not.
    Q_INVOKABLE void setHistoryChannel(int entry, bool recorded);
    // Alarms list: enable / disable / delete a rule (delete is confirmed by the page).
    Q_INVOKABLE void setAlarmEnabled(int index, bool enabled);
    Q_INVOKABLE void deleteAlarm(int index);
    Q_INVOKABLE void dismissError();

    // Leaving the page for `target`: false (and the question) when there are form changes.
    [[nodiscard]] bool guardPageLeave(const QString& target);
    // Discard (tab close): cancels the alarm wizard and reverts the form.
    void discardChanges();

    // ---- the alarm wizard ---------------------------------------------------------------------
    [[nodiscard]] std::optional<sticker::formats::AlarmRule> alarm(std::uint32_t index) const;
    [[nodiscard]] std::optional<std::uint32_t> firstFreeAlarm() const;
    // The occupied rules of the form other than `index`.
    [[nodiscard]] std::vector<sticker::formats::AlarmRule> alarmsExcept(std::uint32_t index) const;
    [[nodiscard]] sticker::formats::SlotTypes slotTypes() const;
    // Finish of the wizard: the rule goes into the form (nothing is sent). False when there is no
    // form or the index is out of range.
    bool setAlarm(std::uint32_t index, const sticker::formats::AlarmRule& rule);

    // ---- for the section models ---------------------------------------------------------------
    [[nodiscard]] QVariant rowData(const sticker::Setting& setting, int role) const;
    void setRowValue(const sticker::Setting& setting, const QVariant& value);
    void setRevealed(const sticker::Setting& setting, bool shown);
    void setRowSelected(const sticker::Setting& setting, bool selected);
    // For the alarm list.
    [[nodiscard]] std::optional<sticker::formats::AlarmRule> readAlarm(std::uint32_t index) const;
    [[nodiscard]] bool alarmChanged(std::uint32_t index) const;

    void retranslate();

signals:
    void changed();
    // The guard asks: [Discard] -> confirmDiscard(action), [Stay] -> nothing.
    void discardConfirmationNeeded(const QString& action, const QString& text);

private:
    [[nodiscard]] const sticker::proto::FieldValue* formValue(const sticker::Setting& s) const;
    [[nodiscard]] const sticker::proto::FieldValue* readValue(const sticker::Setting& s) const;
    [[nodiscard]] bool fieldChanged(const sticker::Setting& setting) const;
    [[nodiscard]] QString valueText(const sticker::Setting& setting,
                                    const sticker::proto::FieldValue* value) const;
    [[nodiscard]] QString errorText(const sticker::Setting& setting) const;
    [[nodiscard]] static QString hintText(const sticker::Setting& setting);
    // rowData() ValueRole: the editor's value (`key` and `hidden` as rowData() computes them).
    [[nodiscard]] QVariant rowValue(const sticker::Setting& setting, const std::string& key,
                                    bool hidden, const sticker::proto::FieldValue* value) const;
    [[nodiscard]] std::optional<sticker::proto::Bytes> historyValue() const;
    void setFormField(const sticker::Setting& setting, sticker::proto::FieldValue value);
    void doRead();
    void doRevert();
    void onReadDone(Result<sticker::proto::ConfigValues> result);
    void onSaved(Result<sticker::SetParamResult> result, const sticker::proto::ConfigValues& sent);
    void cancelSave();
    void refreshAll();
    void createModels();
    [[nodiscard]] std::vector<sticker::formats::DeviceConfig> exportDevices() const;

    bool m_templateMode = false;
    bool m_batchMode = false;               // plan 0068
    bool m_replaceAlarms = false;           // plan 0068: the alarm table is selected
    bool m_locked = false;                  // plan 0068: a batch run uses the form
    QStringList m_fillNotes;                // plan 0068, ≤ maxImportNotes
    QPointer<WizardViewModel> m_wizardHost; // the alarm wizard's instance
    QString m_wizardId = QString::fromLatin1(alarmWizardId);
    QStringList m_importNotes; // ≤ maxImportNotes
    QPointer<DeviceTabViewModel> m_tab;
    QPointer<StickerTabViewModel> m_sticker;
    std::vector<StickerConfigSectionModel*> m_sections; // children, in StickerConfigSection order
    StickerAlarmListModel* m_alarmList = nullptr;       // child
    std::optional<sticker::proto::ConfigValues> m_read;
    sticker::proto::ConfigValues m_form;
    // settingKey -> the text as typed (number / hex fields); invalid when it does not parse
    std::map<std::string, QString> m_texts;
    std::set<std::string> m_revealed; // settingKey of the shown keys
    bool m_reading = false;
    bool m_saving = false;
    bool m_rereadAfterSave = false;
    QString m_status;
    ErrorInfo m_error;
};

} // namespace hwio::gui
