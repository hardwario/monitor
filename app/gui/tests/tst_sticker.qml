// Plan 0042 steps 1-4: STICKER over NFC in the shell against the simulated PC/SC service of
// tst_gui.cpp (one ACR1552 reader; STICKERs placed through testSupport.nfcPlaceSticker): the
// "Connect via ... | NFC" switch and the reader list, placing a STICKER opens its tab (rail with
// Info and Commands only, the Info page), the Commands page's ConfirmDialog (Cancel sends nothing,
// the confirmed reboot shows its result), the tag leaving ("Not on the reader"), the unknown-device
// view and Settings → STICKER (key file, no "Advanced tools" toggle).
import QtQuick
import QtTest
import HardwarioMonitor

TestCase {
    id: testCase

    property var window: null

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
        AppViewModel.stickerKeys.clear();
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
        verify(AppViewModel.stickerKeys.setFile(testSupport.stickerKeysFile()));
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
        verify(AppViewModel.stickerKeys.setFile(testSupport.stickerKeysFile()));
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

    function test_unknownSticker() {
        openSticker(2162190413);
        tryVerify(() => visibleAll("unknownSticker").length === 1, 10000);
        compare(visibleOne("unknownStickerTitle").text, "STICKER 2162190413 is not in the key file");
        verify(visibleOne("chooseKeyFile") !== undefined);
        compare(visibleAll("stickerInfoPage").length, 0, "the view replaces the pages");
        // A key file chosen meanwhile (Settings) makes it known.
        verify(AppViewModel.stickerKeys.setFile(testSupport.stickerKeysFile()));
        tryVerify(() => visibleAll("unknownSticker").length === 0, 20000);
        tryVerify(() => visibleOne("stickerInfoPage") !== undefined, 5000,
                  "the pages again (current page: " + tab().currentPage + ")");
    }

    function test_settingsSection() {
        AppViewModel.openSettings("sticker");
        tryVerify(() => visibleOne("stickerSection") !== undefined, 5000);
        compare(visibleOne("stickerKeysStatus").text, "No key file chosen.");
        verify(AppViewModel.stickerKeys.setFile(testSupport.stickerKeysFile()));
        tryCompare(visibleOne("stickerKeysStatus"), "text", "Devices in the key file: 1");
        // Amendment 2026-12-01 (ADR-0455): no "Advanced tools" toggle.
        const section = visibleOne("stickerSection");
        const switches = findAll(section, "stickerAdvancedTools");
        compare(switches.length, 0);
        AppViewModel.closeSettings();
    }
}
