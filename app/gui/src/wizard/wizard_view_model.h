#pragma once

// WizardViewModel - one wizard host (plan/features/0007, ADR-0067; plan 0052, ADR-0386): every
// device tab owns one (DeviceTabViewModel.wizard), the application one more for global wizards
// (AppViewModel.globalWizard); each is shown by a WizardView. Generic: it holds the Wizard object
// and turns its current step, buttons and checks into properties; the step machine itself is the
// Wizard.
//
// Cancel: while the wizard runs an operation (busyCancelText non-empty) cancel() asks first
// (cancelConfirmationNeeded); cancel(true) cancels the operation and the view closes when the
// wizard is no longer busy. A wizard bound to a tab is closed (its operation cancelled) when the
// tab closes: DeviceTabViewModel::shutdown() calls tabClosing() before it releases the session
// (review V2); the tab's `destroyed` signal is only a fallback. Owned by its tab or by
// AppViewModel (Qt parent). GUI thread only.

#include "wizard/check_list_model.h"
#include "wizard/wizard.h"

#include <QByteArray>
#include <QHash>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QStringList>
#include <QUrl>
#include <QVariantList>
#include <QVariantMap>
#include <QtQmlIntegration>

#include <expected>
#include <functional>
#include <vector>

namespace hwio::gui {

class DeviceTabViewModel;
class WizardRegistry;

class WizardViewModel : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Owned by AppViewModel")

    Q_PROPERTY(bool open READ isOpen NOTIFY openChanged)
    Q_PROPERTY(QString wizardId READ wizardId NOTIFY openChanged)
    Q_PROPERTY(QString title READ title NOTIFY changed)
    // [{id, title, state: "done" | "current" | "pending"}] of the steps shown in the step list.
    Q_PROPERTY(QVariantList steps READ steps NOTIFY changed)
    Q_PROPERTY(int currentIndex READ currentIndex NOTIFY changed) // in `steps`, -1 when hidden
    Q_PROPERTY(QVariantMap step READ step NOTIFY changed)         // WizardStep::toMap()
    Q_PROPERTY(QString stepLabel READ stepLabel NOTIFY changed)   // "Step 2 of 4 · Cable"
    Q_PROPERTY(
        QString stepAnnouncement READ stepAnnouncement NOTIFY changed) // "Step 2 of 4, Cable"
    Q_PROPERTY(bool canBack READ canBack NOTIFY changed)
    Q_PROPERTY(bool canPrimary READ canPrimary NOTIFY changed)
    Q_PROPERTY(QString busyCancelText READ busyCancelText NOTIFY changed)
    // Plan 0033: Wizard::canCancel and the texts of the Cancel confirmation ("" = the defaults).
    Q_PROPERTY(bool canCancel READ canCancel NOTIFY changed)
    Q_PROPERTY(QString cancelAcceptText READ cancelAcceptText NOTIFY changed)
    Q_PROPERTY(QString cancelRejectText READ cancelRejectText NOTIFY changed)
    Q_PROPERTY(QString cancelAlternativeText READ cancelAlternativeText NOTIFY changed) // 0051
    Q_PROPERTY(hwio::gui::CheckListModel* checks READ checks NOTIFY changed)
    Q_PROPERTY(QObject* embedded READ embedded NOTIFY changed)
    Q_PROPERTY(QUrl embeddedSource READ embeddedSource NOTIFY changed)
    Q_PROPERTY(bool closing READ closing NOTIFY changed) // waiting for a cancelled operation
    // Plan 0074 S4: the "Drag to rotate" hint under a 3D model, shown until the first drag in this
    // application session (Illustration.qml reads and resets it on AppViewModel.globalWizard).
    Q_PROPERTY(bool modelHintVisible READ modelHintVisible NOTIFY modelHintVisibleChanged)

public:
    // `copy` (plan 0028, ADR-0202): AppViewModel::copyToClipboard (clipboard + toast); empty =
    // CommandBlock [Copy] does nothing (tests).
    explicit WizardViewModel(const WizardRegistry& registry, QObject* parent = nullptr,
                             std::function<void(const QString&)> copy = {});
    ~WizardViewModel() override;
    WizardViewModel(const WizardViewModel&) = delete;
    WizardViewModel& operator=(const WizardViewModel&) = delete;
    WizardViewModel(WizardViewModel&&) = delete;
    WizardViewModel& operator=(WizardViewModel&&) = delete;

    // Shows `wizard` (this object becomes its Qt parent) and calls Wizard::start. False (the
    // wizard is deleted) when this instance has a wizard open already (ADR-0386: one per tab).
    bool start(Wizard* wizard, const ErrorInfo& context, DeviceTabViewModel* tab);
    // `tab` is about to close (AppViewModel::removeTab, before DeviceTabViewModel::shutdown()):
    // when the open wizard works on it, its operation is cancelled (Wizard::cancelOperation) and
    // the view closes while the tab and its session still exist. Other tabs: nothing happens.
    void tabClosing(const DeviceTabViewModel* tab);

    [[nodiscard]] bool isOpen() const { return !m_wizard.isNull(); }
    [[nodiscard]] QString wizardId() const;
    [[nodiscard]] QString title() const;
    [[nodiscard]] QVariantList steps() const;
    [[nodiscard]] int currentIndex() const;
    [[nodiscard]] QVariantMap step() const;
    [[nodiscard]] QString stepLabel() const;
    [[nodiscard]] QString stepAnnouncement() const;
    [[nodiscard]] bool canBack() const;
    [[nodiscard]] bool canPrimary() const;
    [[nodiscard]] QString busyCancelText() const;
    [[nodiscard]] bool canCancel() const;
    [[nodiscard]] QString cancelAcceptText() const;
    [[nodiscard]] QString cancelRejectText() const;
    [[nodiscard]] QString cancelAlternativeText() const;
    [[nodiscard]] CheckListModel* checks() const;
    [[nodiscard]] QObject* embedded() const;
    [[nodiscard]] QUrl embeddedSource() const;
    [[nodiscard]] bool closing() const noexcept { return m_closing; }
    [[nodiscard]] Wizard* wizard() const { return m_wizard.data(); }
    [[nodiscard]] DeviceTabViewModel* tab() const;

    Q_INVOKABLE void primary();
    Q_INVOKABLE void back();
    Q_INVOKABLE void choose(const QString& choiceId);
    Q_INVOKABLE void action(const QString& actionId);
    // Esc / ×. While busy and !force: cancelConfirmationNeeded(busyCancelText).
    Q_INVOKABLE void cancel(bool force = false);
    // Plan 0051 (ADR-0381): the third button of the Cancel confirmation; the wizard stays open.
    Q_INVOKABLE void cancelAlternative();
    Q_INVOKABLE void copyText(const QString& text); // CommandBlock [Copy]
    // ADR-0290: sets the current step's WizardStep::embeddedOptions on `item` (the loaded Embedded
    // control; WizardView calls it when the control is loaded and on every change). A key that
    // is not a property of `item`, or "vm" (set by the dialog), is ignored with a warning. A key
    // set by an earlier step and missing now gets the value the control had before it was first
    // set (remembered per control object). Null `item` or no wizard: nothing happens.
    Q_INVOKABLE void applyEmbeddedOptions(QObject* item);

    // ADR-0076: the image of an illustration slot: the dark variant in the dark theme when it
    // exists, else the light one, else the placeholder (also for an empty slot id). Plan 0074 P2
    // (ADR-0498): each variant is <name>.png when it exists, else <name>.svg.
    Q_INVOKABLE [[nodiscard]] static QUrl illustrationUrl(const QString& slot, bool dark);
    // The slots of plan 0007's table (shared by 0008-0010; 0008 adds setup-welcome).
    [[nodiscard]] static QStringList illustrationSlots();
    // True when the slot has its own image, PNG or SVG (not the placeholder fallback).
    [[nodiscard]] static bool hasIllustration(const QString& slot);

    // ADR-0489: translatable labels over a drawing (board name, header names, pin 1, "Connect
    // here"), from app/gui/assets/wizard/<slot>.labels.json, shared by the light and the dark
    // variant. The images themselves stay without text (ADR-0076).
    struct IllustrationLabel {
        QString id;             // one of illustrationLabelIds()
        double x = 0.0;         // the label's centre, fraction of the drawing's width (0..1)
        double y = 0.0;         // the label's centre, fraction of the drawing's height (0..1)
        bool highlight = false; // marks the connector of the step (accent colour)
    };
    // Bounds of a labels file: at most this many labels and bytes (a longer file is rejected).
    static constexpr qsizetype maxIllustrationLabels = 16;
    static constexpr qsizetype maxIllustrationLabelsFileSize = qsizetype{16} * 1024;
    // Parses a labels file: {"labels": [{"id", "x", "y", "highlight"?}, ...]}. Rejects (with an
    // English reason for the log) bad JSON, an unknown id, a position outside 0..1 and a file over
    // the bounds above.
    [[nodiscard]] static std::expected<std::vector<IllustrationLabel>, QString>
    parseIllustrationLabels(const QByteArray& json);
    // The ids a labels file may use.
    [[nodiscard]] static QStringList illustrationLabelIds();
    // The translated text of a label id ("" for an unknown id).
    [[nodiscard]] static QString illustrationLabelText(const QString& id);
    // The slots that have a labels file, parsed once at first use (a file that does not parse is
    // logged and has no labels).
    [[nodiscard]] static const QHash<QString, std::vector<IllustrationLabel>>&
    illustrationLabelSets();
    // The labels of a slot for Illustration.qml: [{id, text, x, y, highlight}], text translated
    // now; [] for a slot without labels (also the placeholder and an unknown slot).
    Q_INVOKABLE [[nodiscard]] static QVariantList illustrationLabels(const QString& slot);

    // Plan 0074 S4 (ADR-0496, ADR-0498): a slot with a 3D model has a view file
    // app/gui/assets/wizard/<slot>.view.json (model3d/view_spec.h) whose label ids all have a text;
    // Illustration.qml then shows the model (ModelView) and falls back to the slot's picture
    // (illustrationUrl) when the model view fails. The view files are parsed once at first use (a
    // file that does not parse, or names a label without a text, is logged and has no model).
    Q_INVOKABLE [[nodiscard]] static bool hasModel(const QString& slot);
    // The labels of a slot's 3D model for Illustration.qml: [{id, text, highlight}] in the order of
    // the view file (the order of ModelView.labelPositions), text translated now; [] for a slot
    // without a model.
    Q_INVOKABLE [[nodiscard]] static QVariantList modelLabels(const QString& slot);
    [[nodiscard]] bool modelHintVisible() const noexcept { return m_modelHintVisible; }
    // The user dragged a 3D model: the hint is hidden for the rest of the session.
    Q_INVOKABLE void modelDragged();

signals:
    void openChanged();
    void changed();
    void cancelConfirmationNeeded(const QString& text);
    // The open wizard should be shown (another wizard was asked for in this instance).
    void raiseRequested();
    void handOff(const QString& action, hwio::gui::DeviceTabViewModel* tab);
    // ADR-0297: Wizard::handOffError with the wizard's tab.
    void handOffError(const hwio::gui::ErrorInfo& error, hwio::gui::DeviceTabViewModel* tab);
    void modelHintVisibleChanged();

private:
    void close(bool completed);
    void onWizardChanged();

    const WizardRegistry& m_registry;
    std::function<void(const QString&)> m_copy;
    QPointer<Wizard> m_wizard; // child while open
    QPointer<DeviceTabViewModel> m_tab;
    bool m_tabBound = false;
    bool m_closing = false;
    bool m_tabClosing = false; // close() because the tab closes: no aboutToClose()
    // ADR-0290: the control the options were last applied to and the values its optioned
    // properties had before (restored when a step leaves a key out). Bounded by the keys of
    // embeddedOptions.
    QPointer<QObject> m_optionsItem;
    QVariantMap m_optionsDefaults;
    bool m_modelHintVisible = true;
};

} // namespace hwio::gui
