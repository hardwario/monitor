// Plan 0068 phase D (D1, D2, D3): the global page "Saved STICKERs" in the shell against the
// temporary database of tst_gui.cpp (fake keychain, never the user's database): its rail row next
// to "STICKER templates", Add… with write-only key fields that are empty after the save, the
// table, Import… and Export… as views of the page (no popup or dialog but ConfirmDialog), Delete…
// with the D16 question, Settings → STICKER (Open, the D12 line, the change-log retention and the
// batch sound) and that no key text is in the page after a save. Layout: 960 x 600 in Czech, no
// button of the page and its views clipped or overlapping.
import QtQuick
import QtQuick.Controls
import QtTest
import HardwarioMonitor

TestCase {
    id: testCase

    property var window: null
    readonly property string key1: "00112233445566778899aabbccddeeff"
    readonly property string key2: "a1a2a3a4a5a6a7a8a9aaabacadaeafb0"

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

    function rect(item) {
        const point = item.mapToItem(window.contentItem, 0, 0);
        return { x: point.x, y: point.y, w: item.width, h: item.height, name: item.objectName };
    }

    function checkInside(items) {
        for (const item of items) {
            const r = rect(item);
            verify(r.x >= -0.5 && r.x + r.w <= window.width + 0.5, `${r.name} is clipped: x=${r.x} w=${r.w}`);
            verify(r.y >= -0.5 && r.y + r.h <= window.height + 0.5, `${r.name} is clipped: y=${r.y} h=${r.h}`);
            if (item.implicitWidth !== undefined && item.text !== undefined && item.kind !== undefined)
                verify(item.width >= item.implicitWidth - 0.5, `${r.name} is narrower than its text`);
        }
    }

    function checkNoOverlap(items) {
        for (let i = 0; i < items.length; ++i) {
            for (let j = i + 1; j < items.length; ++j) {
                const a = rect(items[i]);
                const b = rect(items[j]);
                const overlap = a.x < b.x + b.w - 0.5 && b.x < a.x + a.w - 0.5
                              && a.y < b.y + b.h - 0.5 && b.y < a.y + a.h - 0.5;
                verify(!overlap, `${a.name} overlaps ${b.name}`);
            }
        }
    }

    function visibleNamed(names) {
        let items = [];
        for (const name of names)
            items = items.concat(visibleAll(name));
        return items;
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

    function saved() {
        return AppViewModel.globalPageViewModel("sticker-saved");
    }

    function page() {
        return visibleOne("savedStickersPage");
    }

    function openPage() {
        AppViewModel.openGlobalPage("sticker-saved");
        tryVerify(() => page() !== undefined, 5000, "the page is shown");
        tryVerify(() => !saved().loading, 5000);
    }

    // Every text in the page's items (labels, fields, buttons) joined.
    function textsOf(item) {
        let text = "";
        if (item.text !== undefined && typeof item.text === "string")
            text += item.text + "\n";
        const children = item.children ? item.children : [];
        for (let i = 0; i < children.length; ++i)
            text += textsOf(children[i]);
        if (item.contentItem && item.contentItem !== item && children.indexOf(item.contentItem) < 0)
            text += textsOf(item.contentItem);
        return text;
    }

    function addThroughTheForm(serial, name, secret) {
        click(visibleOne("savedAdd"));
        tryVerify(() => visibleOne("savedAddView") !== undefined);
        compare(openPopups().length, 0, "Add… is a view of the page");
        visibleOne("savedAddSerial").text = serial;
        visibleOne("savedAddName").text = name;
        visibleOne("savedAddSecretKey").text = secret;
        tryVerify(() => visibleOne("savedAddSave").enabled);
        click(visibleOne("savedAddSave"));
        tryVerify(() => visibleAll("savedAddView").length === 0, 10000, "back to the list");
        tryVerify(() => visibleOne("savedRow_" + serial) !== undefined, 10000, "the new row");
    }

    function removeAll() {
        saved().refresh();
        tryVerify(() => !saved().loading, 5000);
        saved().selectAll();
        if (saved().selectedCount > 0) {
            saved().removeSelected();
            tryVerify(() => saved().stickers.count === 0 && !saved().busy, 10000);
        }
    }

    function init() {
        AppViewModel.setLanguage("en");
        AppViewModel.uiMode.chooseMode(UiMode.Basic);
        testSupport.resetTabs();
        saved().showList();
        saved().search = "";
        saved().setCurrent("");
        saved().dismissError();
        removeAll();
        AppViewModel.closeGlobal("sticker-saved");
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
        testSupport.resetTabs();
        AppViewModel.closeGlobal("sticker-saved");
        AppViewModel.setLanguage("en");
        window.destroy();
        wait(50);
    }

    // The rail row next to "STICKER templates", without a page number (ADR-0459).
    function test_railRow() {
        tryVerify(() => visibleAll("railItem").length > 0, 5000, "the rail of the tab");
        const items = visibleAll("railItem");
        const savedItem = items.filter(item => item.text === "Saved STICKERs")[0];
        const templatesItem = items.filter(item => item.text === "STICKER templates")[0];
        verify(savedItem !== undefined, "the rail row");
        verify(templatesItem !== undefined);
        compare(savedItem.shortcutId, "");
        verify(rect(savedItem).y > rect(templatesItem).y, "below STICKER templates");
        verify(rect(savedItem).y - rect(templatesItem).y <= rect(templatesItem).h + 8, "next to it");
        click(savedItem);
        tryCompare(AppViewModel, "globalPage", "sticker-saved");
        tryVerify(() => page() !== undefined, 5000, "the page is shown");
        tryVerify(() => !saved().loading, 5000);
        verify(visibleOne("savedTable") === undefined, "no table while empty");
        tryVerify(() => visibleOne("savedCount").text === "Shown: 0");
    }

    function test_addKeepsNoKeyInThePage() {
        openPage();
        addThroughTheForm("2162190413", "Front door", testCase.key1);
        // The key fields are empty after the save; no key text anywhere in the page.
        compare(page().addSecretKey.text, "");
        compare(page().addVendorKey.text, "");
        compare(textsOf(page()).indexOf(testCase.key1), -1);
        compare(textsOf(page()).indexOf(testCase.key1.toUpperCase()), -1);
        const row = visibleOne("savedRow_2162190413");
        compare(row.keyState, "Key saved");
        compare(row.name, "Front door");
        compare(visibleOne("savedStatus").text, "Saved: STICKER 2162190413.");

        // The current row: rename, tags and the change log in the details.
        click(row);
        tryVerify(() => visibleOne("savedDetails") !== undefined);
        visibleOne("savedRenameField").text = "Main door";
        click(visibleOne("savedRename"));
        tryVerify(() => visibleOne("savedRow_2162190413").name === "Main door", 5000);
        visibleOne("savedTagsField").text = "office, north";
        click(visibleOne("savedSetTags"));
        tryVerify(() => visibleOne("savedRow_2162190413").tags === "north, office", 5000);
        verify(visibleOne("savedChangeLog") !== undefined);

        // A saved key is replaced only after the question (ConfirmDialog).
        click(visibleOne("savedAdd"));
        visibleOne("savedAddSerial").text = "2162190413";
        visibleOne("savedAddSecretKey").text = testCase.key2;
        tryVerify(() => visibleOne("savedAddSave").enabled);
        click(visibleOne("savedAddSave"));
        tryVerify(() => page().replaceDialog.opened, 5000);
        compare(page().replaceDialog.title, "Replace the saved key of STICKER 2162190413?");
        page().replaceDialog.accept();
        tryVerify(() => visibleAll("savedAddView").length === 0, 10000);
        compare(page().addSecretKey.text, "");
    }

    function test_searchSortAndDelete() {
        openPage();
        saved().add("2162190413", "Front door", "office", testCase.key1, "");
        tryVerify(() => !saved().busy, 5000);
        saved().add("2162190414", "Back door", "", testCase.key2, "");
        tryVerify(() => saved().stickers.count === 2 && !saved().loading, 10000);
        visibleOne("savedSearch").text = "";
        visibleOne("savedSearch").forceActiveFocus();
        keyClick(Qt.Key_B);
        keyClick(Qt.Key_A);
        tryVerify(() => saved().stickers.count === 1 && !saved().loading, 5000, "search by name");
        verify(visibleOne("savedRow_2162190414") !== undefined);
        saved().search = "";
        tryVerify(() => saved().stickers.count === 2 && !saved().loading, 5000);
        click(visibleOne("savedSort_" + SavedStickersViewModel.NameColumn));
        compare(saved().sortColumn, SavedStickersViewModel.NameColumn);

        // Delete… asks (D16).
        click(visibleOne("savedTick_2162190413"));
        compare(saved().selectedCount, 1);
        click(visibleOne("savedDelete"));
        tryVerify(() => page().deleteDialog.opened, 5000);
        compare(page().deleteDialog.title, "Delete 1 saved STICKER?");
        verify(page().deleteDialog.consequence.indexOf("Their keys are deleted too") === 0);
        page().deleteDialog.accept();
        tryVerify(() => saved().stickers.count === 1 && !saved().busy, 10000);
        compare(visibleAll("savedRow_2162190413").length, 0);
    }

    function test_importAndExportAreViewsOfThePage() {
        openPage();
        saved().add("2162190413", "Front door", "", testCase.key1, "");
        tryVerify(() => saved().stickers.count === 1 && !saved().busy && !saved().loading, 10000);
        // Import: the review with the key choice (the file from tst_gui.cpp's support: another
        // key for 2162190413).
        saved().importFile(testSupport.stickerKeysFile());
        tryVerify(() => visibleOne("savedImportView") !== undefined && saved().importReady, 10000);
        compare(openPopups().length, 0, "the review is a view of the page");
        verify(visibleOne("savedImportSummary").text.indexOf("Updated: 1") >= 0, visibleOne("savedImportSummary").text);
        verify(visibleOne("savedImportConflicts").text.indexOf("2162190413") >= 0);
        verify(visibleOne("savedImportKeepSavedKeys").checked, "keep the saved keys by default");
        click(visibleOne("savedImportApply"));
        tryVerify(() => visibleAll("savedImportView").length === 0 && !saved().busy, 10000);

        // Export: without keys by default; with keys shows the plain-text warning.
        click(visibleOne("savedExport"));
        tryVerify(() => visibleOne("savedExportView") !== undefined);
        compare(openPopups().length, 0, "the export view is a view of the page");
        verify(visibleOne("savedExportWithoutKeys").checked);
        compare(visibleAll("savedExportKeysWarning").length, 0);
        verify(!visibleOne("savedExportVendorKeys").enabled);
        verify(visibleOne("savedExportTags").checked);
        click(visibleOne("savedExportWithKeys"));
        tryVerify(() => visibleOne("savedExportKeysWarning") !== undefined);
        verify(visibleOne("savedExportVendorKeys").enabled);
        verify(!visibleOne("savedExportVendorKeys").checked);
        click(visibleOne("savedExportCancel"));
        tryVerify(() => visibleOne("savedTable") !== undefined);
    }

    // Plan 0068 D2: Settings → STICKER - Open, the reminder line, retention and the batch sound.
    function test_settingsSection() {
        saved().add("2162190413", "Front door", "", testCase.key1, "");
        tryVerify(() => !saved().busy, 10000);
        AppViewModel.openSettings("sticker");
        tryVerify(() => visibleOne("stickerSection") !== undefined, 5000);
        tryVerify(() => visibleOne("stickerLastExport") !== undefined, 5000);
        verify(visibleOne("stickerLastExport").text.indexOf("No export with keys yet.") === 0);
        verify(visibleOne("stickerProtectWithKeychain") !== undefined, "the key file: offered");
        const retention = visibleOne("stickerLogRetention");
        compare(retention.currentIndex, 3, "90 days");
        const sound = visibleOne("stickerBatchSound");
        verify(!sound.checked);
        click(sound);
        tryVerify(() => AppViewModel.stickers.batchSound);
        click(sound);
        tryVerify(() => !AppViewModel.stickers.batchSound);
        click(visibleOne("stickerDatabaseOpen"));
        tryCompare(AppViewModel, "globalPage", "sticker-saved");
        tryVerify(() => page() !== undefined, 5000);
    }

    // ADR-0061: 960 x 600 in Czech - the page, Add…, the import review and Export….
    function test_layoutInCzech() {
        AppViewModel.setLanguage("cs");
        window.width = 960;
        window.height = 600;
        saved().add("2162190413", "Přední dveře", "kancelář", testCase.key1, "");
        tryVerify(() => !saved().busy, 10000);
        openPage();
        tryVerify(() => visibleOne("savedRow_2162190413") !== undefined, 10000);
        saved().setCurrent("2162190413");
        waitForRendering(window.contentItem);
        const toolbar = visibleNamed(["savedSearch", "savedAdd", "savedImport", "savedExport", "savedDelete"]);
        compare(toolbar.length, 5);
        checkInside(toolbar);
        checkNoOverlap(toolbar);
        const header = [];
        for (let column = 0; column < 6; ++column)
            header.push(visibleOne("savedSort_" + column));
        checkInside(header);
        checkNoOverlap(header);
        const details = visibleNamed(["savedRename", "savedSetTags", "savedDetailsClose"]);
        compare(details.length, 3);
        checkInside(details);
        checkNoOverlap(details);
        checkInside(visibleNamed(["savedTick_2162190413"]));

        saved().showAdd("2162190414");
        waitForRendering(window.contentItem);
        const add = visibleNamed(["savedAddSave", "savedAddCancel"]);
        compare(add.length, 2);
        checkInside(add);
        checkNoOverlap(add);
        checkInside(visibleNamed(["savedAddSerial", "savedAddSecretKey", "savedAddVendorKey"]));
        compare(visibleOne("savedAddSerial").text, "2162190414");
        saved().showList();

        saved().showExport();
        saved().exportWithKeys = true;
        waitForRendering(window.contentItem);
        const exportButtons = visibleNamed(["savedExportSave", "savedExportCancel"]);
        compare(exportButtons.length, 2);
        checkInside(exportButtons);
        checkNoOverlap(exportButtons);
        checkInside(visibleNamed(["savedExportKeysWarning", "savedExportWithKeys", "savedExportSelection"]));
        saved().showList();

        saved().importFile(testSupport.stickerKeysFile());
        tryVerify(() => saved().importReady, 10000);
        waitForRendering(window.contentItem);
        const importButtons = visibleNamed(["savedImportApply", "savedImportCancel"]);
        compare(importButtons.length, 2);
        checkInside(importButtons);
        checkNoOverlap(importButtons);
        saved().showList();
        AppViewModel.setLanguage("en");
    }
}
