// "Will you use a J-Link?" (plan/features/0078; ADR-0506, ADR-0507, ADR-0508): the J-Link block on
// Welcome only when J-Link Software is not found and the answer stored on leaving Welcome; while
// J-Link is off the Flash page, the J-Link / nRF Util sections, Help's J-Link entries and the
// [J-Link] button are hidden; a deep link reveals a section for one visit; the Settings switch
// (with D9); the auto-detect banner's buttons; the ErrorPanel's [Turn on J-Link]; the D16 empty
// state; no probe scan (no library load) while off; the Welcome step with both blocks at
// 960 x 600.
import QtQuick
import QtQuick.Controls
import QtTest
import HardwarioMonitor

TestCase {
    id: testCase

    property var window: null

    name: "JLinkUse"
    when: windowShown

    function findAll(parent, name) {
        let result = [];
        const children = parent && parent.children ? parent.children : [];
        for (let i = 0; i < children.length; ++i) {
            if (children[i].objectName === name)
                result.push(children[i]);
            result = result.concat(findAll(children[i], name));
        }
        return result;
    }

    function effectivelyVisible(item) {
        for (let current = item; current; current = current.parent) {
            if (!current.visible)
                return false;
        }
        return true;
    }

    function find(name) {
        const items = findAll(window.contentItem, name).filter(effectivelyVisible);
        return items.length > 0 ? items[0] : null;
    }

    // A click that is never merged with the previous one into a double click.
    function click(item) {
        mouseClick(item, item.width / 2, item.height / 2, Qt.LeftButton, Qt.NoModifier,
                   Qt.styleHints.mouseDoubleClickInterval + 50);
    }

    function railItems(title) {
        return findAll(find("navRail"), "railItem").filter(item => item.text === title && effectivelyVisible(item));
    }

    function setupView() {
        return find("globalWizardView");
    }

    function closeSetup() {
        if (AppViewModel.globalWizard.open)
            AppViewModel.globalWizard.cancel(true);
        tryVerify(() => !AppViewModel.globalWizard.open);
    }

    function turnOff() {
        verify(testSupport.setSetting("ui/useJLink", "off"));
        tryVerify(() => !AppViewModel.jlinkUse.enabled);
    }

    function initTestCase() {
        testSupport.routeWorkerThreadMessages();
        window = Qt.createComponent("HardwarioMonitor", "Main").createObject(testCase);
        verify(window !== null);
    }

    function cleanupTestCase() {
        closeSetup();
        verify(testSupport.setSetting("ui/useJLink", "on"));
        window.destroy();
        wait(50);
        testSupport.resetTabs();
        AppViewModel.setLanguage("en");
    }

    function init() {
        window.width = 1280;
        window.height = 800;
        AppViewModel.setLanguage("en");
        testSupport.setJLinkSoftwarePresent(true);
        verify(testSupport.setSetting("ui/mode", "advanced"));
        verify(testSupport.setSetting("ui/offerJLink", true));
        verify(testSupport.setSetting("ui/useJLink", "on"));
        testSupport.resetTabs();
        tryVerify(() => find("navRail") !== null);
    }

    function cleanup() {
        closeSetup();
        AppViewModel.closeSettings();
    }

    // D11: off hides the [J-Link] button and view, Flash in the rail and Help's J-Link entries;
    // on brings them back.
    function test_offHidesTheJLinkItems() {
        tryVerify(() => find("transportJLink") !== null);
        compare(railItems("Flash").length, 1);
        turnOff();
        testSupport.resetTabs();
        tryCompare(AppViewModel.currentTabViewModel, "transport", "ble");
        tryVerify(() => find("transportBluetooth") !== null);
        verify(find("transportJLink") === null);
        verify(find("jlinkView") === null);
        compare(railItems("Flash").length, 0);
        compare(railItems("Console").length, 1);

        click(find("railHelp"));
        const menu = findChild(window, "helpMenu");
        tryVerify(() => menu.opened);
        verify(!findChild(menu, "helpConnect").visible);
        verify(!findChild(menu, "helpFlash").visible);
        verify(findChild(menu, "helpSetup").visible); // D12
        verify(findChild(menu, "helpTroubleshoot").visible); // Bluetooth topics
        menu.close();
        tryVerify(() => !menu.visible);

        verify(testSupport.setSetting("ui/useJLink", "on"));
        tryVerify(() => find("transportJLink") !== null);
        tryVerify(() => railItems("Flash").length === 1);
        click(find("railHelp"));
        tryVerify(() => menu.opened);
        verify(findChild(menu, "helpConnect").visible);
        verify(findChild(menu, "helpFlash").visible);
        menu.close();
    }

    // No library load while off: Choose device never runs the probe scanner.
    function test_noProbeScanWhileOff() {
        turnOff();
        testSupport.resetTabs();
        tryCompare(AppViewModel.currentTabViewModel, "transport", "ble");
        wait(700); // a scan started while J-Link was on is delivered
        const before = testSupport.probeScanCount();
        AppViewModel.newTab();
        tryCompare(AppViewModel, "currentTab", 1);
        verify(!AppViewModel.currentTabViewModel.picker.active);
        wait(1500); // five scan intervals
        compare(testSupport.probeScanCount(), before);
        verify(!AppViewModel.currentTabViewModel.picker.active);
        // Positive control: turned on with the J-Link view shown, the scanner scans.
        verify(testSupport.setSetting("ui/useJLink", "on"));
        AppViewModel.currentTabViewModel.transport = "jlink";
        tryVerify(() => AppViewModel.currentTabViewModel.picker.active);
        tryVerify(() => testSupport.probeScanCount() > before, 5000);
    }

    // Settings › General: the switch hides / shows the J-Link sections; on without J-Link
    // Software opens the setup wizard at the J-Link Software step (D9).
    function test_settingsSwitch() {
        AppViewModel.openGlobalPage("settings");
        tryVerify(() => find("useJLinkSwitch") !== null);
        verify(find("section_jlink") !== null);
        verify(find("section_nrfutil") !== null);
        // The sections are rebuilt when they change: the switch is looked up for each click.
        const toggle = () => find("useJLinkSwitch");
        verify(toggle().checked);
        click(toggle());
        tryVerify(() => !AppViewModel.jlinkUse.enabled);
        compare(testSupport.setting("ui/useJLink"), "off");
        tryVerify(() => find("section_jlink") === null);
        verify(find("section_nrfutil") === null);
        tryVerify(() => toggle() !== null && !toggle().checked);
        // After a click the switch still follows the setting (the banner, an error's button).
        AppViewModel.jlinkUse.setEnabled(true);
        tryVerify(() => toggle() !== null && toggle().checked);
        AppViewModel.jlinkUse.setEnabled(false);
        tryVerify(() => toggle() !== null && !toggle().checked);
        waitForRendering(window.contentItem);
        click(toggle()); // J-Link Software found: on only
        tryVerify(() => AppViewModel.jlinkUse.enabled);
        tryVerify(() => find("section_jlink") !== null);
        verify(!AppViewModel.globalWizard.open);

        testSupport.setJLinkSoftwarePresent(false);
        tryVerify(() => toggle() !== null && toggle().checked);
        waitForRendering(window.contentItem);
        click(toggle());
        tryVerify(() => !AppViewModel.jlinkUse.enabled);
        tryVerify(() => toggle() !== null && !toggle().checked);
        waitForRendering(window.contentItem);
        click(toggle());
        tryVerify(() => AppViewModel.globalWizard.open);
        compare(AppViewModel.globalWizard.wizardId, "first-run-setup");
        compare(AppViewModel.globalWizard.step.heading, "J-Link Software");
        verify(AppViewModel.jlinkUse.enabled);
    }

    // D13 (ADR-0361): Settings opened at a section hidden by J-Link off shows it for this visit.
    function test_deepLinkRevealsTheSection() {
        turnOff();
        AppViewModel.openSettings("jlink");
        tryVerify(() => find("section_jlink") !== null);
        const notes = findAll(find("section_jlink"), "revealNote").filter(effectivelyVisible);
        compare(notes.length, 1);
        compare(notes[0].text, "Shown because it was needed. J-Link is turned off in Settings › General.");
        verify(find("section_nrfutil") === null);
        AppViewModel.currentTab = 0; // leave Settings
        AppViewModel.openGlobalPage("settings");
        tryVerify(() => find("settingsPage") !== null);
        tryVerify(() => find("section_jlink") === null);
    }

    // D18, D19: the banner and its three buttons.
    function test_offerBanner_data() {
        return [{ tag: "turnOn" }, { tag: "notNow" }, { tag: "dontAskAgain" }];
    }

    function test_offerBanner(data) {
        turnOff();
        verify(find("jlinkOfferBanner") === null);
        testSupport.reportJLinkDetected(true);
        tryVerify(() => find("jlinkOfferBanner") !== null);
        compare(find("jlinkOfferText").text, "A J-Link probe is connected. Turn on J-Link support?");
        if (data.tag === "turnOn") {
            click(find("jlinkOfferTurnOn"));
            tryVerify(() => AppViewModel.jlinkUse.enabled);
            compare(testSupport.setting("ui/useJLink"), "on");
            verify(!AppViewModel.globalWizard.open); // J-Link Software found: no setup (D9)
        } else if (data.tag === "notNow") {
            click(find("jlinkOfferNotNow"));
            verify(!AppViewModel.jlinkUse.enabled);
            verify(AppViewModel.jlinkUse.offersEnabled);
            compare(testSupport.setting("ui/offerJLink"), "true");
        } else {
            click(find("jlinkOfferNever"));
            verify(!AppViewModel.jlinkUse.enabled);
            verify(!AppViewModel.jlinkUse.offersEnabled);
            compare(testSupport.setting("ui/offerJLink"), "false");
        }
        tryVerify(() => find("jlinkOfferBanner") === null);
        verify(!AppViewModel.jlinkUse.offer);

        // The other text: J-Link Software installed.
        if (data.tag === "notNow") {
            testSupport.reportJLinkDetected(false);
            tryVerify(() => find("jlinkOfferBanner") !== null);
            compare(find("jlinkOfferText").text, "J-Link Software is installed. Turn on J-Link support?");
            click(find("jlinkOfferNotNow"));
            tryVerify(() => find("jlinkOfferBanner") === null);
        }
    }

    Component {
        id: errorPanelComponent

        ErrorPanel {
            width: 700
        }
    }

    // D13: [Turn on J-Link] next to "Help me fix this" while off, for a J-Link-only wizard.
    function test_errorPanelTurnOn() {
        const panel = createTemporaryObject(errorPanelComponent, window.contentItem,
                                            { error: testSupport.defaultError("probe.not_found") });
        compare(panel.error.wizard, "connect-device");
        verify(!findChild(panel, "errorTurnOnJLink").visible);
        turnOff();
        tryVerify(() => findChild(panel, "errorTurnOnJLink").visible);
        compare(findChild(panel, "errorTurnOnJLink").text, "Turn on J-Link");
        const ble = createTemporaryObject(errorPanelComponent, window.contentItem,
                                          { error: testSupport.defaultError("ble.adapter_off") });
        verify(!findChild(ble, "errorTurnOnJLink").visible);
        click(findChild(panel, "errorTurnOnJLink"));
        tryVerify(() => AppViewModel.jlinkUse.enabled);
        tryVerify(() => !findChild(panel, "errorTurnOnJLink").visible);
    }

    Component {
        id: choosePageComponent

        ChooseDevicePage {
            width: 900
            height: 600
            active: true
        }
    }

    // D16 (R2): no Bluetooth and no NFC in the application, J-Link off: the empty state with
    // [Turn on J-Link]; the probe scanner does not run.
    function test_noRadiosEmptyState() {
        turnOff();
        const tab = testSupport.radiolessTab();
        verify(!tab.jlinkAvailable);
        const page = createTemporaryObject(choosePageComponent, window.contentItem, { tab: tab, picker: tab.picker });
        verify(page !== null);
        const empty = findChild(page, "noTransportState");
        verify(empty.visible);
        compare(findChild(empty, "emptyHeadline").text, "No Bluetooth adapter found");
        verify(!findChild(page, "jlinkView").visible);
        verify(!findChild(page, "transportSwitch").visible);
        verify(!tab.picker.active);
        click(findChild(empty, "emptyAction"));
        tryVerify(() => AppViewModel.jlinkUse.enabled);
        tryVerify(() => tab.jlinkAvailable);
        verify(!empty.visible);
        verify(findChild(page, "jlinkView").visible);
        page.active = false;
    }

    // ADR-0506 (D1, D2): Welcome asks only when J-Link Software is not found; the answer is stored
    // when Welcome is left ([Next], Esc).
    function test_welcomeAsksOnlyWithoutSoftware() {
        verify(testSupport.resetJLinkUse());
        testSupport.setJLinkSoftwarePresent(false);
        testSupport.runStartupCheck();
        tryVerify(() => testSupport.startupDecision() === 1); // Welcome
        tryVerify(() => setupView() !== null);
        const block = findChild(setupView(), "setupJLinkChoice");
        tryVerify(() => block.visible);
        const yes = findChild(block, "jlinkChoice_yes");
        const no = findChild(block, "jlinkChoice_no");
        verify(yes.checked); // D4
        setupView().ensureVisible(no);
        waitForRendering(window.contentItem);
        click(no);
        tryVerify(() => no.checked);
        verify(!AppViewModel.jlinkUse.asked); // only selected
        AppViewModel.globalWizard.primary(); // [Next]: Done (D5)
        compare(testSupport.setting("ui/useJLink"), "off");
        compare(AppViewModel.globalWizard.step.heading, "Setup finished");
        closeSetup();

        // A fresh install with J-Link Software found: no question; Esc on Welcome stores "on".
        verify(testSupport.resetJLinkUse());
        verify(testSupport.resetUiMode());
        testSupport.setJLinkSoftwarePresent(true);
        testSupport.runStartupCheck();
        tryVerify(() => setupView() !== null);
        verify(!findChild(setupView(), "setupJLinkChoice").visible);
        tryVerify(() => findChild(setupView(), "wizardHeading").activeFocus);
        keyClick(Qt.Key_Escape);
        tryVerify(() => !AppViewModel.globalWizard.open);
        compare(testSupport.setting("ui/useJLink"), "on");
    }

    // The Welcome step with both blocks (mode cards and the J-Link question) fits at 960 x 600:
    // the footer inside the window, the [No] answer visible above it once scrolled to.
    function test_welcomeLayout_data() {
        return [{ tag: "en" }, { tag: "de" }, { tag: "pl" }, { tag: "cs" }, { tag: "sk" }];
    }

    function test_welcomeLayout(data) {
        AppViewModel.setLanguage(data.tag);
        window.width = 960;
        window.height = 600;
        verify(testSupport.resetUiMode());
        verify(AppViewModel.launcher.start("first-run-setup", -1));
        tryVerify(() => setupView() !== null);
        const view = setupView();
        tryVerify(() => findChild(view, "setupModeCards").visible && findChild(view, "setupJLinkChoice").visible);
        waitForRendering(window.contentItem);
        for (const name of ["wizardPrimary", "wizardCancel"]) {
            const button = findChild(view, name);
            const r = button.mapToItem(window.contentItem, 0, 0);
            verify(r.y + button.height <= window.height + 0.5 && r.x + button.width <= window.width + 0.5, name);
        }
        const footer = findChild(view, "wizardPrimary").mapToItem(window.contentItem, 0, 0);
        for (const name of ["jlinkChoice_yes", "jlinkChoice_no"]) {
            const choice = findChild(view, name);
            view.ensureVisible(choice); // animated (ADR-0384)
            const c = () => choice.mapToItem(window.contentItem, 0, 0);
            verify(c().x >= 0 && c().x + choice.width <= window.width + 0.5, `${name} is inside the window`);
            tryVerify(() => c().y >= 0 && c().y + choice.height <= footer.y + 0.5, 2000, `${name} is visible above the footer`);
        }
        closeSetup();
        verify(AppViewModel.uiMode.chosen);
    }
}
