// Plan 0043 steps 1-5: the STICKER tools in the shell against the simulated PC/SC service of
// tst_gui.cpp (one ACR1552 reader; STICKERs placed through testSupport.nfcPlaceSticker): the
// Tools page (the list, a tool as a sub-page with Back, the debug tools only in Expert mode), a tab
// switch during a history download and during a batch scan keeps the operation and the tool shown,
// the global page "STICKER templates" (a row like Settings, inline rename and hex validation, the
// editor), "Apply template" as a wizard view of the tab, the Configuration bar's Export / Import,
// and that no tool screen is a popup or dialog (only ConfirmDialog and native file dialogs).
// English only (translations come with plan 0043 step 10).
import QtQuick
import QtQuick.Controls
import QtTest
import HardwarioMonitor

TestCase {
    id: testCase

    property var window: null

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

    // ADR-0387: a popup or dialog shows in the overlay layer; only the toasts live there for good.
    function openPopups() {
        const overlay = window.contentItem.Overlay.overlay;
        const children = overlay ? overlay.children : [];
        let open = [];
        for (let i = 0; i < children.length; ++i) {
            if (children[i].visible && children[i].objectName !== "toasts")
                open.push(children[i]);
        }
        return open;
    }

    function templatesFolder() {
        return testSupport.stickerKeysFile().toString().replace("/sticker-keys.csv", "/templates");
    }

    function templates() {
        return AppViewModel.globalPageViewModel("sticker-templates");
    }

    function openSticker(serial) {
        verify(AppViewModel.stickerKeys.setFile(testSupport.stickerKeysFile()));
        const button = visibleOne("transportNfc");
        verify(button !== undefined, "the Connect via switch offers NFC");
        click(button);
        tryCompare(tab(), "transport", "nfc");
        tryVerify(() => visibleAll("nfcReaderRow").length === 1, 10000, "the reader is listed");
        testSupport.nfcPlaceSticker(serial);
        tryVerify(() => tab().state === DeviceTabViewModel.Connected && tab().sticker.canRun, 20000,
                  "the STICKER tab is ready");
    }

    function showTools() {
        AppViewModel.showPage("sticker-tools");
        tryVerify(() => visibleOne("stickerToolsPage") !== undefined);
        return tab().pageViewModel("sticker-tools");
    }

    function init() {
        AppViewModel.setLanguage("en");
        AppViewModel.uiMode.chooseMode(UiMode.Basic);
        testSupport.nfcPlaceSticker(0);
        testSupport.resetTabs();
        AppViewModel.closeGlobal("sticker-templates");
        tab().transport = "jlink";
        AppViewModel.stickerKeys.clear();
        templates().setDirectory(templatesFolder());
        // Merge 2026-12-02: every test starts without the "Office" template another test saved.
        templates().closeEditor(true);
        if (templates().nameError("Office") !== "")
            templates().remove("Office");
        templates().dismissError();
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
        AppViewModel.closeGlobal("sticker-templates");
        tab().transport = "jlink";
        window.destroy();
        wait(50);
    }

    // Merge 2026-12-02 (ADR-0459): Ctrl+4 shows the Tools page of a STICKER tab and its rail item
    // shows the hint; the global "STICKER templates" page has no number.
    function test_pageShortcutReachesTheToolsPage() {
        openSticker(2162190413);
        keyClick(Qt.Key_4, Qt.ControlModifier);
        tryCompare(tab(), "currentPage", "sticker-tools");
        const toolsItem = visibleAll("railItem").filter(item => item.text === "Tools")[0];
        verify(toolsItem !== undefined);
        compare(toolsItem.shortcutId, "page.4");
        const templatesItem = visibleAll("railItem").filter(item => item.text === "STICKER templates")[0];
        verify(templatesItem !== undefined);
        compare(templatesItem.shortcutId, "");
    }

    function test_toolsPageAndDebugToolsInExpertMode() {
        openSticker(2162190413);
        showTools();
        verify(visibleOne("toolsList") !== undefined);
        verify(visibleOne("tool_batch") !== undefined);
        verify(visibleOne("tool_history") !== undefined);
        verify(visibleOne("tool_apply-template") !== undefined);
        compare(visibleAll("tool_debug").length, 0, "no debug tools in Basic mode");
        AppViewModel.uiMode.chooseMode(UiMode.Advanced);
        compare(visibleAll("tool_debug").length, 0, "no debug tools in Advanced mode");
        AppViewModel.uiMode.chooseMode(UiMode.Expert);
        tryVerify(() => visibleOne("tool_debug") !== undefined, 5000, "debug tools in Expert mode");

        // A tool is a sub-page with Back, in the page area (no popup).
        click(visibleOne("tool_history"));
        tryVerify(() => visibleOne("historyTool") !== undefined);
        compare(visibleOne("toolTitle").text, "History");
        compare(openPopups().length, 0);
        click(visibleOne("toolBack"));
        tryVerify(() => visibleOne("toolsList") !== undefined);
        click(visibleOne("tool_batch"));
        tryVerify(() => visibleOne("batchTool") !== undefined);
        compare(openPopups().length, 0);
        click(visibleOne("toolBack"));
        click(visibleOne("tool_debug"));
        tryVerify(() => visibleOne("debugTools") !== undefined);
        verify(visibleOne("debugConsoleOpen") !== undefined, "the raw NFC console");
        verify(visibleOne("debugRearmClaim") !== undefined);
        compare(openPopups().length, 0);
        AppViewModel.uiMode.chooseMode(UiMode.Basic);
        tryVerify(() => visibleOne("toolsList") !== undefined, 5000, "back to the list");
    }

    function test_historyContinuesOverATabSwitch() {
        openSticker(2162190413);
        const tools = showTools();
        click(visibleOne("tool_history"));
        tryVerify(() => visibleOne("historyRead") !== undefined && visibleOne("historyRead").enabled, 10000);
        click(visibleOne("historyRead"));
        verify(tools.history.running);
        verify(visibleOne("historyProgress") !== undefined);
        AppViewModel.newTab(); // another tab: the download goes on
        compare(AppViewModel.currentTab, 1);
        tryVerify(() => !tools.history.running, 20000);
        verify(tools.history.complete);
        AppViewModel.currentTab = 0;
        tryVerify(() => visibleOne("historyTool") !== undefined, 5000, "the tool is still shown");
        verify(visibleOne("historySummary") !== undefined);
        verify(visibleOne("historyTable") !== undefined);
        verify(visibleOne("historyExport").enabled);
    }

    function test_batchContinuesOverATabSwitch() {
        openSticker(2162190413);
        const tools = showTools();
        click(visibleOne("tool_batch"));
        tryVerify(() => visibleOne("batchStart") !== undefined && visibleOne("batchStart").enabled, 10000);
        click(visibleOne("batchStart"));
        verify(tools.batch.scanning);
        tryVerify(() => tools.batch.readCount === 1, 20000);
        AppViewModel.newTab();
        verify(tools.batch.scanning, "the scan goes on in the other tab");
        AppViewModel.currentTab = 0;
        tryVerify(() => visibleOne("batchTool") !== undefined, 5000);
        verify(visibleOne("batchRow_2162190413") !== undefined);
        verify(visibleOne("batchExport").enabled);
        click(visibleOne("batchStop"));
        verify(!tools.batch.scanning);
        tryVerify(() => tab().sticker.canRun, 20000, "the tab has its STICKER again");
    }

    // Plan 0068 A3: the Change mode - the blank form (no popup), Start only with a valid
    // selection, a written row and the counters; it fits the 960 x 600 window.
    function test_batchChangeModeFormAndRun() {
        openSticker(2162190413);
        const tools = showTools();
        click(visibleOne("tool_batch"));
        tryVerify(() => visibleOne("batchModeChange") !== undefined);
        click(visibleOne("batchModeChange"));
        tryVerify(() => visibleOne("batchFormStep") !== undefined);
        compare(openPopups().length, 0);
        verify(visibleOne("batchLorawan") !== undefined);
        compare(visibleAll("configSelected_sensors.sensor1_rom").length, 0, "no 1-Wire slot rows");
        verify(!visibleOne("batchChangeStart").enabled, "nothing selected yet");
        const field = visibleOne("configField_application.interval_report");
        verify(field !== undefined);
        tools.batch.form.measurement.setValue(tools.batch.form.measurement.rowOf("interval_report"), "600");
        tryVerify(() => visibleOne("configSelected_application.interval_report").checked);
        compare(visibleOne("batchSelection").text, "Settings to change on every STICKER: 1");
        verify(visibleOne("batchChangeStart").enabled);

        window.width = 960;
        window.height = 600;
        waitForRendering(window.contentItem);
        const start = visibleOne("batchChangeStart");
        const bottom = start.mapToItem(window.contentItem, 0, start.height).y;
        verify(bottom <= window.height, "Start is inside the 960 x 600 window");
        const right = start.mapToItem(window.contentItem, start.width, 0).x;
        verify(right <= window.width, "Start is inside the 960 x 600 window");

        click(start);
        verify(tools.batch.scanning);
        tryVerify(() => tools.batch.changedCount === 1, 20000);
        tryVerify(() => visibleOne("batchRow_2162190413") !== undefined);
        compare(visibleOne("batchRowStatus_2162190413").text, "Settings changed: 1. The STICKER restarts.");
        verify(visibleOne("batchSignal") !== undefined, "a visual signal per result");
        compare(visibleOne("batchCounters").text, "Changed 1 · Already set 0 · Failed 0");
        verify(visibleOne("batchExportReport").enabled);
        compare(openPopups().length, 0);
        click(visibleOne("batchStop"));
        verify(!tools.batch.scanning);
        click(visibleOne("batchEditSelection"));
        tryVerify(() => visibleOne("batchFormStep") !== undefined);
        tools.batch.mode = "read";
    }

    function test_templatesPageInlineFieldsAndEditor() {
        AppViewModel.openGlobalPage("sticker-templates");
        compare(AppViewModel.globalPage, "sticker-templates");
        tryVerify(() => visibleOne("stickerTemplatesPage") !== undefined);
        verify(visibleOne("globalTab_sticker-templates") !== undefined, "a row like Settings");
        compare(visibleAll("navRail").length, 0);
        const vm = templates();

        // The hex field is validated as typed.
        const name = visibleOne("templateNewName");
        const hex = visibleOne("templateHex");
        name.text = "Office";
        hex.text = "xyz";
        tryVerify(() => visibleOne("templateHexError") !== undefined);
        verify(!visibleOne("templateFromHex").enabled);
        hex.text = "";

        // Empty: the editor replaces the list (no dialog).
        click(visibleOne("templateEmpty"));
        tryVerify(() => visibleOne("templateEditor") !== undefined);
        compare(openPopups().length, 0);
        verify(!visibleOne("templateEditorSave").enabled, "an empty template is not saved");
        const form = vm.editor;
        form.measurement.setValue(form.measurement.rowOf("interval_report"), "600");
        tryVerify(() => visibleOne("templateEditorSave").enabled);
        click(visibleOne("templateEditorSave"));
        click(visibleOne("templateEditorBack"));
        tryVerify(() => visibleOne("templateRow_Office") !== undefined);

        // Rename inline, validated as typed.
        verify(vm.newFromHex("Lab", vm.hexOf("Office")));
        tryVerify(() => visibleOne("templateRow_Lab") !== undefined);
        click(visibleOne("templateRename_Office"));
        const field = visibleOne("templateRenameField_Office");
        verify(field !== undefined);
        field.text = "Lab";
        tryVerify(() => visibleOne("templateRenameError_Office") !== undefined);
        verify(!visibleOne("templateRenameSave_Office").enabled);
        field.text = "Head office";
        tryVerify(() => visibleOne("templateRenameSave_Office").enabled);
        click(visibleOne("templateRenameSave_Office"));
        tryVerify(() => visibleOne("templateRow_Head office") !== undefined);

        // Delete asks with ConfirmDialog (the only dialog of the page).
        click(visibleOne("templateDelete_Lab"));
        const page = visibleOne("stickerTemplatesPage");
        tryVerify(() => page.deleteDialog.opened);
        page.deleteDialog.accept();
        tryVerify(() => visibleAll("templateRow_Lab").length === 0);
        AppViewModel.closeGlobal("sticker-templates");
        compare(AppViewModel.globalPage, "");
    }

    function test_applyTemplateIsAWizardViewOfTheTab() {
        const vm = templates();
        verify(vm.newEmpty("Half hour"));
        vm.editor.measurement.setValue(vm.editor.measurement.rowOf("interval_report"), "1800");
        verify(vm.saveEdit());
        vm.closeEditor(false);
        openSticker(2162190413);
        showTools();
        click(visibleOne("tool_apply-template"));
        tryVerify(() => tab().wizard.open, 5000, "the wizard opens in the tab");
        tryVerify(() => visibleOne("wizardView") !== undefined, 5000, "in the page area of the tab");
        compare(openPopups().length, 0, "a wizard view, not a dialog");
        tab().wizard.primary(); // choose -> read -> review
        tryVerify(() => visibleOne("applyTemplateDifferences") !== undefined, 20000);
        verify(visibleOne("difference_0") !== undefined);
        compare(openPopups().length, 0);
        tab().wizard.cancel(true);
        tryVerify(() => !tab().wizard.open, 5000);
    }

    function test_configBarExportImport() {
        openSticker(2162190413);
        AppViewModel.showPage("sticker-config");
        tryVerify(() => visibleOne("stickerConfigPage") !== undefined);
        tryVerify(() => visibleOne("configExport") !== undefined && visibleOne("configExport").enabled, 20000);
        verify(visibleOne("configImport").enabled);
        compare(openPopups().length, 0);
    }

    function test_w1SlotsGuardOnBack() {
        openSticker(2162190413);
        const tools = showTools();
        click(visibleOne("tool_w1"));
        tryVerify(() => visibleOne("w1Tool") !== undefined);
        tryVerify(() => visibleOne("w1Read").enabled, 10000);
        click(visibleOne("w1Read"));
        tryVerify(() => visibleOne("w1Slots") !== undefined, 20000);
        click(visibleOne("w1SlotUp_2")); // swap of two empty slots: no change
        verify(!tools.w1.hasChanges);
        click(visibleOne("toolBack"));
        tryVerify(() => visibleOne("toolsList") !== undefined, 5000, "no question without changes");
    }

    function test_lrwKeysMasked() {
        openSticker(2162190413);
        const tools = showTools();
        click(visibleOne("tool_lrw-keys"));
        tryVerify(() => visibleOne("lrwRead") !== undefined && visibleOne("lrwRead").enabled, 10000);
        click(visibleOne("lrwRead"));
        tryVerify(() => tools.lrwKeys.count === 1, 20000);
        tryVerify(() => visibleOne("lrwDevice_2162190413") !== undefined);
        const value = visibleOne("lrwValue_2162190413_lorawan.lrw_appkey");
        if (value !== undefined)
            verify(value.text.indexOf("•") === 0, "masked until shown");
        compare(openPopups().length, 0);
        click(visibleOne("lrwClear"));
        tryCompare(tools.lrwKeys, "count", 0);
    }

    function test_vendorChangesAreWizardViews() {
        openSticker(2162190413);
        showTools();
        click(visibleOne("tool_change-key"));
        tryVerify(() => tab().wizard.open, 5000);
        tryVerify(() => visibleOne("wizardView") !== undefined, 5000);
        compare(openPopups().length, 0, "a wizard view, not a dialog");
        tab().wizard.primary(); // explain -> confirm
        tryVerify(() => visibleOne("keyChangeConfirm") !== undefined);
        verify(visibleOne("keyChangeConfirm").text.indexOf("sticker-keys.csv") >= 0);
        tab().wizard.cancel(true);
        tryVerify(() => !tab().wizard.open, 5000);
        showTools();
        click(visibleOne("tool_vendor-reset"));
        tryVerify(() => tab().wizard.open, 5000);
        compare(openPopups().length, 0);
        tab().wizard.cancel(true);
        tryVerify(() => !tab().wizard.open, 5000);
    }

    function test_importAsksBeforeReplacing() {
        const vm = templates();
        verify(vm.newEmpty("Office"));
        vm.editor.measurement.setValue(vm.editor.measurement.rowOf("interval_report"), "600");
        verify(vm.saveEdit());
        vm.closeEditor(false);
        AppViewModel.openGlobalPage("sticker-templates");
        tryVerify(() => visibleOne("stickerTemplatesPage") !== undefined);
        const file = templatesFolder() + "/../office-export.json";
        verify(vm.exportFile("Office", file));
        verify(!vm.importFile(file, false));
        const page = visibleOne("stickerTemplatesPage");
        tryVerify(() => page.replaceDialog.opened, 5000, "Replace / Cancel");
        page.replaceDialog.reject();
        tryVerify(() => !page.replaceDialog.opened);
        AppViewModel.closeGlobal("sticker-templates");
    }
}
