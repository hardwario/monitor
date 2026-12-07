// Plan 0042 steps 1-4: STICKER over NFC in the shell against the simulated PC/SC service of
// tst_gui.cpp (one ACR1552 reader; STICKERs placed through testSupport.nfcPlaceSticker): the
// "Connect via ... | NFC" switch and the reader list, placing a STICKER opens its tab (rail with
// Info and Commands only, the Info page), the Commands page's ConfirmDialog (Cancel sends nothing,
// the confirmed reboot shows its result), the tag leaving ("Not on the reader"), the unknown-device
// view and Settings → STICKER (key file, no "Advanced tools" toggle). Plan 0042 step 5: the
// Configuration page (validation, changed highlight, the unsaved-changes question on a page
// switch), the alarm wizard in the tab's wizard view (add, edit, a rail switch keeps the step, a
// second wizard is refused, delete via ConfirmDialog) and the footers at 960 x 600 (English; Czech
// comes with the translations, step 6). Amendment 2026-12-01 (ADR-0459): the device bar's [Read
// again] / [Choose another device] and the page shortcuts; plan 0058 C4: the Info page's link to
// the update over J-Link. Amendment point 8: quitting with unsaved configuration changes asks
// (Main.qml quitDiscardDialog: Stay keeps the app and the form, Discard quits).
import QtQuick
import QtTest
import HardwarioMonitor

TestCase {
    id: testCase

    property var window: null

    SignalSpy {
        id: quitSpy

        target: AppViewModel
        signalName: "quitRequested"
    }

    // A click that is never merged with the previous one into a double click.
    function click(item) {
        mouseClick(item, item.width / 2, item.height / 2, Qt.LeftButton, Qt.NoModifier,
                   Qt.styleHints.mouseDoubleClickInterval + 50);
    }

    function findAll(parent, name) {
        let result = [];
        if (!parent)
            return result;
        const children = parent.children ? parent.children : [];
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

    function visibleAll(name) {
        return findAll(window.contentItem, name).filter(effectivelyVisible);
    }

    function visibleOne(name) {
        return visibleAll(name)[0];
    }

    function tab() {
        return AppViewModel.currentTabViewModel;
    }

    function showNfc() {
        const button = visibleOne("transportNfc");
        verify(button !== undefined, "the Connect via switch offers NFC");
        click(button);
        tryCompare(tab(), "transport", "nfc");
        tryVerify(() => visibleAll("nfcReaderRow").length === 1, 10000, "the reader is listed");
    }

    // Places the STICKER and waits until its tab shows the Info page.
    function openSticker(serial) {
        showNfc();
        testSupport.nfcPlaceSticker(serial);
        tryVerify(() => tab().state === DeviceTabViewModel.Connected, 20000, "the STICKER tab is open");
    }

    function railTitles() {
        return visibleAll("railItem").map(item => item.text);
    }

    function init() {
        AppViewModel.setLanguage("en");
        testSupport.nfcPlaceSticker(0);
        testSupport.resetTabs();
        tab().transport = "jlink"; // the remembered last transport of an earlier test
        testSupport.useStickerKeys(false);
        window.width = 1280;
        window.height = 800;
        waitForRendering(window.contentItem);
    }

    function initTestCase() {
        const component = Qt.createComponent("HardwarioMonitor", "Main");
        verify(component.status === Component.Ready, component.errorString());
        window = component.createObject(testCase);
        verify(window !== null);
    }

    function cleanupTestCase() {
        testSupport.nfcPlaceSticker(0);
        testSupport.resetTabs();
        tab().transport = "jlink";
        window.destroy();
        wait(50);
    }

    function test_readerList() {
        showNfc();
        compare(visibleAll("jlinkView").length, 0);
        compare(visibleAll("nfcReaderState")[0].text, "No tag");
        tryCompare(visibleOne("nfcStatus"), "text", "Place the STICKER on the reader.");
        // A new tab opens in the last transport (ADR-0081, plan 0042).
        AppViewModel.newTab();
        tryCompare(tab(), "transport", "nfc");
    }

    function test_placingAStickerOpensItsTab() {
        testSupport.useStickerKeys(true);
        openSticker(2162190413);
        tryCompare(tab(), "title", "STICKER · Front door");
        const titles = railTitles();
        verify(titles.indexOf("Info") >= 0, titles);
        verify(titles.indexOf("Commands") >= 0, titles);
        compare(titles.indexOf("Console"), -1, "no console pages in a STICKER tab");
        compare(titles.indexOf("Flash"), -1);
        verify(visibleOne("stickerInfoPage") !== undefined);
        tryVerify(() => visibleAll("infoReadAgain").length === 1 && visibleOne("infoReadAgain").enabled, 20000);
        verify(visibleOne("infoHeaderRows") !== undefined);

        // The tag leaves: the data stays, read-only.
        testSupport.nfcPlaceSticker(0);
        tryVerify(() => visibleAll("stickerAbsent").length === 1, 10000);
        compare(visibleOne("stickerAbsent").text, "Not on the reader — place it back to continue");
        verify(!visibleOne("infoReadAgain").enabled);
        testSupport.nfcPlaceSticker(2162190413);
        tryVerify(() => visibleAll("stickerAbsent").length === 0, 20000);
    }

    function test_commandConfirmation() {
        testSupport.useStickerKeys(true);
        openSticker(2162190413);
        AppViewModel.showPage("sticker-commands");
        tryVerify(() => visibleOne("stickerCommandsPage") !== undefined);
        const reboot = visibleOne("command_reboot");
        tryVerify(() => reboot.enabled, 20000, "the commands can run");
        click(reboot);
        const dialog = visibleOne("stickerCommandsPage").confirmDialog;
        verify(dialog !== null);
        tryVerify(() => dialog.opened);
        compare(dialog.consequence, "The STICKER restarts.");
        dialog.reject();
        tryVerify(() => !dialog.visible);
        compare(visibleAll("commandProgress").length, 0, "Cancel sends nothing");

        click(reboot);
        tryVerify(() => dialog.opened);
        dialog.accept();
        tryVerify(() => visibleAll("commandResult_reboot").length === 1, 30000);
        compare(visibleOne("commandResult_reboot").text, "The STICKER restarted and answers again.");
        compare(visibleAll("commandProgress").length, 0);
    }

    // ADR-0459 (amendment 2026-12-01 point 5): the device bar's [Read again] and [Choose another
    // device].
    function test_deviceBarActions() {
        testSupport.useStickerKeys(true);
        openSticker(2162190413);
        tryVerify(() => visibleAll("stickerReadAgain").length === 1 && visibleOne("stickerReadAgain").enabled, 20000);
        verify(visibleOne("stickerChooseAnother").enabled);
        compare(visibleAll("connectionAction").length, 0, "no Connect / Disconnect");
        click(visibleOne("stickerReadAgain"));
        tryCompare(tab(), "state", DeviceTabViewModel.Connected, 20000);
        click(visibleOne("stickerChooseAnother"));
        tryCompare(tab(), "state", DeviceTabViewModel.ChoosingDevice);
        compare(tab().transport, "nfc");
    }

    // ADR-0459 (point 6): Ctrl+1-9 select the Nth page the STICKER tab shows; the rail hints follow.
    function test_pageShortcuts() {
        testSupport.useStickerKeys(true);
        openSticker(2162190413);
        keyClick(Qt.Key_2, Qt.ControlModifier);
        tryCompare(tab(), "currentPage", "sticker-commands");
        keyClick(Qt.Key_1, Qt.ControlModifier);
        tryCompare(tab(), "currentPage", "sticker-info");
        const info = visibleAll("railItem").filter(item => item.text === "Info")[0];
        compare(info.shortcutId, "page.1");
        const commands = visibleAll("railItem").filter(item => item.text === "Commands")[0];
        compare(commands.shortcutId, "page.2");
    }

    // Plan 0058 C4: the Info page's [Update firmware over J-Link…] opens a new tab on Connect via
    // J-Link with STICKER preselected; this tab stays.
    function test_updateOverJLinkLink() {
        testSupport.useStickerKeys(true);
        openSticker(2162190413);
        const stickerTab = tab();
        tryVerify(() => visibleAll("infoUpdateOverJLink").length === 1);
        click(visibleOne("infoUpdateOverJLink"));
        tryCompare(AppViewModel.tabs, "count", 2);
        verify(tab() !== stickerTab);
        compare(tab().transport, "jlink");
        compare(tab().picker.profileId, "sticker");
        compare(stickerTab.transport, "nfc");
    }

    // Plan 0068 D2: the Info page links to the STICKER's row in Saved STICKERs (the read was
    // recorded in the test database).
    function test_infoShowsTheSavedRow() {
        testSupport.useStickerKeys(true);
        openSticker(2162190413);
        tryVerify(() => visibleAll("infoShowSaved").length === 1 && visibleOne("infoShowSaved").enabled, 10000);
        click(visibleOne("infoShowSaved"));
        tryCompare(AppViewModel, "globalPage", "sticker-saved");
        const saved = AppViewModel.globalPageViewModel("sticker-saved");
        compare(saved.search, "2162190413");
        compare(saved.current, "2162190413");
        tryVerify(() => visibleOne("savedRow_2162190413") !== undefined, 10000);
        saved.search = "";
        saved.setCurrent("");
        AppViewModel.closeGlobal("sticker-saved");
        tryCompare(AppViewModel, "globalPage", "");
    }

    function test_unknownSticker() {
        openSticker(2162190413);
        tryVerify(() => visibleAll("unknownSticker").length === 1, 10000);
        compare(visibleOne("unknownStickerTitle").text, "No key of STICKER 2162190413 is saved");
        verify(visibleOne("unknownReadAgain") !== undefined);
        compare(visibleAll("stickerInfoPage").length, 0, "the view replaces the pages");
        // Plan 0068 D2: "Add its key…" opens the Add form of Saved STICKERs with the serial.
        click(visibleOne("unknownAddKey"));
        tryCompare(AppViewModel, "globalPage", "sticker-saved");
        tryVerify(() => visibleOne("savedAddView") !== undefined, 5000);
        compare(visibleOne("savedAddSerial").text, "2162190413");
        AppViewModel.globalPageViewModel("sticker-saved").showList();
        AppViewModel.closeGlobal("sticker-saved");
        tryCompare(AppViewModel, "globalPage", "");
        tryVerify(() => visibleAll("unknownSticker").length === 1, 10000);
        // Keys added meanwhile (an import; here the test key file) make it known.
        testSupport.useStickerKeys(true);
        tryVerify(() => visibleAll("unknownSticker").length === 0, 20000);
        tryVerify(() => visibleOne("stickerInfoPage") !== undefined, 5000,
                  "the pages again (current page: " + tab().currentPage + ")");
    }

    function test_settingsSection() {
        AppViewModel.openSettings("sticker");
        tryVerify(() => visibleOne("stickerSection") !== undefined, 5000);
        // Plan 0068: the saved STICKERs and where their keys are protected; no key file row.
        tryVerify(() => visibleOne("stickerDatabaseStatus").text.indexOf("Saved STICKERs: ") === 0, 5000);
        verify(visibleOne("stickerKeyProtection").text.indexOf("less protected") >= 0);
        compare(findAll(visibleOne("stickerSection"), "stickerKeysPath").length, 0);
        // Amendment 2026-12-01 (ADR-0455): no "Advanced tools" toggle.
        const section = visibleOne("stickerSection");
        const switches = findAll(section, "stickerAdvancedTools");
        compare(switches.length, 0);
        AppViewModel.closeSettings();
    }

    // ---- plan 0042 step 5 ------------------------------------------------------------------------

    function rect(item) {
        const point = item.mapToItem(window.contentItem, 0, 0);
        return { x: point.x, y: point.y, w: item.width, h: item.height, name: item.objectName };
    }

    function checkInside(item) {
        const r = rect(item);
        verify(r.x >= -0.5 && r.x + r.w <= window.width + 0.5, `${r.name} is clipped: x=${r.x} w=${r.w}`);
        verify(r.y >= -0.5 && r.y + r.h <= window.height + 0.5, `${r.name} is clipped: y=${r.y} h=${r.h}`);
        verify(item.width >= item.implicitWidth - 0.5, `${r.name} is narrower than its text`);
    }

    // A button of the page that may be scrolled out of view.
    function press(name) {
        const button = visibleOne(name);
        verify(button !== undefined, name);
        verify(button.enabled, name + " is enabled");
        button.clicked();
    }

    function typeInto(name, text) {
        const field = visibleOne(name);
        verify(field !== undefined, name);
        field.forceActiveFocus(); // the field may be scrolled out of the page's view
        field.selectAll();
        keyClick(Qt.Key_Delete);
        for (let i = 0; i < text.length; ++i)
            keyClick(text[i]);
        return field;
    }

    function config() {
        return tab().pageViewModel("sticker-config");
    }

    // The STICKER's tab on the Configuration page with the configuration read.
    function openConfig() {
        testSupport.useStickerKeys(true);
        openSticker(2162190413);
        tryVerify(() => config() !== undefined && config().hasForm && config().canRead, 20000);
        AppViewModel.showPage("sticker-config");
        tryVerify(() => visibleOne("stickerConfigPage") !== undefined, 5000);
        tryVerify(() => visibleAll("configRow_application.interval_report").length === 1, 5000);
    }

    function test_configValidationAndUnsavedGuard() {
        openConfig();
        const titles = railTitles();
        verify(titles.indexOf("Configuration") >= 0, titles);
        // Choices and switches show the read values (the fake: radio mode LoRaWAN, ADR on).
        tryCompare(visibleOne("configChoice_lorawan.radio_mode"), "currentText", "LoRaWAN");
        compare(visibleOne("configChoice_lorawan.lrw_region").currentText, "EU868");
        verify(visibleOne("configSwitch_lorawan.lrw_adr").checked);
        verify(!visibleOne("configSave").enabled, "nothing to save");
        compare(visibleOne("configChanges").text, "No changes");

        typeInto("configField_application.interval_report", "30");
        tryCompare(visibleOne("configError_application.interval_report"), "text",
                   "Enter a whole number from 60 to 86400.");
        verify(!visibleOne("configSave").enabled, "an invalid field blocks Save");
        typeInto("configField_application.interval_report", "1800");
        tryVerify(() => visibleAll("configError_application.interval_report").length === 0);
        tryVerify(() => visibleOne("configSave").enabled);
        compare(visibleOne("configRead_application.interval_report").text, "On the device: 900 s");
        compare(visibleOne("configChanges").text, "Changed settings: 1");
        compare(visibleOne("configChoice_lorawan.radio_mode").currentText, "LoRaWAN");
        verify(visibleOne("configSwitch_lorawan.lrw_adr").checked);
        compare(visibleOne("configFrames").text, "NFC messages to write: 1");

        // A page switch asks: Stay keeps the page and the change.
        AppViewModel.showPage("sticker-info");
        const dialog = visibleOne("stickerConfigPage").discardDialog;
        tryVerify(() => dialog.opened);
        dialog.reject();
        tryVerify(() => !dialog.visible);
        compare(tab().currentPage, "sticker-config");
        verify(config().hasChanges);
        // Revert asks: Discard reverts.
        press("configRevert");
        tryVerify(() => dialog.opened);
        dialog.accept();
        tryVerify(() => !dialog.visible);
        tryVerify(() => !config().hasChanges);
        compare(visibleOne("configField_application.interval_report").text, "900");
        compare(visibleOne("configChoice_lorawan.radio_mode").currentText, "LoRaWAN");
        verify(visibleOne("configSwitch_lorawan.lrw_adr").checked);

        // A choice changed and reverted.
        const region = visibleOne("configChoice_lorawan.lrw_region");
        region.forceActiveFocus(); // as the user: the keyboard (the binding of currentIndex stays)
        keyClick(Qt.Key_Down);
        tryVerify(() => config().hasChanges);
        compare(region.currentText, "US915");
        press("configRevert");
        tryVerify(() => dialog.opened);
        dialog.accept();
        tryVerify(() => !config().hasChanges);
        compare(visibleOne("configChoice_lorawan.lrw_region").currentText, "EU868");

        // Closing the tab asks (Main.qml); Stay keeps it, Discard closes it.
        typeInto("configField_application.interval_report", "1800");
        tryVerify(() => config().hasChanges);
        const stickerTab = tab();
        AppViewModel.closeTab(AppViewModel.currentTab);
        const closeDialog = findChild(window, "discardCloseDialog");
        verify(closeDialog !== null);
        tryVerify(() => closeDialog.opened);
        closeDialog.reject();
        tryVerify(() => !closeDialog.visible);
        compare(tab(), stickerTab, "Stay keeps the tab");
        AppViewModel.closeTab(AppViewModel.currentTab);
        tryVerify(() => closeDialog.opened);
        closeDialog.accept();
        tryVerify(() => tab() !== stickerTab, 5000, "Discard closes the tab");
    }

    // Plan 0042 amendment 2026-12-01 point 8: quit asks only with unsaved changes.
    function test_quitWithUnsavedChanges() {
        openConfig();
        const dialog = findChild(window, "quitDiscardDialog");
        verify(dialog !== null);
        // No changes: quitting does not ask.
        verify(AppViewModel.canQuit());
        wait(50);
        verify(!dialog.visible);

        typeInto("configField_application.interval_report", "1800");
        tryVerify(() => config().hasChanges);
        compare(AppViewModel.canQuit(), false);
        tryVerify(() => dialog.opened);
        compare(dialog.title, "Quit HARDWARIO Monitor?");
        compare(dialog.body, "The configuration has changes that are not saved to the STICKER. Discard them?");
        compare(findChild(dialog.footer, "dialogAccept").text, "Discard");
        compare(findChild(dialog.footer, "dialogReject").text, "Stay");
        // Stay keeps the app and the form.
        click(findChild(dialog.footer, "dialogReject"));
        tryVerify(() => !dialog.visible);
        verify(config().hasChanges);
        compare(visibleOne("configField_application.interval_report").text, "1800");
        compare(tab().currentPage, "sticker-config");

        // Discard discards and quits (Qt.quit() of Main.qml is switched off: it would end the run).
        const connection = findChild(window, "quitRequestedConnection");
        verify(connection !== null);
        quitSpy.clear();
        connection.enabled = false;
        try {
            compare(AppViewModel.canQuit(), false);
            tryVerify(() => dialog.opened);
            click(findChild(dialog.footer, "dialogAccept"));
            tryVerify(() => !dialog.visible);
            compare(quitSpy.count, 1);
            verify(!config().hasChanges);
        } finally {
            connection.enabled = true;
        }
    }

    function test_alarmWizard() {
        openConfig();
        tryVerify(() => visibleOne("alarmAdd").enabled, 5000);
        press("alarmAdd");
        tryVerify(() => visibleOne("wizardView") !== undefined, 5000);
        compare(tab().wizard.wizardId, "sticker-alarm");
        verify(visibleOne("alarmSensorStep") !== undefined);
        click(visibleOne("wizardPrimary"));
        tryVerify(() => visibleOne("alarmValueStep") !== undefined);
        compare(visibleOne("alarmValue").currentText, "Temperature (SHT4x)");

        // The rail: Configuration and back keeps the step; a second wizard is refused.
        AppViewModel.showPage("sticker-config");
        tryVerify(() => visibleOne("stickerConfigPage") !== undefined);
        compare(visibleAll("configDiscardDialog").filter(d => d.opened).length, 0, "no question");
        press("alarmAdd");
        tryVerify(() => visibleOne("wizardView") !== undefined, 5000, "the running wizard is shown");
        verify(visibleOne("alarmValueStep") !== undefined, "the step is kept");

        click(visibleOne("wizardPrimary"));
        tryVerify(() => visibleOne("alarmConditionStep") !== undefined);
        typeInto("alarmLow", "10");
        typeInto("alarmHigh", "30");
        compare(visibleOne("wizardPrimary").text, "Add alarm");
        click(visibleOne("wizardPrimary"));
        tryVerify(() => visibleOne("stickerConfigPage") !== undefined, 5000);
        tryVerify(() => visibleAll("alarmRow_1").length === 1);
        verify(config().hasChanges, "the alarm is in the form");

        // Edit.
        press("alarmEdit_1");
        tryVerify(() => visibleOne("wizardView") !== undefined, 5000);
        compare(tab().wizard.title, "Edit alarm 2");
        click(visibleOne("wizardPrimary"));
        tryVerify(() => visibleOne("alarmValueStep") !== undefined);
        click(visibleOne("wizardPrimary"));
        tryVerify(() => visibleOne("alarmConditionStep") !== undefined);
        compare(visibleOne("alarmHigh").text, "30");
        typeInto("alarmHigh", "35");
        compare(visibleOne("wizardPrimary").text, "Apply changes");
        click(visibleOne("wizardPrimary"));
        tryVerify(() => visibleOne("stickerConfigPage") !== undefined, 5000);
        tryVerify(() => visibleOne("alarmCondition_1") !== undefined);
        compare(visibleOne("alarmCondition_1").text, "Built-in sensors · Temperature (SHT4x) · 10–35 °C");
        // Edit and Cancel changes nothing.
        press("alarmEdit_1");
        tryVerify(() => visibleOne("wizardView") !== undefined, 5000);
        click(visibleOne("wizardCancel"));
        tryVerify(() => visibleOne("stickerConfigPage") !== undefined, 5000);
        compare(visibleOne("alarmCondition_1").text, "Built-in sensors · Temperature (SHT4x) · 10–35 °C");

        // Delete asks with ConfirmDialog.
        press("alarmDelete_1");
        const dialog = visibleOne("stickerConfigPage").deleteDialog;
        tryVerify(() => dialog.opened);
        compare(dialog.title, "Delete Alarm 2?");
        dialog.reject();
        tryVerify(() => !dialog.visible);
        verify(visibleAll("alarmRow_1").length === 1);
        press("alarmDelete_1");
        tryVerify(() => dialog.opened);
        dialog.accept();
        tryVerify(() => visibleAll("alarmRow_1").length === 0);
        verify(!config().hasChanges, "an alarm added in the form only is gone again");
    }

    function test_footersFitAt960x600_data() {
        // Plan 0042: the Save / Revert row and the alarm wizard footer fit at 960 × 600 in Czech too.
        return [{ tag: "en", language: "en" }, { tag: "cs", language: "cs" }];
    }

    function test_footersFitAt960x600(data) {
        AppViewModel.setLanguage(data.language);
        openConfig();
        window.width = 960;
        window.height = 600;
        waitForRendering(window.contentItem);
        typeInto("configField_application.interval_report", "1800");
        tryVerify(() => visibleOne("configSave").enabled);
        waitForRendering(window.contentItem);
        checkInside(visibleOne("configSave"));
        checkInside(visibleOne("configRevert"));
        verify(rect(visibleOne("configRevert")).x + visibleOne("configRevert").width
               <= rect(visibleOne("configSave")).x + 0.5, "the buttons overlap");
        config().confirmDiscard("revert");

        press("alarmAdd");
        tryVerify(() => visibleOne("wizardView") !== undefined, 5000);
        for (let step = 0; step < 3; ++step) {
            waitForRendering(window.contentItem);
            for (const name of ["wizardPrimary", "wizardCancel", "wizardBack"]) {
                const button = visibleOne(name);
                if (button !== undefined)
                    checkInside(button);
            }
            const footer = visibleOne("wizardFooter");
            verify(footer.implicitWidth <= footer.width + 1, "footer " + footer.implicitWidth + " > " + footer.width);
            if (step < 2)
                click(visibleOne("wizardPrimary"));
        }
        click(visibleOne("wizardCancel"));
        tryVerify(() => !tab().wizard.open);
    }
}
