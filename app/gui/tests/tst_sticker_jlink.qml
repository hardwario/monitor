// Plan 0058 Phase C (C1-C3, C5, C6): the J-Link STICKER tab against the fake J-Link library's STM32WL
// model - the Flash page's "STICKER firmware" card (prepared release, identity sentence, the 1.4
// docs link, no "Erase the whole chip first"), the Expert-mode alternatives, the wake window with
// its countdown and Cancel, the result hint, the maintenance actions per user mode (Expert only:
// "Erase everything (factory-blank)…" with the typed confirmation, never pre-filled), no Unlock for
// the unverified STM32WL family and no Share. The prepared firmware comes from the local fixture
// of testSupport.useStickerFirmware() (never github.com).
import QtQuick
import QtTest
import HardwarioMonitor

TestCase {
    id: testCase

    property var window: null

    name: "StickerJLink"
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

    function initTestCase() {
        verify(testSupport.useStickerFirmware() >= 0, "the local firmware fixture listens");
        window = Qt.createComponent("HardwarioMonitor", "Main").createObject(testCase);
        verify(window !== null);
        window.requestActivate();
        tryVerify(() => window.active);
    }

    function cleanupTestCase() {
        verify(testSupport.setSetting("ui/mode", "advanced"));
        window.destroy();
        wait(50);
        verify(testSupport.useScenario(""));
        AppViewModel.theme = "system";
        AppViewModel.setLanguage("en");
    }

    function init() {
        AppViewModel.setLanguage("en");
        AppViewModel.theme = "light";
        verify(testSupport.setSetting("ui/mode", "advanced"));
        testSupport.resetTabs();
        window.width = 1280;
        window.height = 1400;
    }

    // A debug STICKER (RTT console); `extra` extends the chip object.
    function openSticker(rdp, extra) {
        verify(testSupport.useScenario(`{"probes": [{"serialNumber": 801000001, "product": "Test Probe",
            "rtt": {"output": [{"atMs": 0, "buffer": 0, "text": "booted\\n"}]},
            "chip": {"family": "stm32wl", "rdp": ${rdp}${extra}}}]}`));
        verify(testSupport.configureStickerTab(0, 801000001, "Test Probe"));
        AppViewModel.showPage("flash");
        tryVerify(() => find("flashPage") !== null);
        tryVerify(() => find("kindCard2") !== null && find("kindCard2").width > 100, 5000);
        waitForRendering(window.contentItem);
        return testSupport.flashPage(0);
    }

    function openMaintenance() {
        if (!find("resetButton"))
            mouseClick(find("maintenanceHeader"));
        tryVerify(() => find("resetButton") !== null);
    }

    function test_card() {
        const flash = openSticker(0, "");
        verify(!find("kindCard0"));
        verify(!find("kindCard1"));
        compare(flash.kinds[0].title, "STICKER firmware");
        verify(!find("eraseChipOption"), "no Erase the whole chip first (D8)");
        verify(!find("keepEepromOption"));
        compare(find("cableNoteText").text, "Flashing keeps the serial number, keys and configuration of the STICKER.");
        compare(find("guideLink").text, "Updating from firmware 1.4? ↗");
        compare(find("designatedRadio").text, "STICKER 2.0.0 (recommended)");
        verify(find("designatedRadio").checked);
        verify(find("ownFileRadio") !== null);
        verify(!find("designatedChoice_1"), "no alternatives in Advanced mode");
        tryVerify(() => flash.source.designatedState === FirmwareSourceViewModel.DesignatedReady, 20000,
                  "downloaded from the local fixture when the card is shown");
        verify(testSupport.useStickerFirmware() >= 1, "fetched from the local fixture (unique content: never cached)");
        tryVerify(() => find("flashButton") !== null && find("flashButton").enabled, 5000);

        // Expert mode (D7): the debug and provisioning images.
        verify(testSupport.setSetting("ui/mode", "expert"));
        tryVerify(() => find("designatedChoice_1") !== null);
        compare(find("designatedChoice_1").text, "STICKER debug 2.0.0");
        compare(find("designatedChoice_2").text, "STICKER provisioning 2.0.0");
        mouseClick(find("designatedChoice_2"));
        compare(flash.source.designatedChoice, 2);
        verify(testSupport.setSetting("ui/mode", "basic"));
        tryVerify(() => find("designatedChoice_1") === null);
        compare(flash.source.designatedChoice, 0);
    }

    function test_waitingStateAndResultHint() {
        const flash = openSticker(0, `, "asleepUntilMs": 10000`);
        tryVerify(() => find("flashButton") !== null && find("flashButton").enabled, 20000);
        mouseClick(find("flashButton"));
        tryVerify(() => find("wakeWaiting") !== null, 20000, "the wake window is shown");
        compare(find("wakeText").text,
                "The STICKER is asleep. Remove the battery and insert it again — Monitor keeps trying for 60 seconds.");
        verify(find("wakeCountdown").text.startsWith("Still trying for "));
        verify(flash.cancelAvailable);
        tryVerify(() => flash.opState === FlashViewModel.Succeeded, 30000);
        tryVerify(() => find("resultText") !== null);
        compare(find("resultText").text, "STICKER flashed with 2.0.0.");
        compare(find("resultHint").text,
                "Disconnect the J-Link and reinsert the battery: with the probe attached the STICKER cannot sleep and drains its battery.");
    }

    function test_cancelInTheWakeWindow() {
        const flash = openSticker(0, `, "asleepUntilMs": 600000`);
        tryVerify(() => find("flashButton") !== null && find("flashButton").enabled, 20000);
        mouseClick(find("flashButton"));
        tryVerify(() => find("wakeWaiting") !== null, 20000);
        flash.cancel();
        tryVerify(() => flash.opState === FlashViewModel.Cancelled, 20000);
    }

    function test_maintenancePerMode() {
        const flash = openSticker(0, "");
        verify(testSupport.setSetting("ui/mode", "basic"));
        openMaintenance();
        verify(find("resetButton") !== null);
        verify(!find("resetHaltButton"));
        verify(!find("eraseCodeButton"), "Basic: no erase");
        verify(!find("eraseAllButton"));
        verify(!find("recoverButton"));

        verify(testSupport.setSetting("ui/mode", "advanced"));
        tryVerify(() => find("eraseCodeButton") !== null);
        compare(find("eraseCodeButton").text, "Erase firmware (keeps identity)");
        verify(!find("eraseAllButton"), "Advanced: no erase everything");
        verify(!find("recoverButton"));

        verify(testSupport.setSetting("ui/mode", "expert"));
        tryVerify(() => find("eraseAllButton") !== null);
        compare(find("eraseAllButton").text, "Erase everything (factory-blank)…");
        verify(!find("recoverButton"), "no Unlock: the STM32WL unlock is not verified (ADR-0454)");

        // The typed confirmation, never pre-filled.
        waitForRendering(window.contentItem);
        mouseClick(find("eraseAllButton"));
        const dialog = findChild(find("flashPage"), "maintenanceConfirm");
        tryVerify(() => dialog.opened);
        compare(dialog.title, "Erase everything on the STICKER?");
        compare(dialog.items, ["Serial number", "Secret key", "Claim token", "LoRaWAN keys", "Configuration", "Firmware"]);
        const field = findChild(dialog, "dialogConfirmField");
        verify(field.visible);
        compare(field.text, "");
        compare(findChild(dialog, "dialogConfirmPrompt").text, "Type “erase” to confirm.");
        const accept = findChild(dialog, "dialogAccept");
        verify(!accept.enabled);
        field.forceActiveFocus();
        keyClick(Qt.Key_E);
        keyClick(Qt.Key_R);
        verify(!accept.enabled);
        keyClick(Qt.Key_A);
        keyClick(Qt.Key_S);
        keyClick(Qt.Key_E);
        tryVerify(() => accept.enabled);
        mouseClick(accept);
        tryVerify(() => flash.opState === FlashViewModel.Succeeded, 30000);
        compare(flash.resultText, "Everything on the STICKER was erased; it is factory-blank now.");
        flash.dismissResult();

        // Opened again: the field is empty again.
        openMaintenance();
        tryVerify(() => find("eraseAllButton") !== null && find("eraseAllButton").enabled, 20000,
                  "canRunMaintenance " + flash.canRunMaintenance);
        find("eraseAllButton").clicked(); // the form scrolled after the result card
        tryVerify(() => dialog.opened);
        compare(field.text, "");
        verify(!accept.enabled);
        keyClick(Qt.Key_Escape);
        tryVerify(() => !dialog.visible);
    }

    function test_protectedStickerOffersNoUnlock() {
        const flash = openSticker(1, "");
        verify(testSupport.setSetting("ui/mode", "expert"));
        flash.source.loadFile(testSupport.writeModuleHex("own.hex", 32));
        tryVerify(() => find("flashButton") !== null && find("flashButton").enabled, 5000);
        mouseClick(find("flashButton"));
        tryVerify(() => flash.opState === FlashViewModel.Failed, 20000);
        compare(flash.error.code, "target.protected");
        compare(flash.errorCustomActionText, "");
        tryVerify(() => find("resultError") !== null);
        verify(find("errorSuggestion").text.endsWith("Unlocking this chip is not available yet; contact HARDWARIO support."),
               find("errorSuggestion").text);
        verify(find("errorPrimary").text !== "Unlock…");
    }

    function test_noShare() {
        openSticker(0, "");
        AppViewModel.toggleConnection();
        tryCompare(AppViewModel.currentTabViewModel, "state", DeviceTabViewModel.Connected, 20000);
        verify(!AppViewModel.currentTabViewModel.remoteShare.available);
        AppViewModel.showPage("console");
        tryVerify(() => find("shareButton") !== null, 5000);
        verify(!find("shareButton").enabled, "Share with support is not offered (plan 0059 A0)");
    }
}
