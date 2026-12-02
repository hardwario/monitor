#include "viewmodels/sticker/sticker_templates_view_model.h"

#include "gui_log.h"
#include "hwio/core/error.h"
#include "hwio/core/json.h"
#include "hwio/core/result.h"
#include "hwio/sticker/formats/config_migration.h"
#include "hwio/sticker/formats/template.h"
#include "hwio/sticker/proto/messages.h"
#include "hwio/sticker/sticker_client.h"
#include "settings_store.h"
#include "viewmodels/app_view_model.h"
#include "viewmodels/device_tab_list_model.h"
#include "viewmodels/device_tab_view_model.h"
#include "viewmodels/error_info.h"
#include "viewmodels/sticker/sticker_files.h"
#include "viewmodels/sticker_config_view_model.h"
#include "viewmodels/sticker_tab_view_model.h"

#include <QAbstractListModel>
#include <QByteArray>
#include <QHash>
#include <QLatin1String>
#include <QLoggingCategory>
#include <QMetaType>
#include <QModelIndex>
#include <QObject>
#include <QPointer>
#include <QStandardPaths>
#include <QString>
#include <QStringList>
#include <QStringLiteral>
#include <QUrl>
#include <QVariant>
#include <QVariantList>
#include <QVariantMap>
#include <QtContainerFwd>
#include <QtCore/qtmetamacros.h>
#include <QtTypes>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace hwio::gui {

namespace {

namespace formats = sticker::formats;
namespace files = sticker_files;

constexpr qsizetype maxDirectoryChars = 4096;

QString utf8(const std::string& text) { return QString::fromStdString(text); }

QStringList noteTexts(const std::vector<formats::ConfigNote>& notes, std::size_t limit) {
    QStringList texts;
    for (const formats::ConfigNote& note : notes) {
        if (std::cmp_greater_equal(texts.size(), limit)) {
            break;
        }
        texts.append(utf8(formats::configNoteText(note)));
    }
    return texts;
}

StickerConfigViewModel* configOf(DeviceTabViewModel* tab) {
    return tab != nullptr ? qobject_cast<StickerConfigViewModel*>(tab->pageViewModel(
                                QString::fromLatin1(StickerConfigViewModel::pageId)))
                          : nullptr;
}

} // namespace

// ---- StickerTemplateListModel -------------------------------------------------------------------

StickerTemplateListModel::StickerTemplateListModel(StickerTemplatesViewModel& owner)
    : QAbstractListModel(&owner), m_owner(owner) {}

int StickerTemplateListModel::rowCount(const QModelIndex& parent) const {
    return parent.isValid() ? 0 : static_cast<int>(m_owner.list().size());
}

QHash<int, QByteArray> StickerTemplateListModel::roleNames() const {
    return {{NameRole, "name"},       {SettingsRole, "settings"}, {SectionsRole, "sections"},
            {CreatedRole, "created"}, {SourceRole, "source"},     {MigrationRole, "migration"}};
}

QVariant StickerTemplateListModel::data(const QModelIndex& index, int role) const {
    if (!index.isValid() || index.row() < 0 || index.row() >= rowCount()) {
        return {};
    }
    const formats::ConfigTemplate& t = m_owner.list().at(static_cast<std::size_t>(index.row()));
    switch (role) {
    case NameRole:
        return utf8(t.name);
    case SettingsRole:
        return static_cast<int>(t.config.fieldCount());
    case SectionsRole:
        return StickerTemplatesViewModel::sectionsText(t);
    case CreatedRole:
        return utf8(t.createdAtIso);
    case SourceRole:
        return t.sourceSerial ? QString::number(*t.sourceSerial) : QString();
    case MigrationRole:
        return noteTexts(t.migrationNotes, StickerTemplatesViewModel::maxNotes);
    default:
        return {};
    }
}

void StickerTemplateListModel::reset() {
    beginResetModel();
    endResetModel();
    emit countChanged();
}

// ---- StickerTemplatesViewModel ------------------------------------------------------------------

StickerTemplatesViewModel::StickerTemplatesViewModel(AppViewModel& app)
    // Qt parent ownership: this view model.
    // NOLINTBEGIN(cppcoreguidelines-owning-memory)
    : QObject(&app), m_app(app), m_list(new StickerTemplateListModel(*this)),
      m_editor(new StickerConfigViewModel(this, StickerConfigViewModel::TemplateForm{})) {
    // NOLINTEND(cppcoreguidelines-owning-memory)
    m_editor->setAlarmWizardHost(app.globalWizard(), QString::fromLatin1(alarmWizardId));
    connect(m_editor, &StickerConfigViewModel::changed, this, &StickerTemplatesViewModel::changed);
    connect(app.tabs(), &DeviceTabListModel::countChanged, this, [this] {
        defaultSource();
        emit sourcesChanged();
    });
    connect(&app, &AppViewModel::currentTabChanged, this, [this] {
        defaultSource();
        emit sourcesChanged();
    });
    connect(app.settingsStore(), &SettingsStore::valueChanged, this, [this](const QString& key) {
        if (key == QLatin1String(directoryKey)) {
            refresh();
        }
    });
    refresh();
}

void StickerTemplatesViewModel::registerKeys(SettingsStore& store) {
    const std::array keys{SettingKey{.path = QString::fromLatin1(directoryKey),
                                     .type = QMetaType::QString,
                                     .defaultValue = QString(),
                                     .validator = validators::maxLength(maxDirectoryChars)}};
    store.registerKeys(keys);
}

std::filesystem::path StickerTemplatesViewModel::directoryOf(const SettingsStore* store) {
    const QString chosen =
        store != nullptr ? store->value(QString::fromLatin1(directoryKey)).toString() : QString();
    if (!chosen.isEmpty()) {
        return {chosen.toStdU16String()};
    }
    // As `hwio sticker template`: <AppData>/templates (ADR-0350).
    return std::filesystem::path(
               QStandardPaths::writableLocation(QStandardPaths::AppDataLocation).toStdU16String()) /
           "templates";
}

formats::TemplateStore StickerTemplatesViewModel::store() const {
    return formats::TemplateStore(directoryOf(m_app.settingsStore()));
}

QString StickerTemplatesViewModel::directory() const {
    return QString::fromStdU16String(directoryOf(m_app.settingsStore()).u16string());
}

bool StickerTemplatesViewModel::full() const {
    return m_templates.size() >= formats::TemplateStore::maxTemplates;
}

QString StickerTemplatesViewModel::sectionsText(const formats::ConfigTemplate& t) {
    QStringList names;
    for (const formats::TemplateSection section : formats::templateSections(t.config)) {
        switch (section) {
        case formats::TemplateSection::LorawanBasics:
            names.append(tr("LoRaWAN"));
            break;
        case formats::TemplateSection::Interval:
            names.append(tr("Intervals"));
            break;
        case formats::TemplateSection::Sensors:
            names.append(tr("Sensors"));
            break;
        case formats::TemplateSection::History:
            names.append(tr("History"));
            break;
        case formats::TemplateSection::Alarms:
            names.append(tr("Alarms"));
            break;
        }
    }
    return names.join(QStringLiteral(", "));
}

void StickerTemplatesViewModel::refresh() {
    const formats::TemplateStore folder = store();
    auto listing = folder.list();
    if (!listing) {
        m_templates.clear();
        m_skipped = 0;
        setError(listing.error());
    } else {
        m_templates = std::move(listing->templates);
        m_skipped = listing->skipped.size();
    }
    m_list->reset();
    emit changed();
}

QVariantList StickerTemplatesViewModel::sources() const {
    QVariantList list;
    const DeviceTabListModel* tabs = m_app.tabs();
    for (int i = 0; i < tabs->count(); ++i) {
        DeviceTabViewModel* tab = tabs->at(i);
        if (tab == nullptr || !tab->isNfc() || tab->choosing() || !tab->sticker()->serial()) {
            continue;
        }
        const StickerConfigViewModel* config = configOf(tab);
        list.append(
            QVariantMap{{QStringLiteral("index"), i},
                        {QStringLiteral("title"), tab->title()},
                        {QStringLiteral("canRead"), tab->sticker()->canRun()},
                        {QStringLiteral("hasForm"), config != nullptr && config->hasForm()}});
    }
    return list;
}

void StickerTemplatesViewModel::defaultSource() {
    const DeviceTabListModel* tabs = m_app.tabs();
    DeviceTabViewModel* current = tabs->at(m_source);
    if (current != nullptr && current->isNfc() && !current->choosing()) {
        return;
    }
    m_source = -1;
    for (int i = 0; i < tabs->count(); ++i) {
        DeviceTabViewModel* tab = tabs->at(i);
        if (tab != nullptr && tab->isNfc() && !tab->choosing() && tab->sticker()->serial()) {
            m_source = i;
            return;
        }
    }
}

void StickerTemplatesViewModel::setSource(int tabIndex) {
    if (tabIndex != m_source) {
        m_source = tabIndex;
        emit sourcesChanged();
    }
}

DeviceTabViewModel* StickerTemplatesViewModel::sourceTab() const {
    DeviceTabViewModel* tab = m_app.tabs()->at(m_source);
    return tab != nullptr && tab->isNfc() && !tab->choosing() ? tab : nullptr;
}

std::optional<formats::ConfigTemplate> StickerTemplatesViewModel::find(const QString& name) const {
    const std::string wanted = name.toStdString();
    const auto it = std::ranges::find(m_templates, wanted, &formats::ConfigTemplate::name);
    if (it == m_templates.end()) {
        return std::nullopt;
    }
    return *it;
}

QString StickerTemplatesViewModel::nameError(const QString& name, const QString& current) const {
    const QString trimmed = name.trimmed();
    if (trimmed.isEmpty()) {
        return tr("Enter a name.");
    }
    if (std::cmp_greater(trimmed.size(), formats::maxTemplateNameLength)) {
        return tr("The name is too long (at most %1 characters).")
            .arg(formats::maxTemplateNameLength);
    }
    if (trimmed != current && find(trimmed)) {
        return tr("A template of this name exists already.");
    }
    return {};
}

// NOLINTNEXTLINE(readability-convert-member-functions-to-static): Q_INVOKABLE, called from QML
QString StickerTemplatesViewModel::hexError(const QString& hex) const {
    if (hex.trimmed().isEmpty()) {
        return tr("Paste the template's hex string.");
    }
    if (std::cmp_greater(hex.size(), formats::maxTemplateHexLength)) {
        return tr("The text is too long for a template.");
    }
    if (!formats::templateFromHex(hex.toStdString(), "check", {})) {
        // Own text: the backend message may quote the input.
        return tr("This is not a STICKER configuration template.");
    }
    return {};
}

bool StickerTemplatesViewModel::saveNew(const formats::ConfigTemplate& t) {
    formats::TemplateStore folder = store();
    if (const Status saved = folder.save(t); !saved) {
        setError(saved.error());
        return false;
    }
    qCInfo(lcGui) << "STICKER templates: saved" << t.config.fieldCount() << "settings";
    m_error = ErrorInfo();
    m_status = tr("Template “%1” saved.").arg(utf8(t.name));
    refresh();
    return true;
}

bool StickerTemplatesViewModel::newFromDevice(const QString& name) {
    DeviceTabViewModel* tab = sourceTab();
    if (!nameError(name).isEmpty() || tab == nullptr || !tab->sticker()->canRun() || m_reading ||
        full()) {
        return false;
    }
    const QString trimmed = name.trimmed();
    const std::optional<std::uint32_t> serial = tab->sticker()->serial();
    const QPointer<StickerTemplatesViewModel> self(this);
    const bool submitted = tab->sticker()->submit<sticker::proto::ConfigValues>(
        QStringLiteral("template-save"),
        [](sticker::StickerClient& client) { return client.config(); },
        [this, self, trimmed, serial](Result<sticker::proto::ConfigValues> config) {
            if (!self) {
                return;
            }
            m_reading = false;
            if (!config) {
                setError(config.error());
                return;
            }
            formats::ConfigTemplate t;
            t.name = trimmed.toStdString();
            t.createdAtIso = files::isoNow();
            t.sourceSerial = serial;
            t.config = formats::curateTemplate(*config, formats::allTemplateSections());
            (void)saveNew(t);
        });
    if (submitted) {
        m_reading = true;
        m_status = tr("Reading the configuration of the STICKER…");
        m_error = ErrorInfo();
        emit changed();
    }
    return submitted;
}

bool StickerTemplatesViewModel::newFromForm(const QString& name) {
    DeviceTabViewModel* tab = sourceTab();
    const StickerConfigViewModel* config = configOf(tab);
    if (!nameError(name).isEmpty() || config == nullptr || !config->hasForm() || full()) {
        return false;
    }
    formats::ConfigTemplate t;
    t.name = name.trimmed().toStdString();
    t.createdAtIso = files::isoNow();
    t.sourceSerial = tab->sticker()->serial();
    t.config = formats::curateTemplate(config->formValues(), formats::allTemplateSections());
    return saveNew(t);
}

bool StickerTemplatesViewModel::newEmpty(const QString& name) {
    if (!nameError(name).isEmpty() || full()) {
        return false;
    }
    if (editing() && m_editor->unsavedChanges()) {
        emit discardConfirmationNeeded(m_editor->unsavedText());
        return false;
    }
    formats::ConfigTemplate t;
    t.name = name.trimmed().toStdString();
    t.createdAtIso = files::isoNow();
    m_editing = std::move(t);
    m_editingNew = true;
    m_editor->loadTemplate({});
    m_status.clear();
    emit changed();
    return true;
}

bool StickerTemplatesViewModel::newFromHex(const QString& name, const QString& hex) {
    if (!nameError(name).isEmpty() || !hexError(hex).isEmpty() || full()) {
        return false;
    }
    auto t =
        formats::templateFromHex(hex.toStdString(), name.trimmed().toStdString(), files::isoNow());
    if (!t) {
        setError(t.error());
        return false;
    }
    return saveNew(*t);
}

bool StickerTemplatesViewModel::importFile(const QUrl& url, bool replace) {
    if (!replace) {
        auto incoming = formats::readTemplateFile(files::fsPath(url));
        if (!incoming) {
            setError(incoming.error());
            return false;
        }
        if (const QString name = utf8(incoming->name); find(name)) {
            emit replaceConfirmationNeeded(url, name); // never replaced silently
            return false;
        }
    }
    formats::TemplateStore folder = store();
    auto t = folder.importFile(files::fsPath(url));
    if (!t) {
        setError(t.error());
        return false;
    }
    m_error = ErrorInfo();
    m_status = tr("Template “%1” imported.").arg(utf8(t->name));
    refresh();
    return true;
}

bool StickerTemplatesViewModel::rename(const QString& current, const QString& newName) {
    const QString name = newName.trimmed();
    if (name == current) {
        return true;
    }
    std::optional<formats::ConfigTemplate> t = find(current);
    if (!t || !nameError(name, current).isEmpty()) {
        return false;
    }
    t->name = name.toStdString();
    formats::TemplateStore folder = store();
    if (const Status saved = folder.save(*t); !saved) {
        setError(saved.error());
        return false;
    }
    if (const Status removed = folder.remove(current.toStdString()); !removed) {
        setError(removed.error());
    }
    if (m_editing && m_editing->name == current.toStdString()) {
        m_editing->name = t->name;
    }
    m_status = tr("Renamed to “%1”.").arg(name);
    refresh();
    return true;
}

bool StickerTemplatesViewModel::remove(const QString& name) {
    formats::TemplateStore folder = store();
    if (const Status removed = folder.remove(name.toStdString()); !removed) {
        setError(removed.error());
        return false;
    }
    if (m_editing && m_editing->name == name.toStdString()) {
        closeEditor(true);
    }
    m_status = tr("Template “%1” deleted.").arg(name);
    refresh();
    return true;
}

bool StickerTemplatesViewModel::exportFile(const QString& name, const QUrl& url) {
    const formats::TemplateStore folder = store();
    if (const Status exported = folder.exportFile(name.toStdString(), files::fsPath(url));
        !exported) {
        setError(exported.error());
        return false;
    }
    m_status = tr("Template exported to %1.").arg(files::fileName(files::localPath(url)));
    emit changed();
    return true;
}

QString StickerTemplatesViewModel::hexOf(const QString& name) const {
    const std::optional<formats::ConfigTemplate> t = find(name);
    return t ? utf8(formats::templateToHex(*t)) : QString();
}

void StickerTemplatesViewModel::copyHex(const QString& name) {
    m_app.copyToClipboard(hexOf(name), tr("The template's hex string is copied."));
}

// NOLINTNEXTLINE(readability-convert-member-functions-to-static): Q_INVOKABLE, called from QML
QString StickerTemplatesViewModel::exportFileName(const QString& name) const {
    QString file;
    for (const QChar c : name.trimmed()) {
        file.append(c.isLetterOrNumber() || c == QLatin1Char(' ') || c == QLatin1Char('-') ||
                            c == QLatin1Char('_') || c == QLatin1Char('.')
                        ? c
                        : QLatin1Char('_'));
    }
    return (file.isEmpty() ? QStringLiteral("template") : file) + QStringLiteral(".json");
}

void StickerTemplatesViewModel::dismissNotes(const QString& name) {
    std::optional<formats::ConfigTemplate> t = find(name);
    if (!t || t->migrationNotes.empty()) {
        return;
    }
    t->migrationNotes.clear();
    formats::TemplateStore folder = store();
    if (const Status saved = folder.save(*t); !saved) {
        setError(saved.error());
        return;
    }
    if (m_editing && m_editing->name == t->name) {
        m_editing->migrationNotes.clear();
    }
    refresh();
}

QString StickerTemplatesViewModel::editingName() const {
    return m_editing ? utf8(m_editing->name) : QString();
}

QStringList StickerTemplatesViewModel::editorNotes() const {
    return m_editing ? noteTexts(m_editing->migrationNotes, maxNotes) : QStringList();
}

bool StickerTemplatesViewModel::canSaveEdit() const {
    return m_editing && m_editor->hasForm() && m_editor->valid() && !m_editor->alarmWizardOpen() &&
           (m_editingNew || m_editor->hasChanges()) && !m_editor->templateValues().empty();
}

QString StickerTemplatesViewModel::editErrorText() const {
    if (m_editing && m_editor->hasForm() && m_editor->templateValues().empty()) {
        return tr("Set at least one value: an empty template cannot be saved.");
    }
    if (m_editing && !m_editor->valid()) {
        return tr("Correct the invalid values first.");
    }
    return {};
}

bool StickerTemplatesViewModel::edit(const QString& name) {
    std::optional<formats::ConfigTemplate> t = find(name);
    if (!t) {
        return false;
    }
    if (editing() && m_editor->unsavedChanges()) {
        emit discardConfirmationNeeded(m_editor->unsavedText());
        return false;
    }
    m_editor->loadTemplate(t->config);
    m_editing = std::move(t);
    m_editingNew = false;
    m_status.clear();
    emit changed();
    return true;
}

bool StickerTemplatesViewModel::saveEdit() {
    if (!canSaveEdit() || !m_editing) {
        return false;
    }
    formats::ConfigTemplate t = *m_editing;
    t.config = m_editor->templateValues();
    t.migrationNotes.clear(); // the saved payload is what was reviewed (Manager)
    formats::TemplateStore folder = store();
    if (const Status saved = folder.save(t); !saved) {
        setError(saved.error());
        return false;
    }
    qCInfo(lcGui) << "STICKER templates: edited," << t.config.fieldCount() << "settings";
    m_editor->loadTemplate(t.config);
    m_editing = std::move(t);
    m_editingNew = false;
    m_error = ErrorInfo();
    m_status = tr("Template “%1” saved.").arg(editingName());
    refresh();
    return true;
}

void StickerTemplatesViewModel::closeEditor(bool discard) {
    if (!m_editing) {
        return;
    }
    if (!discard && (m_editor->unsavedChanges() || (m_editingNew && m_editor->hasChanges()))) {
        emit discardConfirmationNeeded(m_editor->unsavedText());
        return;
    }
    if (m_editor->alarmWizardOpen()) {
        m_editor->discardChanges(); // ADR-0456: cancels the alarm wizard
    }
    m_editing.reset();
    m_editingNew = false;
    m_editor->clearForm();
    emit changed();
}

void StickerTemplatesViewModel::setDirectory(const QUrl& url) {
    const QString path = url.isEmpty() ? QString() : files::localPath(url);
    if (const Status set = m_app.settingsStore()->setValue(QString::fromLatin1(directoryKey), path);
        !set) {
        setError(set.error());
        return;
    }
    refresh(); // also through valueChanged
}

void StickerTemplatesViewModel::setError(const Error& error) {
    qCInfo(lcGui) << "STICKER templates:" << toQString(idOf(error.code));
    m_error = ErrorInfo(error);
    emit changed();
}

void StickerTemplatesViewModel::dismissError() {
    m_error = ErrorInfo();
    emit changed();
}

void StickerTemplatesViewModel::retranslate() {
    m_list->reset();
    m_editor->retranslate();
    emit changed();
    emit sourcesChanged();
}

} // namespace hwio::gui
