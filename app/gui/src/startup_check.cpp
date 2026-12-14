#include "startup_check.h"

#include "gui_log.h"
#include "hwio/core/error.h"
#include "hwio/core/result.h"
#include "hwio/diag/check.h"
#include "jlink_watcher.h"
#include "settings_store.h"
#include "viewmodels/app_view_model.h"
#include "viewmodels/error_info.h"
#include "viewmodels/jlink_use_controller.h"
#include "viewmodels/ui_mode_controller.h"
#include "wizard/setup_wizard.h"
#include "wizard/wizard_registry.h"
#include "wizard/wizard_view_model.h"
#include "workers/diag_worker.h"

#include <QLoggingCategory>
#include <QObject>
#include <QString>
#include <QStringLiteral>
#include <QtCore/qnamespace.h>
#include <QtCore/qtmetamacros.h>
#include <QtTypes>

#include <optional>
#include <utility>
#include <vector>

namespace hwio::gui {

StartupCheck::Decision StartupCheck::decide(bool completed, bool jlinkEnabled, bool jlinkOk,
                                            bool showAtStart) {
    if (!completed) {
        return Decision::Welcome;
    }
    if (!jlinkEnabled) {
        return Decision::None; // plan 0078: no check, never "J-Link Software is needed"
    }
    if (!jlinkOk && showAtStart) {
        return Decision::JLinkNeeded;
    }
    return Decision::None;
}

StartupCheck::StartupCheck(AppViewModel& app, QObject* parent)
    : QObject(parent), m_app(app), m_requester(app.diagWorker().newRequester()),
      // Qt parent ownership: a child of this check.
      m_watcher(
          new JLinkWatcher(app, m_requester, this)) { // NOLINT(cppcoreguidelines-owning-memory)
    connect(&m_app.diagWorker(), &DiagWorker::checksFinished, this, &StartupCheck::onFinished);
    // Review 0009 F7: a wizard's checks may replace this pending request; then it runs again, so
    // decided() always comes.
    connect(&m_app.diagWorker(), &DiagWorker::requestDropped, this, [this](quint64 generation) {
        if (generation != 0 && generation == m_generation) {
            m_generation = 0;
            run();
        }
    });
}

void StartupCheck::run() {
    // Plan 0078 (D18): the auto-detect watcher follows J-Link use from now on (idle while on).
    m_watcher->begin();
    if (!m_app.wizardRegistry().has(WizardId::FirstRunSetup) || m_app.settingsStore()->readOnly()) {
        m_decision = Decision::None;
        emit decided();
        return;
    }
    // Plan 0078 (D1, D2, D7): not asked yet - the quick lookup decides whether Welcome asks.
    JLinkUseController& jlink = *m_app.jlinkUse();
    m_askJLink = false;
    if (!jlink.asked()) {
        if (!jlink.softwarePresent()) {
            m_askJLink = true;
        } else if (completed()) {
            // An upgrading user with J-Link Software: on at this start (U2 wins over D7).
            if (const Status stored = jlink.store(true); !stored) {
                qCWarning(lcGui) << "Start-up check: ui/useJLink not stored";
            }
        }
        // Not completed and found: Welcome without the question stores "on" when it is left.
    }
    if (!settled()) {
        // Plan 0056 (D-5, ADR-0392): Welcome at once; the check matters only for JLinkNeeded.
        openWizard();
        return;
    }
    if (!jlink.enabled()) {
        // Plan 0078 (ADR-0506): J-Link off - no check, no library load.
        m_decision = Decision::None;
        qCInfo(lcGui) << "Start-up check: J-Link is off - setup wizard not opened";
        emit decided();
        return;
    }
    m_generation = m_app.diagWorker().runChecks(DiagWorker::ChecksRequest{
        .context = m_app.diagEnvironment(), .ids = {"jlink-software"}, .requester = m_requester});
}

bool StartupCheck::completed() const {
    // Plan 0056 (D-3, ADR-0392): a missing mode counts as not completed (Welcome asks it).
    return !m_app.settingsStore()
                ->value(QStringLiteral("setup/completedVersion"))
                .toString()
                .isEmpty() &&
           m_app.uiMode()->chosen();
}

void StartupCheck::onFinished(quint64 generation, const std::vector<diag::CheckResult>& results) {
    if (generation != m_generation || m_generation == 0) {
        return;
    }
    m_generation = 0;
    m_jlinkOk = false;
    for (const diag::CheckResult& result : results) {
        if (result.id == "jlink-software") {
            m_jlinkOk = result.status == diag::CheckStatus::Ok;
        }
    }
    openWizard();
}

void StartupCheck::openWizard() {
    SettingsStore& settings = *m_app.settingsStore();
    const Decision decision = decide(settled(), m_app.jlinkUse()->enabled(), m_jlinkOk,
                                     settings.value(QStringLiteral("setup/showAtStart")).toBool());
    if (decision == Decision::JLinkNeeded && m_app.anyWizardOpen()) {
        if (!m_waiting) {
            // 0035 § C (plan 0056: any tab's wizard or the global one): once more when they have
            // all closed.
            m_waiting = true;
            m_waitConnection = connect(
                &m_app, &AppViewModel::wizardsOpenChanged, this,
                [this] {
                    if (!m_app.anyWizardOpen()) {
                        disconnect(m_waitConnection);
                        openWizard();
                    }
                },
                Qt::QueuedConnection);
            return;
        }
        m_decision = Decision::None; // still busy at the second try: not this start
        emit decided();
        return;
    }
    m_decision = decision;
    qCInfo(lcGui) << "Start-up check: J-Link Software" << (m_jlinkOk ? "ok" : "not ok")
                  << "- setup wizard" << (decision == Decision::None ? "not opened" : "opened");
    if (decision != Decision::None) {
        WizardViewModel& wizard = *m_app.globalWizard();
        SetupWizard::Options options;
        options.mode = decision == Decision::JLinkNeeded ? SetupWizard::Mode::JLinkNeeded
                                                         : SetupWizard::Mode::Normal;
        // Plan 0078 (D1, D7): Welcome asks "Will you use a J-Link?" only when it was not asked
        // and J-Link Software was not found.
        options.jlinkQuestion = m_askJLink;
        // Qt parent ownership: WizardViewModel::start reparents it (or deletes it when refused).
        auto* setup =
            new SetupWizard(m_app, std::move(options), // NOLINT(cppcoreguidelines-owning-memory)
                            &wizard);
        (void)wizard.start(setup, ErrorInfo(), nullptr);
    }
    emit decided();
}

} // namespace hwio::gui
