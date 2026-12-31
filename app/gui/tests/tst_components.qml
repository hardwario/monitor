// Base components in light and dark (plan 0004, A3): HButton, HToolButton, ErrorPanel,
// WarningBanner, Toast, ConfirmDialog, EmptyState, ShortcutsView, PhaseStepper.
import QtQuick
import QtQuick.Controls
import QtTest
import HardwarioMonitor

TestCase {
    id: testCase

    width: 900
    height: 700
    visible: true

    Component {
        id: buttonComponent

        HButton {}
    }

    Component {
        id: toolButtonComponent

        HToolButton {}
    }

    Component {
        id: errorPanelComponent

        ErrorPanel {
            width: 700
        }
    }

    Component {
        id: bannerComponent

        WarningBanner {
            width: 700
        }
    }

    Component {
        id: dialogComponent

        ConfirmDialog {}
    }

    Component {
        id: emptyComponent

        EmptyState {}
    }

    Component {
        id: stepperComponent

        PhaseStepper {
            width: 700
        }
    }

    Component {
        id: toastComponent

        Toast {}
    }

    Component {
        id: spinComponent

        // Bound like AdvancedPopover: the owner writes its source on steps and on typed values.
        StepSpinBox {
            id: bound

            property int source: 1

            value: bound.source
            onStepped: newValue => bound.source = newValue
            onValueModified: bound.source = bound.value
        }
    }

    Component {
        id: overlayComponent

        ShortcutsView {
            width: 800
            height: 560
        }
    }

    function initTestCase() {
        // Worker-thread log messages bypass Qt Test's per-row handler (TSan, review 0009).
        testSupport.routeWorkerThreadMessages();
    }

    function themes() {
        return [{ tag: "light", theme: "light" }, { tag: "dark", theme: "dark" }];
    }

    function cleanupTestCase() {
        AppViewModel.theme = "system";
        AppViewModel.shortcutOverlayVisible = false;
    }

    function setTheme(theme) {
        AppViewModel.theme = theme;
        compare(Theme.dark, theme === "dark");
    }

    function test_buttons_data() {
        return themes();
    }

    function test_buttons(data) {
        setTheme(data.theme);
        const primary = createTemporaryObject(buttonComponent, testCase, { kind: "primary", text: "Connect" });
        const danger = createTemporaryObject(buttonComponent, testCase, { kind: "danger", text: "Erase everything", y: 80 });
        const normal = createTemporaryObject(buttonComponent, testCase, { text: "Retry", iconName: "refresh", y: 40 });
        compare(primary.contentColor, Theme.textOnAccentFill);
        compare(primary.baseColor, Theme.accentFill);
        compare(danger.contentColor, Theme.onAccent);
        compare(normal.contentColor, Theme.text);
        compare(primary.height, Theme.controlHeight);
        verify(primary.width >= primary.implicitWidth - 0.5);
        compare(primary.Accessible.name, "Connect");
        let clicked = 0;
        primary.clicked.connect(() => ++clicked);
        mouseClick(primary);
        compare(clicked, 1);
        const tool = createTemporaryObject(toolButtonComponent, testCase,
                                           { iconName: "settings", text: "Settings", shortcutId: "settings.open", y: 120 });
        compare(tool.display, AbstractButton.TextBesideIcon);
        tool.compact = true;
        compare(tool.display, AbstractButton.IconOnly);
        verify(tool.toolTip.text.indexOf("Settings (") === 0, tool.toolTip.text);
        compare(tool.Accessible.name, "Settings");
        waitForRendering(tool);
    }

    // ADR-0367: the text of filled accent controls has a contrast of at least 4.5:1 (WCAG AA) in
    // both themes; in the dark theme it is white on a darker blue.
    function luminance(c) {
        const channel = v => v <= 0.03928 ? v / 12.92 : Math.pow((v + 0.055) / 1.055, 2.4);
        return 0.2126 * channel(c.r) + 0.7152 * channel(c.g) + 0.0722 * channel(c.b);
    }

    function contrast(a, b) {
        const la = luminance(a);
        const lb = luminance(b);
        return (Math.max(la, lb) + 0.05) / (Math.min(la, lb) + 0.05);
    }

    function test_filledAccentContrast_data() {
        return themes();
    }

    function test_filledAccentContrast(data) {
        setTheme(data.theme);
        const ratio = contrast(Theme.accentFill, Theme.textOnAccentFill);
        verify(ratio >= 4.5, `${data.theme}: ${ratio.toFixed(2)}:1`);
        compare(Theme.textOnAccentFill, Qt.color("#FFFFFF"));
        compare(Theme.accentFill, Qt.color(data.theme === "dark" ? "#1D63D8" : "#0B5FCC"));
        // `accent` stays readable as text on the background.
        verify(contrast(Theme.accent, Theme.bg) >= 4.5);
    }

    function test_errorPanel_data() {
        return themes();
    }

    function test_errorPanel(data) {
        setTheme(data.theme);
        const panel = createTemporaryObject(errorPanelComponent, testCase,
                                            { error: testSupport.error("target.no_power", true) });
        verify(panel.visible);
        compare(panel.color, Theme.errorPanelBg);
        compare(findChild(panel, "errorHeadline").text, "The device is not powered.");
        compare(findChild(panel, "errorCause").text, "Probably: the target voltage is 0.0 V.");
        compare(findChild(panel, "errorSuggestion").text, "What to do: connect power, then reconnect.");
        compare(findChild(panel, "errorPrimary").text, "Reconnect");
        compare(panel.primaryAction, ErrorAction.Reconnect);
        // M4 (plan 0007): the wizard is registered (the test wizard), so the button is shown and
        // enabled; it opens the wizard with the error as context.
        const wizard = findChild(panel, "errorWizard");
        verify(wizard.visible);
        verify(wizard.enabled);
        compare(wizard.text, "Help me fix this");
        mouseClick(wizard);
        tryVerify(() => AppViewModel.currentTabViewModel.wizard.open);
        compare(AppViewModel.currentTabViewModel.wizard.wizardId, "connect-device");
        AppViewModel.currentTabViewModel.wizard.cancel(false);
        tryVerify(() => !AppViewModel.currentTabViewModel.wizard.open);
        // Details: code and detail, collapsed at first.
        verify(!findChild(panel, "errorDetails").visible);
        mouseClick(findChild(panel, "errorDetailsToggle"));
        verify(findChild(panel, "errorDetails").visible);
        compare(findChild(panel, "errorDetailsText").text, "target.no_power\nVTref = 0 mV · J-Link 801000001");
        let action = -1;
        panel.actionTriggered.connect(value => action = value);
        mouseClick(findChild(panel, "errorPrimary"));
        compare(action, ErrorAction.Reconnect);
        // A page overrides the primary action.
        panel.primaryAction = ErrorAction.ChooseFile;
        compare(findChild(panel, "errorPrimary").text, "Choose another file");
        // Compact (window height < 700): headline + primary action + chevron.
        panel.compact = true;
        verify(!findChild(panel, "errorCause").visible);
        verify(findChild(panel, "errorPrimaryCompact").visible);
        waitForRendering(panel);
    }

    function test_errorPanelWithoutWizardOrError() {
        const panel = createTemporaryObject(errorPanelComponent, testCase,
                                            { error: testSupport.error("io.read_failed", false) });
        verify(!findChild(panel, "errorWizard").visible);
        compare(findChild(panel, "errorPrimary").text, "Retry");
        // A wizard that is not registered (ble-pairing, ADR-0250): the button is hidden.
        const unregistered = createTemporaryObject(errorPanelComponent, testCase,
                                                   { error: testSupport.defaultError("ble.adapter_off") });
        compare(unregistered.error.wizard, "ble-pairing");
        verify(!findChild(unregistered, "errorWizard").visible);
        const empty = createTemporaryObject(errorPanelComponent, testCase);
        verify(!empty.visible);
    }

    // Plan 0037 (ADR-0258): "Learn more" opens troubleshooting.md#<error id> in the UI language.
    function test_errorPanelLearnMore() {
        const panel = createTemporaryObject(errorPanelComponent, testCase,
                                            { error: testSupport.error("probe.not_found", false) });
        const link = findChild(panel, "errorLearnMore");
        verify(link.visible);
        compare(link.text, "Learn more ↗");
        compare(link.Accessible.name, "Learn more about this error (opens browser)");
        const url = AppViewModel.errorDocsLink("probe.not_found");
        verify(url.startsWith("https://github.com/hardwario/monitor/blob/"), url);
        verify(url.endsWith("/docs/en/troubleshooting.md#probe.not_found"), url);
        // Keyboard: after "What to do", before the primary action.
        link.forceActiveFocus();
        verify(link.activeFocus);
        keyClick(Qt.Key_Tab);
        verify(findChild(panel, "errorPrimary").activeFocus);
        keyClick(Qt.Key_Backtab);
        verify(link.activeFocus);
        // Compact: hidden like the cause and the suggestion.
        panel.compact = true;
        verify(!link.visible);
        // No error: hidden.
        const empty = createTemporaryObject(errorPanelComponent, testCase);
        verify(!findChild(empty, "errorLearnMore").visible);
    }

    // ADR-0248: German (the longest language) in a narrow panel (a page of the 960 x 600 window).
    function test_errorPanelLearnMoreGerman() {
        AppViewModel.setLanguage("de");
        try {
            const panel = createTemporaryObject(errorPanelComponent, testCase,
                                                { error: testSupport.error("probe.not_found", false), width: 420 });
            const link = findChild(panel, "errorLearnMore");
            verify(link.visible);
            verify(link.text !== "Learn more ↗", link.text);
            verify(AppViewModel.errorDocsLink("probe.not_found").endsWith("/docs/de/troubleshooting.md#probe.not_found"));
            waitForRendering(panel);
            const right = link.mapToItem(panel, link.width, 0).x;
            verify(right <= panel.width - Theme.spacingM, right + " > " + panel.width);
        } finally {
            AppViewModel.setLanguage("en");
        }
    }

    function test_actionTexts() {
        const panel = createTemporaryObject(errorPanelComponent, testCase,
                                            { error: testSupport.error("dependency.jlink_not_found", false) });
        compare(findChild(panel, "errorPrimary").text, "Open Settings");
        panel.primaryAction = ErrorAction.Dismiss;
        compare(findChild(panel, "errorPrimary").text, "Dismiss");
    }

    function test_warningBanner_data() {
        return themes();
    }

    function test_warningBanner(data) {
        setTheme(data.theme);
        const banner = createTemporaryObject(bannerComponent, testCase, { text: "312 lines were dropped." });
        compare(banner.color, Theme.warningPanelBg);
        compare(findChild(banner, "bannerText").text, "312 lines were dropped.");
        let dismissed = 0;
        banner.dismissed.connect(() => ++dismissed);
        mouseClick(findChild(banner, "bannerDismiss"));
        compare(dismissed, 1);
        // Without an ErrorInfo there is no [Details].
        verify(!findChild(banner, "bannerDetailsToggle").visible);
        waitForRendering(banner);
    }

    // Plan 0005 amendment of 0004 (2026-10-16): a backend warning has [Details].
    function test_warningBannerDetails() {
        const banner = createTemporaryObject(bannerComponent, testCase, {
            text: "The J-Link firmware is outdated.",
            details: testSupport.error("probe.firmware_outdated", false)
        });
        const toggle = findChild(banner, "bannerDetailsToggle");
        verify(toggle.visible);
        verify(!findChild(banner, "bannerDetails").visible);
        const collapsedHeight = banner.height;
        mouseClick(toggle);
        verify(findChild(banner, "bannerDetails").visible);
        compare(findChild(banner, "bannerDetailsText").text,
                "probe.firmware_outdated\nVTref = 0 mV · J-Link 801000001");
        compare(findChild(banner, "bannerCause").text, "Probably: the target voltage is 0.0 V.");
        // Plan 0037 (ADR-0258): "Learn more" with the details.
        const learnMore = findChild(banner, "bannerLearnMore");
        verify(learnMore.visible);
        compare(learnMore.Accessible.name, "Learn more about this error (opens browser)");
        tryVerify(() => banner.height > collapsedHeight);
        mouseClick(toggle);
        verify(!findChild(banner, "bannerDetails").visible);
        verify(!learnMore.visible);
        // Another warning starts collapsed.
        mouseClick(toggle);
        banner.details = testSupport.error("io.write_failed", false);
        verify(!banner.detailsExpanded);
    }

    function test_confirmDialog_data() {
        return themes();
    }

    function test_confirmDialog(data) {
        setTheme(data.theme);
        const dialog = createTemporaryObject(dialogComponent, testCase, {
            title: "Erase everything on the application MCU?",
            body: "This erases:",
            items: ["Firmware (flash)", "UICR configuration"],
            consequence: "This cannot be undone.",
            acceptText: "Erase everything"
        });
        let accepted = 0;
        let rejected = 0;
        dialog.accepted.connect(() => ++accepted);
        dialog.rejected.connect(() => ++rejected);
        dialog.open();
        tryVerify(() => dialog.opened);
        const reject = findChild(dialog, "dialogReject");
        tryVerify(() => reject.activeFocus); // Cancel is the default
        compare(findChild(dialog, "dialogAccept").kind, "danger");
        keyClick(Qt.Key_Escape);
        tryVerify(() => !dialog.visible);
        compare(rejected, 1);
        dialog.open();
        tryVerify(() => dialog.opened);
        mouseClick(findChild(dialog, "dialogAccept"));
        tryVerify(() => !dialog.visible);
        compare(accepted, 1);
    }

    function test_emptyState_data() {
        return themes();
    }

    function test_emptyState(data) {
        setTheme(data.theme);
        const empty = createTemporaryObject(emptyComponent, testCase, {
            iconName: "probe", headline: "No J-Link probe found", text: "Connect the J-Link.", actionText: "Refresh"
        });
        compare(findChild(empty, "emptyHeadline").text, "No J-Link probe found");
        let triggered = 0;
        empty.actionTriggered.connect(() => ++triggered);
        mouseClick(findChild(empty, "emptyAction"));
        compare(triggered, 1);
    }

    function test_phaseStepper_data() {
        return themes();
    }

    function test_phaseStepper(data) {
        setTheme(data.theme);
        const stepper = createTemporaryObject(stepperComponent, testCase, {
            phases: [{ title: "Connecting", state: "done" }, { title: "Programming", state: "current" },
                     { title: "Verifying", state: "pending" }],
            progress: 0.51,
            detailText: "412 / 803 kB · 51 % · 0:07"
        });
        const progress = findChild(stepper, "phaseProgress");
        compare(progress.value, 0.51);
        compare(progress.indeterminate, false);
        stepper.progress = -1;
        compare(progress.indeterminate, true);
        let cancelled = 0;
        stepper.cancelRequested.connect(() => ++cancelled);
        mouseClick(findChild(stepper, "phaseCancel"));
        compare(cancelled, 1);
        waitForRendering(stepper);
    }

    // Review S15, S16, S20: +/− snap to the step grid through the owner, the `value` binding
    // stays, the wheel steps once per 120, held buttons auto-repeat; typed values stay exact.
    function test_stepSpinBox() {
        const box = createTemporaryObject(spinComponent, testCase, { from: 1, to: 1000, step: 10, y: 300 });
        box.forceActiveFocus();
        keyClick(Qt.Key_Up);
        compare(box.value, 10);
        compare(box.source, 10);
        keyClick(Qt.Key_Up);
        compare(box.value, 20);
        // The binding survives the steps: a change of the source is shown (S16).
        box.source = 15;
        compare(box.value, 15);
        keyClick(Qt.Key_Down);
        compare(box.value, 10);
        box.source = 500;
        compare(box.value, 500);
        box.source = 10;
        // The + and − buttons.
        mousePress(box.up.indicator);
        mouseRelease(box.up.indicator);
        compare(box.value, 20);
        mousePress(box.down.indicator);
        mouseRelease(box.down.indicator);
        compare(box.value, 10);
        // Held +: auto-repeat after 300 ms.
        mousePress(box.up.indicator);
        wait(700);
        mouseRelease(box.up.indicator);
        verify(box.value >= 40, box.value);
        box.source = 10;
        // The wheel: one step per 120 (touchpad deltas accumulate).
        mouseWheel(box, box.width / 2, box.height / 2, 0, 120);
        compare(box.value, 20);
        mouseWheel(box, box.width / 2, box.height / 2, 0, 40);
        mouseWheel(box, box.width / 2, box.height / 2, 0, 40);
        compare(box.value, 20);
        mouseWheel(box, box.width / 2, box.height / 2, 0, 40);
        compare(box.value, 30);
        mouseWheel(box, box.width / 2, box.height / 2, 0, -120);
        compare(box.value, 20);
        // Typed: exact.
        box.contentItem.selectAll();
        keyClick(Qt.Key_1);
        keyClick(Qt.Key_5);
        keyClick(Qt.Key_Return);
        compare(box.value, 15);
        compare(box.source, 15);
        box.source = 500;
        compare(box.value, 500); // still bound after typing
        // Bounds.
        box.source = 995;
        keyClick(Qt.Key_Up);
        compare(box.value, 1000);
    }

    function test_toast() {
        const toasts = createTemporaryObject(toastComponent, testCase);
        AppViewModel.showToast("Firmware flashed and verified in 14 s.");
        tryVerify(() => findChild(toasts, "toast") !== null);
        compare(findChild(toasts, "toast").color, Theme.text);
    }

    // Plan 0052 (ADR-0387): the keyboard shortcuts view; Esc closes it (AppViewModel.closeView).
    function test_shortcutOverlay() {
        AppViewModel.shortcutOverlayVisible = true;
        compare(AppViewModel.overlayView, "shortcuts");
        const overlay = createTemporaryObject(overlayComponent, testCase);
        verify(AppViewModel.shortcuts.groups.length >= 2);
        verify(findChild(overlay, "shortcutKeys") !== null);
        tryVerify(() => findChild(overlay, "shortcutsTitle").activeFocus);
        keyClick(Qt.Key_Escape);
        tryCompare(AppViewModel, "shortcutOverlayVisible", false);
    }

    name: "Components"
    when: windowShown
}
