#pragma once

// The wizard contract (plan/features/0007 § GUI wizard contract, ADR-0066, ADR-0067). Wizards
// 0008-0010 implement it: one Wizard subclass per wizard, registered with a WizardDescriptor in the
// WizardRegistry. A Wizard is a C++ step machine; QML renders the current step by its kind with a
// fixed component (WizardView). Texts are translated in C++ (ADR-0027); no logic in QML.
//
// Ownership: a Wizard is created by its descriptor's factory with the WizardViewModel as Qt parent
// and deleted (deleteLater) when the wizard closes. GUI thread only.

#include "hwio/core/error.h"
#include "viewmodels/error_info.h"

#include <QObject>
#include <QString>
#include <QStringList>
#include <QVariantList>
#include <QVariantMap>
#include <QtQmlIntegration>

#include <functional>
#include <vector>

namespace hwio::gui {

class CheckListModel;
class DeviceTabViewModel;

// The kind of a step (QML: StepKind.Info, ...): each is rendered by a fixed component.
namespace wizard_step {
Q_NAMESPACE
QML_NAMED_ELEMENT(StepKind)

// Unscoped: QML compares the int `step.kind` with StepKind.Info etc.
enum Kind : quint8 { // NOLINT(cppcoreguidelines-use-enum-class)
    Info,            // illustration (optional), heading, body, optional link
    Checks,          // CheckList with [Check again]
    Choice,          // radio cards
    Embedded,        // a named control (probe picker, firmware source, phase progress)
    Commands,        // monospace command lines, each with [Copy]
    Done,            // success mark, summary, hand-off buttons
};
Q_ENUM_NS(Kind)
} // namespace wizard_step

using StepKind = wizard_step::Kind;

// One step as a value; rebuilt by the wizard when it changes.
struct WizardStep {
    QString id; // "cable", "power", ...
    StepKind kind = StepKind::Info;
    QString title;   // short, shown in the step list (translated)
    QString heading; // translated
    // Translated; simple rich text (<b>, <br>) allowed. WizardView.qml shows it as StyledText,
    // the only rich-text label of the app (ADR-0184): `body` must be a constant translated string,
    // never built with .arg() from error details, device names, paths or other runtime data.
    QString body;
    QString illustration; // slot id (ADR-0076) or ""
    // Embedded: "probe-picker" | "firmware-source" | "phase-progress" | ... (WizardRegistry::
    // addEmbedded). ADR-0292: a step of another kind may name a control too; WizardView shows it
    // below the step's own content (checks, choices), loaded with `vm` = embeddedViewModel().
    QString embedded;
    // ADR-0290: properties set on the loaded control (e.g. {readOnly: true} for the probe picker of
    // the setup wizard). Applied by WizardViewModel::applyEmbeddedOptions on every change of the
    // step: an unknown key (no such property, or "vm") is ignored and logged; a key that a later
    // step of the same control leaves out gets the control's own value back.
    QVariantMap embeddedOptions;
    QStringList commands; // Commands
    QVariantList choices; // Choice: [{id, title, subtitle, selected}]
    QString primaryText;  // the default button ("Next", "Check again", "Flash", "Finish")
    bool showInStepList = true;
    // Additions to the plan's sketch (documented in plan 0007 Implementation notes):
    QString linkText; // Info: an optional link below the body
    QString linkUrl;  // opened by WizardView: a constant URL, never runtime data (ADR-0184)
    // Done (and others): extra buttons [{id, text, enabled}] -> Wizard::action; `enabled` is
    // optional (default true; plan 0008: a disabled button that names why, ADR-0291).
    QVariantList actions;

    // The step for QML (keys as the members; `kind` as int).
    [[nodiscard]] QVariantMap toMap() const;
};

class Wizard : public QObject {
    Q_OBJECT

public:
    explicit Wizard(QObject* parent) : QObject(parent) {}

    [[nodiscard]] virtual QString id() const = 0;    // kebab-case (ADR-0067)
    [[nodiscard]] virtual QString title() const = 0; // translated
    // Called once; `context` = the error that launched the wizard (may be invalid), `tab` = the
    // tab it works on (nullptr for global wizards).
    //
    // The tab is not owned and may close while the wizard is open. A wizard keeps it only as
    // QPointer<DeviceTabViewModel> (never a raw pointer or reference) and checks it before every
    // use. When the tab closes, WizardViewModel calls cancelOperation() and closes the wizard
    // before the tab shuts down its session (review V2); the wizard must not start anything on
    // the tab after that. The test wizard (app/gui/tests/support/test_wizard.*) shows the pattern.
    virtual void start(const ErrorInfo& context, DeviceTabViewModel* tab) = 0;
    // ADR-0456: the launcher's arguments ({"mode": "add"} / {"mode": "edit", "index": N}), before
    // the wizard is shown. False refuses the wizard (it is deleted, nothing opens). The default
    // accepts no arguments: wizards without arguments are unchanged.
    [[nodiscard]] virtual bool prepare(const QVariantMap& arguments, DeviceTabViewModel* tab) {
        (void)tab;
        return arguments.isEmpty();
    }
    [[nodiscard]] virtual std::vector<WizardStep> plannedSteps() const = 0; // for the step list
    [[nodiscard]] virtual WizardStep current() const = 0;
    virtual void primary() = 0; // the default button
    virtual void back() = 0;
    virtual void choose(const QString& choiceId) { (void)choiceId; } // Choice steps
    [[nodiscard]] virtual bool canBack() const = 0;
    [[nodiscard]] virtual bool canPrimary() const = 0;
    // Non-empty while an operation of the wizard runs: the question of the Cancel confirmation.
    [[nodiscard]] virtual QString busyCancelText() const { return {}; }
    // Plan 0033 (LTE update): false while nothing may be cancelled (Cancel, × and Esc disabled),
    // and the buttons of the Cancel confirmation ("" = "Cancel and close" / "Keep going").
    [[nodiscard]] virtual bool canCancel() const { return true; }
    [[nodiscard]] virtual QString cancelAcceptText() const { return {}; }
    [[nodiscard]] virtual QString cancelRejectText() const { return {}; }
    // Plan 0051 (ADR-0381): a third button of the Cancel confirmation ("" = none) and its action
    // (e.g. the LTE update's "Write back": the wizard stays open and ends by itself).
    [[nodiscard]] virtual QString cancelAlternativeText() const { return {}; }
    virtual void cancelAlternative() {}
    virtual void cancelOperation() {}
    [[nodiscard]] virtual CheckListModel* checks() { return nullptr; }     // Checks steps
    [[nodiscard]] virtual QObject* embeddedViewModel() { return nullptr; } // Embedded steps
    // The dialog closes (any reason except the tab closing); the wizard may put the tab back as it
    // found it (plan 0009 review: the Connect wizard restores the tab's probe). Default: nothing.
    virtual void aboutToClose() {}
    // A button of WizardStep::actions; the default hands the action off to the application.
    virtual void action(const QString& actionId) { emit handOff(actionId); }

signals:
    void changed();                // step, buttons or checks changed
    void finished(bool completed); // the wizard closes
    // "open-console", "open-flash-page", "open-settings:<id>"; plan 0033: the target.protected
    // topic hands off "open-flash-page:recover:<target>" ([Recover…] shown once, ADR-0236).
    void handOff(const QString& action);
    // ADR-0297: opens the wizard that `error` names (ErrorInfo::wizard) on the same tab with the
    // error as its context (detail kept), after this wizard has closed. The wizard emits
    // finished() right after it (e.g. the flash wizard's [Help me fix this] opens the matching
    // troubleshooting topic; troubleshooting's failed USB check opens the setup wizard's USB step).
    void handOffError(const hwio::gui::ErrorInfo& error);
};

struct WizardDescriptor {
    WizardId id = WizardId::Troubleshooting;
    bool perTab = true; // false: a global wizard (setup)
    // ADR-0393: needs a device connected to this computer; refused on a remote-support tab.
    bool localDeviceOnly = false;
    // Creates the wizard with `parent` as Qt parent (ownership).
    std::function<Wizard*(QObject* parent)> create;
};

} // namespace hwio::gui
