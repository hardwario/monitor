#include "wizard/sticker_apply_template_wizard.h"

#include "gui_log.h"
#include "hwio/core/error.h"
#include "hwio/core/json.h"
#include "hwio/core/result.h"
#include "hwio/sticker/config_schema.h"
#include "hwio/sticker/formats/alarm_rules.h"
#include "hwio/sticker/formats/config_migration.h"
#include "hwio/sticker/formats/template.h"
#include "hwio/sticker/proto/messages.h"
#include "hwio/sticker/sticker_client.h"
#include "viewmodels/app_view_model.h"
#include "viewmodels/device_tab_view_model.h"
#include "viewmodels/error_info.h"
#include "viewmodels/sticker/sticker_template_apply.h"
#include "viewmodels/sticker_config_texts.h"
#include "viewmodels/sticker_tab_view_model.h"
#include "wizard/wizard.h"
#include "wizard/wizard_registry.h"

#include <QLoggingCategory>
#include <QObject>
#include <QPointer>
#include <QRegularExpression>
#include <QRegularExpressionMatch>
#include <QString>
#include <QStringList>
#include <QStringLiteral>
#include <QUrl>
#include <QVariantList>
#include <QVariantMap>
#include <QtContainerFwd>
#include <QtCore/qtmetamacros.h>
#include <QtTypes>

#include <algorithm>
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
namespace apply = sticker_template_apply;

const QString control = QStringLiteral("sticker-apply-template");

// The setting a device error names ("OUT_OF_RANGE (alarms.alarm_0)", sticker_client.cpp
// deviceError) as the form labels it; "" when it names none.
QString refusedSetting(const Error& error) {
    if (error.code != ErrorCode::StickerDeviceError) {
        return {};
    }
    const QRegularExpressionMatch match =
        QRegularExpression(QStringLiteral("\\(([a-z_]+\\.[a-z0-9_]+)\\)"))
            .match(QString::fromStdString(error.detail));
    if (!match.hasMatch()) {
        return {};
    }
    const sticker::Setting* setting = sticker::findSetting(match.captured(1).toStdString());
    if (setting == nullptr || !setting->group) {
        return match.captured(1);
    }
    for (std::uint32_t index = 0; index < formats::alarmRuleCount; ++index) {
        if (*setting->group == sticker::proto::ConfigGroup::Alarms &&
            setting->field == formats::alarmRuleField(index)) {
            return StickerApplyTemplateWizard::tr("Alarm %1").arg(index + 1);
        }
    }
    return sticker_config_texts::settingLabel(*setting);
}

} // namespace

StickerApplyTemplateWizard::StickerApplyTemplateWizard(
    QObject* parent, std::function<std::filesystem::path()> folder)
    : Wizard(parent), m_folder(std::move(folder)) {}

QString StickerApplyTemplateWizard::title() const { return tr("Apply template"); }

bool StickerApplyTemplateWizard::prepare(const QVariantMap& arguments, DeviceTabViewModel* tab) {
    if (tab == nullptr || !tab->isNfc() || tab->choosing() || !tab->sticker()->serial()) {
        return false; // a STICKER tab
    }
    if (arguments.size() > 1 ||
        (arguments.size() == 1 && !arguments.contains(QStringLiteral("template")))) {
        return false;
    }
    m_tab = tab;
    m_chosen = arguments.value(QStringLiteral("template")).toString();
    return true;
}

void StickerApplyTemplateWizard::start(const ErrorInfo& context, DeviceTabViewModel* tab) {
    (void)context;
    if (m_tab.isNull()) {
        m_tab = tab;
    }
    loadTemplates();
    emit changed();
}

void StickerApplyTemplateWizard::loadTemplates() {
    m_templates.clear();
    if (m_folder) {
        const formats::TemplateStore store(m_folder());
        if (auto listing = store.list(); listing) {
            m_templates = std::move(listing->templates);
        } else {
            m_error = ErrorInfo(listing.error());
        }
    }
    const std::string chosen = m_chosen.toStdString();
    if (std::ranges::find(m_templates, chosen, &formats::ConfigTemplate::name) ==
        m_templates.end()) {
        m_chosen =
            m_templates.empty() ? QString() : QString::fromStdString(m_templates.front().name);
    }
}

std::vector<WizardStep> StickerApplyTemplateWizard::plannedSteps() const {
    return {stepOf(Step::Choose), stepOf(Step::Read), stepOf(Step::Review), stepOf(Step::Write),
            stepOf(Step::Result)};
}

WizardStep StickerApplyTemplateWizard::stepOf(Step step) {
    WizardStep s;
    s.kind = StepKind::Embedded;
    s.embedded = control;
    switch (step) {
    case Step::Choose:
        s.id = QStringLiteral("choose");
        s.title = tr("Template");
        s.kind = StepKind::Choice;
        s.embedded.clear();
        break;
    case Step::Read:
        s.id = QStringLiteral("read");
        s.title = tr("Read");
        break;
    case Step::Review:
        s.id = QStringLiteral("review");
        s.title = tr("Review");
        break;
    case Step::Write:
        s.id = QStringLiteral("write");
        s.title = tr("Write");
        break;
    case Step::Result:
        s.id = QStringLiteral("result");
        s.title = tr("Result");
        break;
    }
    return s;
}

WizardStep StickerApplyTemplateWizard::current() const {
    WizardStep step = stepOf(m_step);
    switch (m_step) {
    case Step::Choose:
        if (m_templates.empty()) {
            step.kind = StepKind::Info;
            step.heading = tr("No templates yet");
            step.body = tr("Create a template on the STICKER templates page first (from a STICKER, "
                           "from its configuration or from a hex string).");
            step.primaryText = tr("Next");
            break;
        }
        step.heading = tr("Choose the template to apply");
        step.body = tr("Its settings are compared with the STICKER's configuration before anything "
                       "is written.");
        for (const formats::ConfigTemplate& t : m_templates) {
            const QString name = QString::fromStdString(t.name);
            step.choices.append(QVariantMap{
                {QStringLiteral("id"), name},
                {QStringLiteral("title"), name},
                {QStringLiteral("subtitle"),
                 tr("Settings: %1").arg(static_cast<qulonglong>(t.config.fieldCount()))},
                {QStringLiteral("selected"), name == m_chosen}});
        }
        step.primaryText = tr("Next");
        break;
    case Step::Read:
        step.heading = m_busy ? tr("Reading the configuration of the STICKER")
                              : tr("The configuration could not be read");
        step.primaryText = tr("Try again");
        break;
    case Step::Review:
        step.heading = tr("Review the changes");
        step.primaryText = m_changed > 0 ? tr("Write to the STICKER") : tr("Close");
        break;
    case Step::Write:
        step.heading = tr("Writing the template to the STICKER");
        step.primaryText = tr("Write to the STICKER");
        break;
    case Step::Result:
        step.heading =
            m_succeeded ? tr("The template is applied") : tr("The template was not applied");
        step.primaryText = tr("Close");
        break;
    }
    return step;
}

QString StickerApplyTemplateWizard::templateName() const {
    return m_template ? QString::fromStdString(m_template->name) : m_chosen;
}

QString StickerApplyTemplateWizard::statusText() const {
    switch (m_step) {
    case Step::Read:
        return m_busy ? tr("Reading the configuration…") : QString();
    case Step::Review:
        return m_changed > 0 ? tr("Settings that change: %1").arg(m_changed)
                             : tr("The STICKER has these settings already: nothing to write.");
    case Step::Write:
        return !m_tab.isNull() && m_tab->sticker()->rebootWait() ? m_tab->sticker()->statusText()
                                                                 : tr("Writing the settings…");
    default:
        return {};
    }
}

QStringList StickerApplyTemplateWizard::notes() const {
    QStringList texts;
    if (m_template) {
        for (const formats::ConfigNote& note : m_template->migrationNotes) {
            texts.append(QString::fromStdString(formats::configNoteText(note)));
        }
    }
    return texts;
}

void StickerApplyTemplateWizard::choose(const QString& choiceId) {
    if (m_step == Step::Choose && choiceId != m_chosen) {
        m_chosen = choiceId;
        emit changed();
    }
}

bool StickerApplyTemplateWizard::canBack() const {
    return !m_busy && (m_step == Step::Read || m_step == Step::Review ||
                       (m_step == Step::Result && !m_succeeded));
}

bool StickerApplyTemplateWizard::canPrimary() const {
    switch (m_step) {
    case Step::Choose:
        return !m_chosen.isEmpty();
    case Step::Read:
        return !m_busy && !m_tab.isNull() && m_tab->sticker()->canRun();
    case Step::Review:
        return m_changed == 0 || (!m_tab.isNull() && m_tab->sticker()->canRun());
    case Step::Write:
        return false;
    case Step::Result:
        return true;
    }
    return false;
}

void StickerApplyTemplateWizard::primary() {
    if (!canPrimary()) {
        return;
    }
    switch (m_step) {
    case Step::Choose: {
        const std::string chosen = m_chosen.toStdString();
        const auto it = std::ranges::find(m_templates, chosen, &formats::ConfigTemplate::name);
        if (it == m_templates.end()) {
            return;
        }
        m_template = *it;
        m_step = Step::Read;
        read();
        break;
    }
    case Step::Read:
        read();
        break;
    case Step::Review:
        if (m_changed == 0) {
            emit finished(true);
            return;
        }
        m_step = Step::Write;
        write();
        break;
    case Step::Write:
        break;
    case Step::Result:
        emit finished(m_succeeded);
        return;
    }
    emit changed();
}

void StickerApplyTemplateWizard::back() {
    if (!canBack()) {
        return;
    }
    m_error = ErrorInfo();
    switch (m_step) {
    case Step::Read:
    case Step::Review:
        m_step = Step::Choose;
        m_template.reset();
        m_device.reset();
        loadTemplates();
        break;
    case Step::Result:
        m_step = Step::Review;
        break;
    default:
        break;
    }
    emit changed();
}

void StickerApplyTemplateWizard::setBusy(bool busy, const QString& text) {
    m_busy = busy;
    if (m_tab.isNull()) {
        return;
    }
    if (busy && !m_tabBusy) {
        m_tab->setBusy(id(), text,
                       tr("A template is being applied to the STICKER. Cancel it and close the "
                          "tab?"),
                       [this] { cancelOperation(); });
        m_tabBusy = true;
    } else if (!busy && m_tabBusy) {
        m_tab->clearBusy(id());
        m_tabBusy = false;
    }
}

void StickerApplyTemplateWizard::read() {
    m_error = ErrorInfo();
    m_device.reset();
    m_differences.clear();
    m_changed = 0;
    if (m_tab.isNull() || !m_tab->sticker()->canRun()) {
        m_error = ErrorInfo(makeError(ErrorCode::NfcTagLost, "the STICKER is not ready"));
        return;
    }
    const std::uint64_t run = ++m_run;
    const QPointer<StickerApplyTemplateWizard> self(this);
    const bool submitted = m_tab->sticker()->submit<sticker::proto::ConfigValues>(
        QStringLiteral("template-read"),
        [](sticker::StickerClient& client) { return client.config(); },
        [this, self, run](Result<sticker::proto::ConfigValues> config) {
            if (self) {
                onRead(run, std::move(config));
            }
        });
    if (submitted) {
        setBusy(true, tr("Reading the configuration for a template"));
    }
}

void StickerApplyTemplateWizard::onRead(std::uint64_t run,
                                        Result<sticker::proto::ConfigValues> config) {
    if (run != m_run) {
        return; // cancelled
    }
    setBusy(false, {});
    if (!config) {
        qCInfo(lcGui) << "Apply template: read failed:" << toQString(idOf(config.error().code));
        m_error = ErrorInfo(config.error());
        emit changed();
        return;
    }
    if (!m_template) {
        return; // not reached: the chosen template stays while it is read
    }
    m_device = std::move(*config);
    const std::vector<apply::Difference> rows = apply::differences(*m_device, m_template->config);
    m_differences = apply::differenceRows(rows);
    m_changed = static_cast<int>(apply::changedCount(rows));
    m_step = Step::Review;
    emit changed();
}

void StickerApplyTemplateWizard::write() {
    m_error = ErrorInfo();
    if (m_tab.isNull() || !m_template) {
        return;
    }
    const std::uint64_t run = ++m_run;
    const QPointer<StickerApplyTemplateWizard> self(this);
    const sticker::proto::ConfigValues values = m_template->config;
    qCInfo(lcGui) << "Apply template: writing" << values.fieldCount() << "settings";
    const bool submitted = m_tab->sticker()->submit<sticker::SetParamResult>(
        QStringLiteral("template-apply"),
        [values](sticker::StickerClient& client) { return apply::apply(client, values); },
        [this, self, run](Result<sticker::SetParamResult> result) {
            if (self) {
                onWritten(run, std::move(result));
            }
        });
    if (submitted) {
        setBusy(true, tr("Writing a template to the STICKER"));
    } else {
        m_step = Step::Result;
        m_succeeded = false;
        m_error = ErrorInfo(makeError(ErrorCode::NfcTagLost, "the STICKER is not ready"));
        m_result = tr("Nothing was written.");
    }
}

void StickerApplyTemplateWizard::onWritten(std::uint64_t run,
                                           Result<sticker::SetParamResult> result) {
    if (run != m_run) {
        return;
    }
    setBusy(false, {});
    m_step = Step::Result;
    if (!result) {
        qCInfo(lcGui) << "Apply template: write failed:" << toQString(idOf(result.error().code));
        m_succeeded = false;
        m_error = ErrorInfo(result.error());
        if (const QString setting = refusedSetting(result.error()); !setting.isEmpty()) {
            // Plan 0043 amendment point 9: the device names the setting it refused (e.g. an alarm
            // on a 1-Wire slot the STICKER has no sensor for).
            m_result = tr("The STICKER refused “%1”, so the template was not saved. Check that "
                          "the STICKER has the sensors the template's alarms and history name.")
                           .arg(setting);
            emit changed();
            return;
        }
        m_result = result.error().code == ErrorCode::Cancelled
                       ? tr("Cancelled. The STICKER may have kept a part of the template; read "
                            "it again on the Info page.")
                       : tr("The STICKER may have kept a part of the template; read its "
                            "configuration again.");
        emit changed();
        return;
    }
    m_succeeded = true;
    const bool back = result->restart && result->restart->backOnline;
    m_result = back ? tr("The template is saved; the STICKER restarted with it.")
                    : tr("The template is saved; the STICKER has not answered after its restart "
                         "yet. Read it again later.");
    if (back && !m_tab.isNull()) {
        m_tab->sticker()->restarted(); // signal: the pages read again
    }
    emit changed();
}

QString StickerApplyTemplateWizard::busyCancelText() const {
    if (m_busy && m_step == Step::Write) {
        return tr("The template is being written to the STICKER. Cancel it? The STICKER may keep "
                  "a part of it.");
    }
    return {};
}

void StickerApplyTemplateWizard::cancelOperation() {
    if (!m_busy) {
        return;
    }
    if (m_step == Step::Write && !m_tab.isNull()) {
        m_tab->sticker()->cancelOperations(); // non-blocking: the write ends with `cancelled`
        return;
    }
    ++m_run; // the read in flight is dropped
    setBusy(false, {});
    emit changed();
}

void StickerApplyTemplateWizard::aboutToClose() {
    ++m_run;
    setBusy(false, {});
}

void registerStickerApplyTemplateWizard(AppViewModel& app,
                                        std::function<std::filesystem::path()> folder) {
    (void)app.wizardRegistry().add(
        WizardDescriptor{.id = WizardId::StickerApplyTemplate,
                         .perTab = true,
                         .localDeviceOnly = true,
                         // Qt parent ownership: the WizardViewModel.
                         .create = [folder = std::move(folder)](QObject* parent) -> Wizard* {
                             // NOLINTNEXTLINE(cppcoreguidelines-owning-memory)
                             return new StickerApplyTemplateWizard(parent, folder);
                         }});
    (void)app.wizardRegistry().addEmbedded(
        control, QUrl(QStringLiteral(
                     "qrc:/qt/qml/HardwarioMonitor/qml/sticker/tools/ApplyTemplateStep.qml")));
}

} // namespace hwio::gui
