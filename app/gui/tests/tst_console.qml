// The console page (plan 0005): search bar keys (Ctrl+F / Ctrl+L, Enter / Shift+Enter, Esc twice,
// the mode switch keeps both queries, the shell's Search-only bar), rows in light and dark, the
// toolbar at 960 px in Czech, the stacked split below 1000 px, banners and the empty state; review
// round 1: plain-text rows with highlight rectangles (K4/K5), the view is not re-centred on the
// current match by new lines (K2), scrolling while lines stream stops following (K3), the split
// handle's focus ring (K11), a command that was not sent stays in the input (K9); Down keeps the
// typed text when not walking the history; plan 0021 phase 2: device commands learned on connect
// or lazily (fake Zephyr shell).
// Plan 0051: the bottom bars line up (ADR-0378); the log toolbar is one row (ADR-0379).
// Plan 0073 S7 (ADR-0495): the log search bar fits in cs / de / pl / sk at 960, 1099 and 1280 px,
// compact (Aa / .* in a ⋯ menu, the counts elided) when narrow.
// Lines are added to the tab's log by testSupport (no device needed).
import QtQuick
import QtQuick.Controls
import QtTest
import HardwarioMonitor

TestCase {
    id: testCase

    property var window: null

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

    function shown(name) {
        return findAll(window.contentItem, name).filter(effectivelyVisible);
    }

    function one(name) {
        const items = shown(name);
        verify(items.length === 1, name + ": " + items.length);
        return items[0];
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
        }
    }

    function checkNoOverlap(items) {
        for (let i = 0; i < items.length; ++i) {
            for (let j = i + 1; j < items.length; ++j) {
                const a = rect(items[i]);
                const b = rect(items[j]);
                const overlap = a.x < b.x + b.w - 0.5 && b.x < a.x + a.w - 0.5
                              && a.y < b.y + b.h - 0.5 && b.y < a.y + a.h - 0.5;
                verify(!overlap, `${a.name} overlaps ${b.name}: x=${a.x} w=${a.w}, x=${b.x} w=${b.w}`);
            }
        }
    }

    function vm() {
        return testSupport.consoleViewModel(0);
    }

    function openConsole() {
        verify(testSupport.configureTab(0, "app", 801000001, "Test Probe"));
        AppViewModel.showPage("console");
        tryVerify(() => shown("consolePage").length === 1, 5000);
        tryVerify(() => shown("consoleToolbar").length === 1, 5000);
    }

    function addLogLines() {
        testSupport.appendConsoleLines(0, 1, 1, "<dbg> therm: 23.8 C", 1, 0);
        testSupport.appendConsoleLines(0, 1, 1, "<inf> ctr_cloud: Uplink started", 2, 0);
        testSupport.appendConsoleLines(0, 1, 1, "— disconnected —", 0, 2);
        testSupport.appendConsoleLines(0, 1, 1, "<wrn> ctr_lte: RSRP low", 3, 0);
        testSupport.appendConsoleLines(0, 1, 1, "<err> ctr_cloud: Uplink timeout", 4, 0);
        testSupport.appendConsoleLines(0, 0, 1, "uart:~$ ", 0, 0);
        testSupport.appendConsoleLines(0, 0, 1, "version", 0, 1);
    }

    function initTestCase() {
        // Worker-thread log messages bypass Qt Test's per-row handler (TSan, review 0009).
        testSupport.routeWorkerThreadMessages();
        AppViewModel.setLanguage("en");
        testSupport.resetTabs();
        window = Qt.createComponent("HardwarioMonitor", "Main").createObject(testCase);
        verify(window !== null);
    }

    function cleanupTestCase() {
        testSupport.resetTabs();
        AppViewModel.setLanguage("en");
        AppViewModel.theme = "system";
        window.destroy();
        wait(50); // the deferred delete runs before the engine goes away
    }

    function init() {
        testSupport.resetTabs();
        AppViewModel.setLanguage("en");
        window.width = 1280;
        window.height = 800;
        openConsole();
        vm().clear(3);
        vm().log.clearFilter();
        vm().log.findText = "";
        vm().shell.findText = "";
        vm().paused = false;
        vm().following = true;
    }

    function test_notConnectedEmptyState() {
        verify(vm().showConnectState);
        one("notConnectedState");
        addLogLines();
        tryVerify(() => shown("notConnectedState").length === 0);
        one("consoleSplit");
    }

    function test_rows_data() {
        return [{ tag: "light", theme: "light" }, { tag: "dark", theme: "dark" }];
    }

    function test_rows(data) {
        AppViewModel.theme = data.theme;
        addLogLines();
        waitForRendering(window.contentItem);
        const rows = shown("consoleRow");
        verify(rows.length >= 7, rows.length);
        let warning = null;
        let marker = null;
        let echo = null;
        for (const row of rows) {
            if (row.text === "<wrn> ctr_lte: RSRP low")
                warning = row;
            else if (row.text === "— disconnected —")
                marker = row;
            else if (row.text === "> version")
                echo = row;
        }
        verify(warning !== null && marker !== null && echo !== null);
        compare(warning.textColour, Theme.warning);
        compare(warning.levelTag, "W");
        compare(marker.textColour, Theme.textMuted);
        compare(echo.textColour, Theme.shellEcho);
        AppViewModel.theme = "system";
    }

    function test_searchBarKeys() {
        addLogLines();
        const log = vm().log;
        const logList = shown("consoleList").filter(l => l.model === log)[0];
        verify(logList !== undefined);
        logList.forceActiveFocus();
        const bar = one("logSearchBar");

        // Ctrl+F: Search mode, field focused; Enter / Shift+Enter step through the matches.
        keySequence("Ctrl+F");
        const field = findAll(bar, "searchField")[0];
        tryVerify(() => field.activeFocus);
        compare(bar.mode, "search");
        keyClick(Qt.Key_U);
        keyClick(Qt.Key_P);
        keyClick(Qt.Key_L);
        compare(log.findText, "upl");
        tryVerify(() => log.matchCount === 2);
        keyClick(Qt.Key_Return);
        compare(log.currentMatch, 1);
        verify(!log.following); // moving to a match stops following
        keyClick(Qt.Key_Return, Qt.ShiftModifier);
        compare(log.currentMatch, 2);

        // Ctrl+L: Filter mode with its own query; Ctrl+F returns to the search query.
        keySequence("Ctrl+L");
        compare(bar.mode, "filter");
        compare(field.text, "");
        keyClick(Qt.Key_C);
        keyClick(Qt.Key_T);
        keyClick(Qt.Key_R);
        compare(log.filterText, "ctr");
        tryVerify(() => log.visibleLines === 4 && !log.searching); // 3 matches + the marker
        keySequence("Ctrl+F");
        compare(bar.mode, "search");
        compare(field.text, "upl");
        // ADR-0379: the active filter stays visible in Search mode as the ✕ and the field's suffix.
        one("clearFilterIcon");
        compare(one("filterCount").text, "Filter: ctr");

        // Esc clears the search and returns to the log; a second Esc clears the filter.
        keyClick(Qt.Key_Escape);
        compare(log.findText, "");
        tryVerify(() => logList.activeFocus);
        verify(log.filterActive);
        keyClick(Qt.Key_Escape);
        verify(!log.filterActive);
        tryVerify(() => log.visibleLines === 5);
    }

    function logList() {
        return shown("consoleList").filter(l => l.model === vm().log)[0];
    }

    function rowWithText(text) {
        return shown("consoleRow").filter(r => r.text === text)[0];
    }

    // K4/K5 (ADR-0045): rows stay plain text; matches are rectangles behind the text.
    function test_searchHighlightRectangles() {
        addLogLines();
        vm().log.findText = "uplink";
        tryVerify(() => vm().log.matchCount === 2 && !vm().log.searching);
        waitForRendering(window.contentItem);
        const row = rowWithText("<inf> ctr_cloud: Uplink started");
        verify(row !== undefined);
        compare(row.matchRanges.length, 1);
        compare(row.matchRanges[0].start, 17);
        compare(row.matchRanges[0].length, 6);
        const highlights = findAll(row, "matchHighlight");
        compare(highlights.length, 1);
        verify(highlights[0].width > 10 && highlights[0].x > 10, `${highlights[0].x} ${highlights[0].width}`);
        compare(highlights[0].color, Theme.findMatch);
        compare(findAll(rowWithText("<dbg> therm: 23.8 C"), "matchHighlight").length, 0);
        // The current match is drawn more strongly.
        vm().log.findNext();
        tryVerify(() => findAll(rowWithText("<inf> ctr_cloud: Uplink started"), "matchHighlight")[0].color
                  === Theme.findCurrent);
        // Wrapped lines: a match across a line break gets a rectangle per line.
        ConsoleSettings.wrapLines = true;
        const longText = "x".repeat(400) + "uplink" + "y".repeat(400);
        testSupport.appendConsoleLines(0, 1, 1, longText, 2, 0);
        tryVerify(() => vm().log.matchCount === 3);
        vm().log.findText = "x".repeat(100) + "uplink" + "y".repeat(100);
        tryVerify(() => vm().log.matchCount === 1 && !vm().log.searching);
        waitForRendering(window.contentItem);
        const wrapped = rowWithText(longText);
        verify(wrapped !== undefined);
        verify(findAll(wrapped, "matchHighlight").length >= 2, findAll(wrapped, "matchHighlight").length);
        ConsoleSettings.wrapLines = false;
    }

    // K2: new lines (and their matches) never move the view back to the current match.
    function test_newMatchesDoNotMoveTheView() {
        testSupport.appendConsoleLines(0, 1, 300, "<inf> uplink %1", 2, 0);
        vm().log.findText = "uplink";
        tryVerify(() => vm().log.matchCount === 300 && !vm().log.searching);
        const list = logList();
        tryVerify(() => list.height > 0 && list.contentHeight > list.height);
        vm().log.findNext(); // the first match, at the top
        waitForRendering(window.contentItem);
        list.contentY = list.contentHeight / 2; // the user scrolls elsewhere
        const position = list.contentY;
        testSupport.appendConsoleLines(0, 1, 20, "<inf> uplink more %1", 2, 0);
        waitForRendering(window.contentItem);
        compare(vm().log.matchCount, 320);
        compare(list.contentY, position);
    }

    // K3: a wheel scroll or holding the scroll bar stops following while lines stream in.
    function test_scrollWhileStreaming() {
        testSupport.appendConsoleLines(0, 1, 300, "<inf> line %1", 2, 0);
        const list = logList();
        tryVerify(() => list.height > 0 && list.contentHeight > list.height && list.atYEnd);
        verify(vm().log.following);
        mouseWheel(list, list.width / 2, list.height / 2, 0, 360);
        testSupport.appendConsoleLines(0, 1, 5, "<inf> during %1", 2, 0); // while it moves
        tryVerify(() => !list.moving, 3000);
        verify(!vm().log.following);
        verify(!list.atYEnd);
        const position = list.contentY;
        testSupport.appendConsoleLines(0, 1, 5, "<inf> after %1", 2, 0);
        waitForRendering(window.contentItem);
        compare(list.contentY, position);
        verify(vm().log.newLinesWhileNotFollowing >= 5);
        one("newLinesPill");

        // The scroll bar: pressing it stops following at once.
        vm().log.following = true;
        tryVerify(() => list.atYEnd);
        const bar = findAll(list.parent, "consoleScrollBar")[0];
        verify(bar !== undefined);
        mousePress(bar, bar.width / 2, bar.height - 4);
        verify(!vm().log.following);
        testSupport.appendConsoleLines(0, 1, 5, "<inf> held %1", 2, 0);
        waitForRendering(window.contentItem);
        verify(!vm().log.following);
        mouseRelease(bar, bar.width / 2, bar.height - 4);
    }

    // ---- 0021 -----------------------------------------------------------------------------

    function topIndex(list) {
        return list.indexAt(1, list.contentY + 1);
    }

    // ADR-0169: a wheel notch moves whole rows (the system's lines per scroll), no coasting, the
    // top row aligned; keys move by rows and pages.
    function test_wheelAndKeysScrollWholeRows() {
        testSupport.appendConsoleLines(0, 1, 300, "<inf> line %1", 2, 0);
        const list = logList();
        tryVerify(() => list.height > 0 && list.contentHeight > list.height && list.atYEnd);
        const lines = Math.max(1, Qt.styleHints.wheelScrollLines);
        const before = topIndex(list);
        mouseWheel(list, list.width / 2, list.height / 2, 0, 120);
        verify(!list.moving); // no coasting
        verify(!vm().log.following);
        compare(topIndex(list), before - lines);
        const row = list.itemAtIndex(topIndex(list));
        verify(row !== null);
        compare(row.y, list.contentY); // aligned to a row boundary

        list.forceActiveFocus();
        const top = topIndex(list);
        keyClick(Qt.Key_Up);
        compare(topIndex(list), top - 1);
        keyClick(Qt.Key_Down);
        compare(topIndex(list), top);
        keyClick(Qt.Key_PageUp);
        verify(topIndex(list) < top - 1);
        keyClick(Qt.Key_Home, Qt.ControlModifier);
        compare(topIndex(list), 0);
        keyClick(Qt.Key_End, Qt.ControlModifier);
        verify(vm().log.following);
        tryVerify(() => list.atYEnd);
    }

    // Review F3: a diagonal wheel event keeps its vertical part (the dominant axis decides).
    function test_diagonalWheelScrollsVertically() {
        testSupport.appendConsoleLines(0, 1, 300, "<inf> line %1 " + "wide ".repeat(100), 2, 0);
        const list = logList();
        tryVerify(() => list.height > 0 && list.contentHeight > list.height && list.atYEnd);
        const lines = Math.max(1, Qt.styleHints.wheelScrollLines);
        const before = topIndex(list);
        const x = list.contentX;
        mouseWheel(list, list.width / 2, list.height / 2, 20, 120);
        compare(topIndex(list), before - lines);
        compare(list.contentX, x);
        // Mostly horizontal: scrolls sideways only.
        mouseWheel(list, list.width / 2, list.height / 2, -120, 10);
        compare(topIndex(list), before - lines);
        verify(list.contentX > x);
    }

    // ADR-0173 (N10): at the end of a log with a line wider than the view, the last row is fully
    // above the horizontal bar, a press selects it and Ctrl+C copies it; a press suspends Follow.
    function test_lastRowIsSelectableAtTheEnd() {
        testSupport.appendConsoleLines(0, 1, 100, "<inf> line %1", 2, 0);
        testSupport.appendConsoleLines(0, 1, 1, "<inf> " + "wide ".repeat(200), 2, 0);
        testSupport.appendConsoleLines(0, 1, 1, "<inf> the last line", 2, 0);
        const list = logList();
        tryVerify(() => list.atYEnd && list.count === 102);
        const hbar = findAll(list.parent, "consoleHorizontalBar")[0];
        tryVerify(() => hbar.visible && hbar.height > 0);
        const last = list.itemAtIndex(list.count - 1);
        verify(last !== null);
        const lastBottom = () => last.mapToItem(window.contentItem, 0, last.height).y;
        const barTop = () => hbar.mapToItem(window.contentItem, 0, 0).y;
        // The bar shortens the list; follow moves the end back into view through Qt.callLater
        // (later than the next frame on the Windows runners).
        tryVerify(() => list.atYEnd && lastBottom() <= barTop() + 0.5);
        waitForRendering(window.contentItem);
        verify(lastBottom() <= barTop() + 0.5, `last row ends at ${lastBottom()}, bar starts at ${barTop()}`);
        const vbar = findAll(list.parent, "consoleScrollBar")[0];
        verify(vbar.mapToItem(window.contentItem, 0, 0).x >= list.mapToItem(window.contentItem, list.width, 0).x - 0.5);
        mousePress(last, 10, last.height / 2);
        // Follow is suspended while pressed: new lines do not move the rows.
        const position = list.contentY;
        testSupport.appendConsoleLines(0, 1, 5, "<inf> during %1", 2, 0);
        waitForRendering(window.contentItem);
        compare(list.contentY, position);
        mouseRelease(last, 10, last.height / 2);
        verify(last.selected);
        verify(vm().log.hasSelection);
        keySequence(StandardKey.Copy);
        // Follow resumes after the release (the view was at the end).
        verify(vm().log.following);
        tryVerify(() => list.atYEnd);
    }

    // ADR-0173: dragging a selection below the view scrolls by rows and extends it to the end.
    function test_dragPastTheEdgeExtendsTheSelection() {
        testSupport.appendConsoleLines(0, 1, 200, "<inf> line %1", 2, 0);
        const list = logList();
        tryVerify(() => list.atYEnd && list.count === 200);
        vm().following = false;
        waitForRendering(window.contentItem);
        list.positionViewAtIndex(100, ListView.Beginning);
        waitForRendering(window.contentItem);
        verify(topIndex(list) >= 90, topIndex(list));
        const first = list.itemAtIndex(topIndex(list) + 1);
        mousePress(first, 10, first.height / 2);
        for (let y = 0; y < 400; y += 40)
            mouseMove(first, 10, first.height / 2 + list.height + y, -1, Qt.LeftButton);
        tryVerify(() => list.atYEnd, 10000);
        mouseMove(first, 10, first.height / 2 + list.height + 400, -1, Qt.LeftButton);
        wait(150);
        mouseRelease(first, 10, first.height / 2 + list.height + 400);
        const lastRow = list.itemAtIndex(list.count - 1);
        verify(lastRow !== null && lastRow.selected);
    }

    // ADR-0171: hexdump lines are hidden by the default chips; H shows them muted.
    function test_hexdumpChip() {
        testSupport.appendConsoleLines(0, 1, 1, "<inf> app: Received:", 2, 0);
        testSupport.appendConsoleLines(0, 1, 2, "    44 74 4f 34 |DtO4 %1", 5, 0);
        const log = vm().log;
        const chip = one("levelHexdump");
        verify(!chip.checked);
        tryVerify(() => log.visibleLines === 1 && log.totalLines === 3);
        verify(!log.filterActive);
        mouseClick(chip);
        tryVerify(() => log.visibleLines === 3 && !log.searching);
        waitForRendering(window.contentItem);
        const row = shown("consoleRow").filter(r => r.levelTag === "H")[0];
        verify(row !== undefined);
        compare(row.textColour, Theme.textMuted);
        mouseClick(chip);
        tryVerify(() => log.visibleLines === 1);
    }

    function ghost() {
        return findAll(window.contentItem, "ghostText")[0];
    }

    // ADR-0170: the automatic list above the input (commands, then history), ghost text, the
    // ↑ ↓ / Tab / Esc / Enter rules, Tab completion; off by the setting.
    function test_suggestions() {
        AppViewModel.currentTabViewModel.connection.connectDevice();
        tryCompare(AppViewModel.currentTabViewModel, "state", DeviceTabViewModel.Connected, 10000);
        tryVerify(() => vm().inputEnabled);
        testSupport.addConsoleHistory(0, "lte test");
        testSupport.addConsoleHistory(0, "led on");
        testSupport.setConsoleCommands(0, ["lte", "led", "app"]);
        const input = one("shellInput");
        const field = one("commandInput");
        field.forceActiveFocus();
        field.text = "";
        keyClick(Qt.Key_L);
        const list = input.suggestionList;
        tryVerify(() => list.opened);
        compare(list.rows.length, 4); // lte, led, then "led on", "lte test"
        compare(list.rows[0].label, "lte");
        compare(list.rows[2].kind, "history");
        compare(findAll(list.contentItem, "suggestionRow0")[0].highlighted, true);
        // The ghost text is the rest of the highlighted row.
        compare(ghost().text, "te ");
        verify(ghost().visible);
        // After the typed text, not over it.
        fuzzyCompare(ghost().x, field.positionToRectangle(field.length).x, 1);
        verify(ghost().x > 0);
        // Enter sends the typed line unless the highlight was moved.
        keyClick(Qt.Key_Down);
        compare(list.currentIndex, 1);
        keyClick(Qt.Key_Return);
        compare(field.text, "led ");
        // Esc closes the list until the next keystroke.
        tryVerify(() => list.opened); // "led " lists "led on"
        keyClick(Qt.Key_Escape);
        verify(!list.opened);
        verify(!ghost().visible);
        keyClick(Qt.Key_O);
        tryVerify(() => list.opened);
        compare(ghost().text, "n");
        // → accepts the ghost text / the highlighted row.
        keyClick(Qt.Key_Right);
        compare(field.text, "led on");
        // Tab completes and never leaves the field.
        field.text = "";
        keyClick(Qt.Key_A);
        keyClick(Qt.Key_Tab);
        compare(field.text, "app ");
        verify(field.activeFocus);
        // Off by the setting: no list, the history ghost text stays.
        ConsoleSettings.suggestions = false;
        field.text = "";
        keyClick(Qt.Key_L);
        keyClick(Qt.Key_E);
        verify(!list.opened);
        compare(ghost().text, "d on");
        ConsoleSettings.suggestions = true;
        field.text = "";
    }

    SignalSpy {
        id: treeSpy
        signalName: "commandTreeChanged"
    }

    // The fake Zephyr shell; a new firmware version per call, so no cached tree is found. With
    // withoutShellHelp `help` is the CONFIG_SHELL_HELP-less form: bare names, no -h marker
    // (plan 0022, ADR-0178).
    function useZephyrShell(withoutShellHelp) {
        const help = withoutShellHelp
            ? "Available commands:\n  app\n  lte\n"
            : "You can try to call commands with <-h> or <--help> parameter for more information.\n\n"
              + "Available commands:\n  app   :Application commands\n"
              + "  lte   :LTE commands\n";
        verify(testSupport.useScenario(JSON.stringify({
            libraryVersion: 81000,
            probes: [{ serialNumber: 801000001, product: "Test Probe",
                       rtt: { output: [{ atMs: 0, buffer: 0, text: "uart:~$ booted A\n" }],
                              responses: {
                                  "info show": "fw-name: hio-test-qml-learning\nfw-version: v0.0." + Date.now() + "\n",
                                  "help": help,
                                  "lte -h": "Subcommands:\n  state  :Get LTE state\n  test   :Test mode\n" } } }]
        })));
    }

    function connectToZephyrShell() {
        treeSpy.target = vm();
        treeSpy.clear();
        AppViewModel.currentTabViewModel.connection.connectDevice();
        tryCompare(AppViewModel.currentTabViewModel, "state", DeviceTabViewModel.Connected, 10000);
        tryVerify(() => AppViewModel.currentTabViewModel.deviceInfo.valid, 5000);
    }

    // Plan 0021 phase 2 (C4): `help` on connect (console/readCommandsOnConnect on), then the
    // suggestion list with the learned device commands and `lte -h` when "lte " is typed, through
    // silent queries of the fake Zephyr shell.
    function test_learnedDeviceCommands() {
        useZephyrShell();
        connectToZephyrShell();
        // Learned without typing anything.
        tryVerify(() => treeSpy.count > 0 && !vm().readingCommands, 5000);
        const input = one("shellInput");
        const field = one("commandInput");
        field.forceActiveFocus();
        field.text = "";
        const list = input.suggestionList;
        keyClick(Qt.Key_L);
        tryVerify(() => list.opened && list.rows.length > 0);
        compare(list.rows[0].kind, "command");
        compare(list.rows[0].label, "lte");
        compare(list.rows[0].help, "LTE commands");
        keyClick(Qt.Key_T);
        keyClick(Qt.Key_E);
        keyClick(Qt.Key_Space);
        tryVerify(() => list.opened && list.rows.length === 2 && list.rows[1].label === "test", 5000);
        compare(list.rows[0].label, "state");
        // The ghost text starts after the typed text (also after a trailing space).
        compare(ghost().text, "state ");
        fuzzyCompare(ghost().x, field.positionToRectangle(field.length).x, 1);
        field.text = "";
        verify(testSupport.useScenario(""));
    }

    // Plan 0022 (ADR-0178): without the -h marker in `help` the top-level commands are suggested,
    // but "lte " sends no `lte -h` (the shell would answer it: `state` would show up).
    function test_learnedTopLevelOnlyWithoutShellHelp() {
        useZephyrShell(true);
        connectToZephyrShell();
        tryVerify(() => treeSpy.count > 0 && !vm().readingCommands, 5000);
        const input = one("shellInput");
        const field = one("commandInput");
        field.forceActiveFocus();
        field.text = "";
        const list = input.suggestionList;
        keyClick(Qt.Key_L);
        tryVerify(() => list.opened && list.rows.length > 0);
        compare(list.rows[0].kind, "command");
        compare(list.rows[0].label, "lte");
        compare(list.rows[0].help, "");
        const changes = treeSpy.count;
        keyClick(Qt.Key_T);
        keyClick(Qt.Key_E);
        keyClick(Qt.Key_Space);
        verify(!vm().readingCommands);
        wait(800);
        verify(!vm().readingCommands);
        compare(treeSpy.count, changes);
        verify(!list.rows.some(row => row.kind === "command"));
        field.text = "";
        verify(testSupport.useScenario(""));
    }

    // With console/readCommandsOnConnect off `help` waits for the first suggestion.
    function test_learnedLazily() {
        ConsoleSettings.readCommandsOnConnect = false;
        useZephyrShell();
        connectToZephyrShell();
        wait(800);
        compare(treeSpy.count, 0);
        verify(!vm().readingCommands);
        const input = one("shellInput");
        const field = one("commandInput");
        field.forceActiveFocus();
        field.text = "";
        keyClick(Qt.Key_L); // asks the device now
        tryVerify(() => treeSpy.count > 0);
        // The list is refreshed when the tree arrives while the field has focus.
        tryVerify(() => input.suggestionList.opened && input.suggestionList.rows.length > 0
                        && input.suggestionList.rows[0].label === "lte", 5000);
        field.text = "";
        ConsoleSettings.readCommandsOnConnect = true;
        verify(testSupport.useScenario(""));
    }

    // Review F6 and the ADR-0170 key rules: ↑ on the first row does not count as moving the
    // highlight (Enter sends the typed line); Esc with nothing to close is not consumed and Tab then
    // leaves the field; Ctrl+Tab still switches tabs.
    function test_inputKeys() {
        AppViewModel.currentTabViewModel.connection.connectDevice();
        tryCompare(AppViewModel.currentTabViewModel, "state", DeviceTabViewModel.Connected, 10000);
        tryVerify(() => vm().inputEnabled);
        testSupport.setConsoleCommands(0, ["lte", "led"]);
        const input = one("shellInput");
        const field = one("commandInput");
        const list = input.suggestionList;
        field.forceActiveFocus();
        field.text = "";
        keyClick(Qt.Key_L);
        tryVerify(() => list.opened);
        keyClick(Qt.Key_Up); // already on the first row
        compare(list.currentIndex, 0);
        verify(!input.highlightMoved);
        keyClick(Qt.Key_Return); // sends "l"
        compare(field.text, "");
        tryVerify(() => vm().shell.totalLines > 0 && vm().historySearch("l").indexOf("l") >= 0);
        // Esc with nothing to close, then Tab leaves the field.
        verify(field.activeFocus);
        keyClick(Qt.Key_Escape);
        verify(field.activeFocus);
        keyClick(Qt.Key_Tab);
        verify(!field.activeFocus);
        // Tab in the field completes and stays.
        field.forceActiveFocus();
        keyClick(Qt.Key_L);
        keyClick(Qt.Key_T);
        keyClick(Qt.Key_Tab);
        compare(field.text, "lte ");
        verify(field.activeFocus);
        // Ctrl+Tab switches tabs.
        field.text = "";
        AppViewModel.newTab();
        AppViewModel.currentTab = 0;
        field.forceActiveFocus();
        keyClick(Qt.Key_Tab, Qt.ControlModifier);
        compare(AppViewModel.currentTab, 1);
    }

    // K11: the split handle has the 2 px accent focus ring.
    function test_splitHandleFocusRing() {
        addLogLines();
        const handle = one("splitHandle");
        const ring = findAll(handle, "splitHandleFocusRing")[0];
        verify(!ring.visible);
        handle.forceActiveFocus();
        verify(ring.visible);
        compare(ring.border.width, Theme.focusRingWidth);
        compare(ring.border.color, Theme.accent);
    }

    // K9: the input keeps a command that could not be sent.
    function test_unsentCommandStaysInTheInput() {
        addLogLines(); // the split with the input is shown
        const field = one("commandInput");
        verify(!vm().inputEnabled); // no device: nothing is sent
        field.text = "app config show";
        mouseClick(one("sendButton")); // disabled: nothing happens
        compare(field.text, "app config show");
        compare(vm().send("app config show"), false);
        field.text = "";
    }

    // Down in the input keeps the typed text when not walking the history (decision 2026-10-16).
    function test_downKeepsTypedText() {
        AppViewModel.currentTabViewModel.connection.connectDevice();
        tryCompare(AppViewModel.currentTabViewModel, "state", DeviceTabViewModel.Connected, 10000);
        tryVerify(() => vm().inputEnabled);
        const field = one("commandInput");
        field.forceActiveFocus();
        field.text = "app conf";
        keyClick(Qt.Key_Down);
        compare(field.text, "app conf");
        verify(vm().send("version"));
        field.text = "typed";
        keyClick(Qt.Key_Up);
        compare(field.text, "version");
        keyClick(Qt.Key_Down);
        compare(field.text, "typed");
        keyClick(Qt.Key_Down);
        compare(field.text, "typed");
        field.text = "";
    }

    function test_levelChips() {
        addLogLines();
        const log = vm().log;
        mouseClick(one("levelDebug"));
        compare(log.levelMask, 14);
        tryVerify(() => log.visibleLines === 4 && !log.searching);
        mouseClick(one("levelDebug"));
        compare(log.levelMask, 15);
    }

    function test_shellSearch() {
        addLogLines();
        compare(shown("shellSearchBar").length, 0);
        const shellList = shown("consoleList").filter(l => l.model === vm().shell)[0];
        shellList.forceActiveFocus();
        keySequence("Ctrl+F");
        const bar = one("shellSearchBar");
        const field = findAll(bar, "searchField")[0];
        tryVerify(() => field.activeFocus);
        compare(findAll(bar, "searchModeButton")[0].visible, false); // Search only
        keyClick(Qt.Key_V);
        compare(vm().shell.findText, "v");
        tryVerify(() => vm().shell.matchCount === 1);
        // ADR-0495: the shell's bar has the same row rules (no level chips, no ✕).
        waitForRendering(window.contentItem);
        checkLogSearchBarRow(bar, Theme.toolbarHeight);
        keyClick(Qt.Key_Escape);
        compare(shown("shellSearchBar").length, 0);
        compare(vm().shell.findText, "");
    }

    function test_banners() {
        testSupport.addDroppedLines(0, 312);
        const dropped = one("droppedBanner");
        verify(dropped.text.startsWith("312 lines were dropped"), dropped.text);
        mouseClick(findAll(dropped, "bannerDismiss")[0]);
        compare(vm().droppedLines, 0);
        vm().paused = true;
        testSupport.appendConsoleLines(0, 1, 3, "late %1", 2, 0);
        const paused = one("pausedBanner");
        verify(paused.text.indexOf("3") >= 0, paused.text);
        vm().paused = false;
        compare(shown("pausedBanner").length, 0);
    }

    function test_stackedBelow1000() {
        addLogLines();
        window.width = 1280;
        waitForRendering(window.contentItem);
        let shell = rect(one("shellPane"));
        let log = rect(one("logPane"));
        verify(shell.x + shell.w <= log.x, "side by side");
        window.width = 960; // page width < 1000 px
        tryVerify(() => vm().stackedLayout);
        waitForRendering(window.contentItem);
        shell = rect(one("shellPane"));
        log = rect(one("logPane"));
        verify(shell.y + shell.h <= log.y, "stacked, shell on top");
        vm().swapPanes = true;
        waitForRendering(window.contentItem);
        shell = rect(one("shellPane"));
        log = rect(one("logPane"));
        verify(log.y + log.h <= shell.y, "swapped");
        vm().swapPanes = false;
    }

    function test_toolbar960Czech_data() {
        return [{ tag: "960x600-cs", width: 960, height: 600, language: "cs" },
                { tag: "1099x700-cs", width: 1099, height: 700, language: "cs" },
                { tag: "1280x800-cs", width: 1280, height: 800, language: "cs" }];
    }

    function test_toolbar960Czech(data) {
        AppViewModel.setLanguage(data.language);
        window.width = data.width;
        window.height = data.height;
        addLogLines();
        vm().log.filterText = "ctr"; // the filter count text is shown
        testSupport.appendConsoleLines(0, 1, 1, "x", 2, 0);
        waitForRendering(window.contentItem);
        // Plan 0073 (ADR-0485): the device actions in the device bar, the panel actions in the
        // toolbar; each row inside the window and without overlaps; Share never elided.
        const barNames = ["probeChip", "stateText", "shareButton", "resetButton", "reconnectButton",
                          "connectionAction", "advancedButton"];
        const toolNames = ["batchButton", "batchHelpButton", "clearButton", "saveButton",
                           "followButton", "pauseButton", "consoleMore"];
        for (const names of [barNames, toolNames]) {
            const items = names.map(one);
            checkInside(items);
            checkNoOverlap(items);
        }
        const share = one("shareButton");
        verify(share.width >= share.implicitWidth - 0.5, `Share is narrower than its text: ${share.width} < ${share.implicitWidth}`);
        // The bottom bar of the log and the command input stay inside the window.
        checkInside([one("logSearchBar"), one("commandInput"), one("sendButton")]);
        checkInside(findAll(one("logSearchBar"), "levelError").concat(findAll(one("logSearchBar"), "searchField")));

        checkLogSearchBar();
    }

    // The find and the filter scan the lines in slices on later event-loop turns (FindFilterEngine):
    // the match count and "Showing X of Y" change after the scan. A frame rendered before the scan
    // ends lays the row out with the old texts; a label whose width follows its implicit width then
    // grows past its neighbour until the next polish. Measure only after the scan and a new frame.
    function settleLog() {
        tryVerify(() => !vm().log.searching);
        waitForRendering(window.contentItem);
    }

    // The visible items of the log search bar's row and of its field box.
    function logBarItems(bar, names) {
        return names.map(name => findAll(bar, name)[0]).filter(item => item && effectivelyVisible(item));
    }

    // ADR-0379 / ADR-0495: every visible item of the log search bar is inside the bar and inside the
    // row's layout, nothing overlaps, and the field's children stay inside the field box.
    function checkLogSearchBarRow(bar, height) {
        compare(bar.height, height);
        const b = rect(bar);
        const fieldBox = findAll(bar, "searchFieldBox")[0];
        const layout = rect(fieldBox.parent);
        const row = logBarItems(bar, ["searchModeButton", "searchFieldBox", "previousMatch", "nextMatch",
                                      "clearSearch", "levelDebug", "levelHexdump", "clearFilterIcon"]);
        checkInside(row);
        checkNoOverlap(row);
        for (const item of row) {
            const r = rect(item);
            verify(r.y >= b.y && r.y + r.h <= b.y + b.h + 0.5, `${r.name} is outside the bar`);
            verify(r.x >= layout.x - 0.5 && r.x + r.w <= layout.x + layout.w + 0.5,
                   `${r.name} is outside the row: x=${r.x} w=${r.w}, row x=${layout.x} w=${layout.w}`);
        }
        const box = rect(fieldBox);
        const inner = logBarItems(fieldBox, ["searchField", "matchCount", "searchError", "filterCount",
                                             "caseToggle", "regexToggle", "searchOptionsButton"]);
        checkNoOverlap(inner);
        for (const item of inner) {
            const r = rect(item);
            verify(r.x >= box.x - 0.5 && r.x + r.w <= box.x + box.w + 0.5,
                   `${r.name} is outside the field: x=${r.x} w=${r.w}, field x=${box.x} w=${box.w}`);
        }
        // Either Aa / .* or the ⋯ menu (ADR-0495).
        const toggles = logBarItems(fieldBox, ["caseToggle", "regexToggle"]).length;
        const options = logBarItems(fieldBox, ["searchOptionsButton"]).length;
        verify((toggles === 2 && options === 0) || (toggles === 0 && options === 1), `toggles ${toggles}, ⋯ ${options}`);
    }

    // ADR-0379: the log search bar is one row, its height does not change with the filter, in either
    // mode; the widest row (Search with a match count, ↑ ↓ ×, an active filter) too. Expects the log
    // lines and the filter text "ctr" (the count is shown).
    function checkLogSearchBar() {
        const bar = one("logSearchBar");
        const height = bar.height;
        compare(height, Theme.toolbarHeight);
        settleLog();
        verify(effectivelyVisible(findAll(bar, "clearFilterIcon")[0]));
        checkLogSearchBarRow(bar, height);
        mouseClick(findAll(bar, "levelDebug")[0]);
        settleLog();
        checkLogSearchBarRow(bar, height);
        mouseClick(findAll(bar, "filterModeButton")[0]);
        settleLog();
        verify(effectivelyVisible(findAll(bar, "filterCount")[0]));
        checkLogSearchBarRow(bar, height);
        mouseClick(findAll(bar, "levelDebug")[0]);
        vm().log.filterText = "";
        settleLog();
        verify(!effectivelyVisible(findAll(bar, "clearFilterIcon")[0])); // the default filter: no ✕
        checkLogSearchBarRow(bar, height);
        mouseClick(findAll(bar, "searchModeButton")[0]);

        // The widest row: Search mode with a match count, ↑ ↓ ×, and an active filter (✕).
        vm().log.filterText = "ctr";
        vm().log.findText = "upl";
        settleLog();
        verify(effectivelyVisible(findAll(bar, "clearSearch")[0]));
        verify(effectivelyVisible(findAll(bar, "matchCount")[0]));
        checkLogSearchBarRow(bar, height);
        vm().log.findText = "";
    }

    // Plan 0073 S7 (ADR-0495): the log search bar fits in every shipped language.
    function test_logSearchBarLanguages_data() {
        let rows = [];
        for (const language of ["cs", "de", "pl", "sk"]) {
            rows.push({ tag: `960x600-${language}`, width: 960, height: 600, language: language });
            rows.push({ tag: `1099x700-${language}`, width: 1099, height: 700, language: language });
            rows.push({ tag: `1280x800-${language}`, width: 1280, height: 800, language: language });
        }
        return rows;
    }

    function test_logSearchBarLanguages(data) {
        AppViewModel.setLanguage(data.language);
        window.width = data.width;
        window.height = data.height;
        addLogLines();
        vm().log.filterText = "ctr"; // the filter count text is shown
        testSupport.appendConsoleLines(0, 1, 1, "x", 2, 0);
        waitForRendering(window.contentItem);
        checkInside([one("logSearchBar")]);
        checkLogSearchBar();
    }

    // ADR-0495: when the bar is narrow, Aa / .* are checkable items of the ⋯ menu, which is accented
    // while either is on; when it is wide, the toggles are back.
    function test_searchOptionsMenu() {
        addLogLines();
        window.width = 1099;
        window.height = 700;
        vm().log.filterText = "ctr";
        vm().log.findText = "upl";
        waitForRendering(window.contentItem);
        const bar = one("logSearchBar");
        const button = findAll(bar, "searchOptionsButton")[0];
        verify(effectivelyVisible(button), "compact at 1099 px with an active filter");
        verify(!effectivelyVisible(findAll(bar, "caseToggle")[0]));
        verify(!Qt.colorEqual(button.iconColor, Theme.accent));
        const menu = button.data.filter(o => o.objectName === "searchOptionsMenu")[0];
        const choose = itemName => {
            mouseClick(button);
            tryVerify(() => menu.opened);
            const item = menu.contentData.filter(o => o.objectName === itemName)[0];
            waitForRendering(window.contentItem);
            mouseClick(item);
            tryVerify(() => !menu.visible);
        };
        choose("caseMenuItem");
        verify(vm().log.findCase);
        verify(!vm().log.findRegex);
        verify(Qt.colorEqual(button.iconColor, Theme.accent));
        choose("regexMenuItem");
        verify(vm().log.findRegex);
        choose("caseMenuItem");
        verify(!vm().log.findCase);
        verify(Qt.colorEqual(button.iconColor, Theme.accent)); // regex still on
        compare(menu.contentData.filter(o => o.objectName === "regexMenuItem")[0].checked, true);
        // Filter mode: the menu sets the filter's options.
        mouseClick(findAll(bar, "filterModeButton")[0]);
        waitForRendering(window.contentItem);
        verify(effectivelyVisible(button), "compact in Filter mode with the count");
        verify(!Qt.colorEqual(button.iconColor, Theme.accent));
        choose("caseMenuItem");
        verify(vm().log.filterCase);
        verify(!vm().log.findCase);
        // Wide: Aa / .* in the field again, showing the search options.
        mouseClick(findAll(bar, "searchModeButton")[0]);
        window.width = 1600;
        waitForRendering(window.contentItem);
        verify(!effectivelyVisible(button));
        verify(effectivelyVisible(findAll(bar, "regexToggle")[0]));
        verify(findAll(bar, "regexToggle")[0].checked);
        verify(!findAll(bar, "caseToggle")[0].checked);
        vm().log.findRegex = false;
        vm().log.filterCase = false;
        vm().log.findText = "";
    }

    // ADR-0378: side by side, the command input and the log search bar have the same height and top
    // edge; the shell search bar has the same height.
    function test_bottomBarsAligned() {
        addLogLines();
        window.width = 1280;
        waitForRendering(window.contentItem);
        verify(!vm().stackedLayout);
        const input = rect(one("shellInput"));
        const log = rect(one("logSearchBar"));
        compare(input.h, Theme.toolbarHeight);
        compare(log.h, input.h);
        compare(log.y, input.y);
        const field = rect(one("commandInput"));
        const search = rect(findAll(one("logSearchBar"), "searchField")[0]);
        verify(Math.abs(field.y + field.h / 2 - (search.y + search.h / 2)) <= 1, "the fields are centred alike");
        shown("consoleList").filter(l => l.model === vm().shell)[0].forceActiveFocus();
        keySequence("Ctrl+F");
        compare(rect(one("shellSearchBar")).h, input.h);
        keyClick(Qt.Key_Escape);
    }

    // Plan 0063 (ADR-0440): More › Save device information… reads `info show` and `config show`
    // silently, the bar offers Include secrets and Save… (the dialog prefilled with the serial
    // number name in the remembered folder), then the notice with Show in folder and Dismiss.
    function test_saveDeviceInformation() {
        verify(testSupport.useScenario(JSON.stringify({
            libraryVersion: 81000,
            probes: [{ serialNumber: 801000001, product: "Test Probe",
                       rtt: { output: [{ atMs: 0, buffer: 0, text: "uart:~$ booted A\n" }],
                              responses: {
                                  "info show": "firmware name: CHESTER Test QML Info\nfirmware version: v0.0." + Date.now()
                                               + "\nserial number: 2159018267\nclaim token: 0123456789abcdef\n",
                                  "config show": "lrw config appkey 00112233445566778899aabbccddeeff\n" } } }]
        })));
        const marker = testSupport.writeText("device-info-folder.txt", "");
        const folder = marker.substring(0, marker.lastIndexOf("/"));
        verify(testSupport.setSetting("console/deviceInfoFolder", folder));
        try {
            saveDeviceInformationSteps();
        } finally {
            // A failure must not leave this scenario to the tests that follow.
            testSupport.useScenario("");
        }
    }

    function saveDeviceInformationSteps() {
        const console = vm();
        verify(!console.canSaveDeviceInfo); // not connected
        verify(shown("deviceInfoBar").length === 0);
        AppViewModel.currentTabViewModel.connection.connectDevice();
        tryCompare(AppViewModel.currentTabViewModel, "state", DeviceTabViewModel.Connected, 10000);
        tryVerify(() => console.canSaveDeviceInfo, 10000);

        mouseClick(one("consoleMore"));
        const item = findChild(one("consoleMore"), "saveDeviceInfoItem");
        verify(item !== null);
        tryVerify(() => item.visible && item.width > 0 && effectivelyVisible(item), 5000);
        verify(item.enabled);
        compare(item.text, "Save device information…");
        mouseClick(item);
        tryVerify(() => shown("deviceInfoSave").length === 1, 10000);
        verify(!console.deviceInfoReading);
        compare(one("deviceInfoText").text, "The device information was read. Save it to a file.");
        const secrets = one("deviceInfoSecrets");
        verify(!secrets.checked); // never remembered
        // The check box appears where the menu item was. A click there within the double-click
        // interval of the click on the menu item is a double click, which does not toggle it.
        tryVerify(() => !item.menu.visible, 5000);
        tryVerify(() => secrets.width > 0 && secrets.height > 0, 5000);
        wait(Qt.styleHints.mouseDoubleClickInterval + 100);
        mouseClick(secrets);
        tryVerify(() => secrets.checked, 5000);

        const dialog = findChild(one("consoleContent"), "deviceInfoDialog");
        verify(dialog !== null);
        dialog.prepareFor(secrets.checked); // openFor() = prepareFor() + open() (no native dialog here)
        verify(dialog.withSecrets);
        compare(dialog.currentFolder.toString(), console.deviceInfoFolder().toString());
        verify(/\/2159018267_\d{4}-\d\d-\d\d_\d{6}\.txt$/.test(dialog.selectedFile.toString()),
               dialog.selectedFile.toString());
        console.writeDeviceInfo(dialog.selectedFile, dialog.withSecrets);
        tryVerify(() => shown("deviceInfoShowFolder").length === 1, 5000);
        verify(one("deviceInfoText").text.startsWith("Device information saved to "), one("deviceInfoText").text);
        verify(shown("deviceInfoSave").length === 0);
        testSupport.interceptConsoleUrls(0);
        mouseClick(one("deviceInfoShowFolder"));
        compare(testSupport.openedUrls().length, 1);
        compare(testSupport.openedUrls()[0], console.deviceInfoFolder().toString());
        mouseClick(one("deviceInfoDismiss"));
        tryVerify(() => shown("deviceInfoBar").length === 0, 5000);
    }

    // Plan 0028 (ADR-0201): Save view opens in the remembered folder (else Documents) with a
    // prefilled name; (ADR-0203) the Batch tooltip explains it within 360 px; the info button opens
    // the documentation.
    function test_saveViewDialogIsPrefilled() {
        const console = vm();
        const name = console.saveViewFileName(1);
        verify(/^chester-app-\d{8}-\d{6}-log\.txt$/.test(name), name);
        verify(/-shell\.txt$/.test(console.saveViewFileName(0)));
        verify(console.saveViewFolder().toString().startsWith("file://"));
        const dialog = findChild(one("consoleContent"), "saveViewDialog");
        verify(dialog !== null);
        dialog.prepareFor(0); // openFor() = prepareFor() + open() (a native dialog is not opened here)
        compare(dialog.currentFolder.toString(), console.saveViewFolder().toString());
        verify(/\/chester-app-\d{8}-\d{6}-shell\.txt$/.test(dialog.selectedFile.toString()), dialog.selectedFile.toString());
        compare(dialog.channel, 0);
    }

    function test_batchTooltipAndDocs() {
        AppViewModel.setLanguage("en");
        window.width = 1280;
        window.height = 800;
        const batch = one("batchButton");
        verify(batch.description.indexOf("200 ms") >= 0, batch.description);
        verify(batch.description.indexOf("10,000") >= 0, batch.description);
        verify(batch.description.indexOf("4,096") >= 0, batch.description);
        compare(batch.Accessible.description, batch.description);
        verify(batch.toolTip.text.indexOf("Batch") === 0, batch.toolTip.text);
        verify(batch.toolTip.text.indexOf("\n" + batch.description) > 0, batch.toolTip.text);
        batch.toolTip.visible = true;
        tryVerify(() => batch.toolTip.opened);
        verify(batch.toolTip.contentItem.width <= 360.5, `tooltip content width ${batch.toolTip.contentItem.width}`);
        batch.toolTip.visible = false;
        testSupport.interceptConsoleUrls(0);
        const info = one("batchHelpButton");
        verify(info !== null);
        mouseClick(info);
        tryCompare(testSupport.openedUrls(), "length", 1);
        // Plan 0037: GitHub docs in the language in use (not the "system" setting).
        verify(testSupport.openedUrls()[0].startsWith("https://github.com/hardwario/monitor/blob/"),
               testSupport.openedUrls()[0]);
        verify(testSupport.openedUrls()[0].endsWith("/docs/en/console.md#batch-files"), testSupport.openedUrls()[0]);
        AppViewModel.setLanguage("cs");
        try {
            mouseClick(one("batchHelpButton"));
            tryCompare(testSupport.openedUrls(), "length", 2);
            verify(testSupport.openedUrls()[1].endsWith("/docs/cs/console.md#batch-files"), testSupport.openedUrls()[1]);
        } finally {
            AppViewModel.setLanguage("en");
        }
    }

    // Plan 0073 C1, C2 (ADR-0485): Share (primary), Reset ▾ and Reconnect are in the device bar,
    // not in the console toolbar, also on the Flash page; Reset is disabled while an operation runs
    // (R4); the toolbar shows labels while they fit its own width.
    function test_deviceActionsInTheDeviceBar() {
        const actions = one("deviceActions");
        const toolbar = one("consoleToolbar");
        for (const name of ["shareButton", "resetButton", "reconnectButton"]) {
            compare(findAll(actions, name).length, 1, name);
            compare(findAll(toolbar, name).length, 0, name);
        }
        const share = one("shareButton");
        compare(share.kind, "primary");
        compare(share.text, "Share with support…");
        verify(one("resetButton").enabled);

        // R4: not while another page runs an operation.
        testSupport.setAiBusy(0, true);
        tryVerify(() => !one("resetButton").enabled);
        verify(!one("reconnectButton").enabled);
        testSupport.setAiBusy(0, false);
        tryVerify(() => one("resetButton").enabled);

        // Visible on every page of the tab.
        AppViewModel.showPage("flash");
        tryVerify(() => shown("consoleToolbar").length === 0, 5000);
        one("shareButton");
        one("resetButton");
        one("reconnectButton");
        AppViewModel.showPage("console");
        tryVerify(() => shown("consoleToolbar").length === 1, 5000);

        // The toolbar's labels follow its own width, not the window's (labels at 1099 px).
        window.width = 1099;
        waitForRendering(window.contentItem);
        verify(AppViewModel.railCompact);
        compare(one("batchButton").display, AbstractButton.TextBesideIcon);
        compare(one("resetButton").display, AbstractButton.IconOnly); // the device bar is compact
        compare(one("shareButton").display, AbstractButton.TextBesideIcon);
    }

    function test_settingsSection() {
        const component = Qt.createComponent("HardwarioMonitor", "ConsoleSection");
        compare(component.status, Component.Ready, component.errorString());
        const section = component.createObject(window.contentItem);
        verify(section !== null);
        const timestamps = findAll(section, "consoleTimestamps")[0];
        compare(timestamps.checked, ConsoleSettings.showTimestamps);
        ConsoleSettings.showTimestamps = !ConsoleSettings.showTimestamps;
        compare(timestamps.checked, ConsoleSettings.showTimestamps);
        ConsoleSettings.showTimestamps = false;
        verify(findAll(section, "consoleRetention")[0].text.indexOf("50") >= 0);
        section.destroy();
    }

    name: "Console"
    when: windowShown
}
