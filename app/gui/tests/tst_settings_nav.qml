// The Settings tab's navigation (plan 0073 S1, S2; ADR-0487): the rail stays on the Settings tab
// and acts on the last device tab (disabled without a usable one); the section list left of the
// settings column follows the mode, scrolls to a section on click, highlights the section at the
// top while scrolling (scroll-spy), is hidden below the compact width and is named for screen
// readers.
import QtQuick
import QtQuick.Controls
import QtTest
import HardwarioMonitor

TestCase {
    id: testCase

    property var window: null

    name: "SettingsNav"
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

    function settingsVm() {
        return AppViewModel.globalPageViewModel("settings");
    }

    function flickable() {
        return find("settingsScroll").contentItem;
    }

    // The ids of the nav items shown, in order.
    function navIds() {
        const nav = find("settingsNav");
        return settingsVm().sections.map(section => section.sectionId)
                   .filter(id => findAll(nav, "settingsNavItem_" + id).filter(effectivelyVisible).length === 1);
    }

    function navItem(sectionId) {
        return findAll(find("settingsNav"), "settingsNavItem_" + sectionId)[0];
    }

    function railItem(text) {
        return findAll(find("navRail"), "railItem").filter(item => item.text === text && item.visible)[0];
    }

    function initTestCase() {
        // Worker-thread log messages bypass Qt Test's per-row handler (TSan, review 0009).
        testSupport.routeWorkerThreadMessages();
        window = Qt.createComponent("HardwarioMonitor", "Main").createObject(testCase);
        verify(window !== null);
    }

    function cleanupTestCase() {
        window.destroy();
        wait(50); // the deferred delete runs before the engine goes away
        AppViewModel.setLanguage("en");
    }

    function init() {
        verify(testSupport.setSetting("ui/mode", "advanced"));
        AppViewModel.setLanguage("en");
        testSupport.resetTabs();
        // A configured tab: the probe picker does not scan behind the Settings page.
        verify(testSupport.configureTab(0, "app", 801000001, "Test Probe"));
        window.width = 1280;
        window.height = 800;
        AppViewModel.openGlobalPage("settings");
        tryVerify(() => find("settingsPage") !== null);
        tryVerify(() => find("settingsNav") !== null);
        waitForRendering(window.contentItem);
        flickable().contentY = 0;
    }

    function cleanup() {
        AppViewModel.closeGlobalPage();
    }

    // S2: one item per section the mode shows, in order, named for screen readers.
    function test_sectionsFollowTheMode() {
        const nav = find("settingsNav");
        compare(nav.Accessible.name, "Settings sections");
        compare(nav.Accessible.role, Accessible.List);
        compare(navIds(), ["general", "console", "jlink", "nrfutil", "mcp", "about"]);
        compare(navItem("jlink").text, "J-Link");
        // The settings column stays right of the list.
        const navRight = nav.mapToItem(window.contentItem, 0, 0).x + nav.width;
        const title = find("settingsTitle");
        verify(title.mapToItem(window.contentItem, 0, 0).x >= navRight, "the column is right of the list");

        verify(testSupport.setSetting("ui/mode", "basic"));
        tryVerify(() => navIds().indexOf("jlink") < 0);
        compare(navIds(), settingsVm().sections.map(section => section.sectionId));
        verify(testSupport.setSetting("ui/mode", "expert"));
        tryVerify(() => navIds().indexOf("expert") >= 0);
        compare(navIds(), settingsVm().sections.map(section => section.sectionId));
    }

    // S2: a click scrolls to the section and highlights it; scrolling moves the highlight.
    function test_clickScrollsAndScrollSpyHighlights() {
        verify(navItem("general").selected);
        mouseClick(navItem("jlink"));
        const section = find("section_jlink");
        tryVerify(() => Math.abs(flickable().contentY - section.y) < 1, 3000, "scrolled to J-Link");
        tryVerify(() => navItem("jlink").selected);
        verify(!navItem("general").selected);
        compare(AppViewModel.settingsSection, "");

        // Scroll-spy: the section whose top is at the top of the view.
        flickable().contentY = find("section_console").y;
        tryVerify(() => navItem("console").selected);
        flickable().contentY = find("section_console").y + 4;
        tryVerify(() => navItem("console").selected);
        flickable().contentY = 0;
        tryVerify(() => navItem("general").selected);
        verify(!navItem("console").selected);
    }

    // S2: hidden below the compact width (1100 px).
    function test_hiddenBelowTheCompactWidth() {
        window.width = 1099;
        tryVerify(() => find("settingsNav") === null);
        verify(find("settingsTitle") !== null);
        window.width = 1280;
        tryVerify(() => find("settingsNav") !== null);
    }

    // S1: the rail stays on the Settings tab, Settings selected; its pages act on the last device
    // tab.
    function test_railActsOnTheLastDeviceTab() {
        verify(find("navRail") !== null);
        verify(railItem("Settings").selected);
        const console = railItem("Console");
        verify(console.enabled);
        verify(!console.selected);
        mouseClick(console);
        tryCompare(AppViewModel, "globalPage", "");
        compare(AppViewModel.currentTab, 0);
        compare(AppViewModel.currentTabViewModel.currentPage, "console");
        verify(console.selected);
        verify(AppViewModel.tabs.settingsOpen);
    }

    // S1: a last device tab that is still choosing its device: the page items are disabled.
    function test_railDisabledWithoutADevice() {
        AppViewModel.closeGlobalPage();
        testSupport.resetTabs(); // one Choose device tab
        AppViewModel.openGlobalPage("settings");
        tryCompare(AppViewModel, "globalPage", "settings");
        verify(find("navRail") !== null);
        tryVerify(() => !railItem("Console").enabled);
        verify(!railItem("Flash").enabled);
        verify(railItem("Settings").enabled);
        verify(railItem("Settings").selected);
    }
}
