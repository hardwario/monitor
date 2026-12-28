// ModelView, the wizard 3D model item (plan/features/0074 phase 2, S3): the QML API. Runs with
// QT_QUICK_BACKEND=software (tests/CMakeLists.txt), where the item never draws: failed() must come
// (plan 0074 "Backend check"), while the label positions are still computed on the GUI thread.
// Drawing is tested by render/tst_model_view_render.qml in the xvfb + llvmpipe CI job.
import QtQuick
import QtQuick.Layouts
import QtTest
import HardwarioMonitor

TestCase {
    id: testCase

    name: "ModelView"
    when: windowShown
    visible: true // a TestCase is invisible by default; the views need input and drawing
    width: 640
    height: 480

    Component {
        id: viewComponent

        ModelView {
            width: 480
            height: 270
        }
    }

    // The wizard's surroundings: a ViewFrame whose content is taller than the view.
    Component {
        id: pageComponent

        ViewFrame {
            property alias view: pageView

            width: 640
            height: 480
            title: "Page"

            ModelView {
                id: pageView

                Layout.preferredWidth: 480
                Layout.preferredHeight: 270
                slot: "chester-app-cable"
            }

            Item {
                Layout.preferredHeight: 1200
            }
        }
    }

    Component {
        id: spyComponent

        SignalSpy {}
    }

    function createView(properties) {
        const view = createTemporaryObject(viewComponent, testCase, properties || {});
        verify(view);
        return view;
    }

    function failedSpy(view) {
        return createTemporaryObject(spyComponent, testCase, { target: view, signalName: "failed" });
    }

    // A plain copy: a list property read from QML is a live reference to the property.
    function label(view, id) {
        const labels = view.labelPositions;
        for (let i = 0; i < labels.length; ++i) {
            if (labels[i].id === id)
                return { id: labels[i].id, x: labels[i].x, y: labels[i].y, visible: labels[i].visible };
        }
        return null;
    }

    function test_00_softwareBackend() {
        // The environment of this test file (tests/CMakeLists.txt).
        compare(GraphicsInfo.api, GraphicsInfo.Software);
    }

    function test_registersWithDefaults() {
        const view = createView();
        compare(view.slot, "");
        compare(view.dark, false);
        compare(view.labelPositions.length, 0);
        verify(view.highlightColor.a > 0);
    }

    function test_propertiesNotify() {
        const view = createView();
        const dark = createTemporaryObject(spyComponent, testCase, { target: view, signalName: "darkChanged" });
        const color = createTemporaryObject(spyComponent, testCase,
                                            { target: view, signalName: "highlightColorChanged" });
        const slot = createTemporaryObject(spyComponent, testCase, { target: view, signalName: "slotChanged" });
        view.dark = true;
        view.dark = true;
        compare(dark.count, 1);
        view.highlightColor = "#ff00ff";
        compare(color.count, 1);
        compare(view.highlightColor, Qt.color("#ff00ff"));
        view.slot = "chester-app-cable";
        compare(slot.count, 1);
        compare(view.slot, "chester-app-cable");
    }

    function test_failedOnSoftwareBackend() {
        const view = createView({ slot: "chester-app-cable" });
        // Plan 0074 S4: not drawable, known before failed() arrives (no empty frame in a caller).
        compare(view.drawable, false);
        const spy = failedSpy(view);
        spy.wait(2000);
        compare(spy.count, 1);
        compare(view.drawable, false);
        // At most once per slot.
        wait(50);
        compare(spy.count, 1);
    }

    function test_failedForAnUnknownSlot() {
        const view = createView();
        const spy = failedSpy(view);
        view.slot = "no-such-slot";
        spy.wait(2000);
        compare(spy.count, 1);
        compare(view.labelPositions.length, 0);
        // A slot name that is not a plain id is never looked up.
        view.slot = "../models/chester-m";
        tryCompare(spy, "count", 2);
    }

    function test_labelPositions() {
        const view = createView({ slot: "chester-app-cable" });
        const labels = view.labelPositions;
        compare(labels.length, 4);
        for (const id of ["board", "app", "connect-here", "red-wire"]) {
            const entry = label(view, id);
            verify(entry !== null, id);
            verify(entry.visible, id);
            verify(entry.x >= 0 && entry.x <= view.width, id + " x " + entry.x);
            verify(entry.y >= 0 && entry.y <= view.height, id + " y " + entry.y);
        }
        // Positions follow the item size.
        const before = label(view, "app");
        view.width = 240;
        view.height = 135;
        const after = label(view, "app");
        verify(Math.abs(after.x - before.x / 2) < 1, after.x + " vs " + before.x);
        verify(Math.abs(after.y - before.y / 2) < 1, after.y + " vs " + before.y);
    }

    function test_dragRotatesAndResetViewRestores() {
        const view = createView({ slot: "chester-app-cable" });
        const before = label(view, "app");
        mouseDrag(view, 240, 135, 60, 0);
        const rotated = label(view, "app");
        verify(Math.abs(rotated.x - before.x) > 1 || Math.abs(rotated.y - before.y) > 1);
        view.resetView();
        const reset = label(view, "app");
        compare(reset.x, before.x);
        compare(reset.y, before.y);
    }

    function test_keysAndWheelZoom() {
        const view = createView({ slot: "chester-app-cable" });
        view.forceActiveFocus();
        const before = label(view, "board");
        keyClick(Qt.Key_Left);
        const turned = label(view, "board");
        verify(Math.abs(turned.x - before.x) > 1 || Math.abs(turned.y - before.y) > 1);
        view.resetView();
        mouseWheel(view, 240, 135, 0, 120); // the arrow key was the user acting on the model
        const zoomed = label(view, "board");
        // Closer: the anchor moves away from the centre.
        verify(Math.hypot(zoomed.x - 240, zoomed.y - 135) > Math.hypot(before.x - 240, before.y - 135));
        mouseDoubleClickSequence(view, 240, 135);
        const reset = label(view, "board");
        compare(reset.x, before.x);
        compare(reset.y, before.y);
    }

    function test_nextSlotOfTheSameDevice() {
        const view = createView({ slot: "chester-app-cable" });
        const spy = failedSpy(view);
        spy.wait(2000);
        view.slot = "chester-lte-cable";
        // Another slot: failed() again (software backend), the labels are the new slot's.
        tryCompare(spy, "count", 2);
        verify(label(view, "lte") !== null);
        tryVerify(() => label(view, "lte").visible);
    }

    function createPage() {
        const page = createTemporaryObject(pageComponent, testCase);
        verify(page);
        tryVerify(() => page.overflows);
        tryCompare(page.view, "width", 480);
        return page;
    }

    // How far the "board" label is from the centre of the view: grows when the camera comes closer.
    function spread(view) {
        const board = label(view, "board");
        return Math.hypot(board.x - view.width / 2, board.y - view.height / 2);
    }

    function wheel(view, delta, modifiers) {
        mouseWheel(view, 240, 135, 0, delta, Qt.NoButton, modifiers || Qt.NoModifier);
    }

    // ADR-0504: the wheel over a model the user has not touched scrolls the page.
    function test_wheelScrollsThePage() {
        const page = createPage();
        const initial = spread(page.view);
        wheel(page.view, -120);
        tryVerify(() => page.flickable.contentY > 0);
        compare(spread(page.view), initial);
    }

    function test_wheelWithCtrlZooms() {
        const page = createPage();
        const initial = spread(page.view);
        wheel(page.view, 120, Qt.ControlModifier);
        verify(spread(page.view) > initial);
        // Also at the limit: Ctrl + wheel never scrolls the page.
        for (let i = 0; i < 40; ++i)
            wheel(page.view, -120, Qt.ControlModifier);
        wait(50);
        compare(page.flickable.contentY, 0);
    }

    function test_wheelZoomsAfterTheUserActed_data() {
        return [
            { tag: "click", act: view => mouseClick(view, 240, 135) },
            { tag: "drag", act: view => mouseDrag(view, 240, 135, 40, 0) },
            { tag: "touch", act: view => touchDrag(view, 240, 135, 40, 0) },
            { tag: "tab", act: view => view.forceActiveFocus(Qt.TabFocusReason) },
            { tag: "key", act: view => { view.forceActiveFocus(); keyClick(Qt.Key_Left); } }
        ];
    }

    function test_wheelZoomsAfterTheUserActed(data) {
        const page = createPage();
        data.act(page.view);
        const initial = spread(page.view);
        wheel(page.view, 120);
        verify(spread(page.view) > initial);
        wait(50);
        compare(page.flickable.contentY, 0);
        // At the far limit the page scrolls; back towards the model it zooms again.
        let previous = 0;
        for (let i = 0; i < 40 && spread(page.view) !== previous; ++i) {
            previous = spread(page.view);
            compare(page.flickable.contentY, 0);
            wheel(page.view, -120);
        }
        compare(spread(page.view), previous);
        tryVerify(() => page.flickable.contentY > 0); // the scroll is animated
        // The focus moves on: the wheel scrolls again.
        page.focusTitle();
        const left = spread(page.view);
        wheel(page.view, 120);
        compare(spread(page.view), left);
    }

    // The program moving the focus to the model is not the user acting on it.
    function test_programmaticFocusDoesNotZoom() {
        const page = createPage();
        page.view.forceActiveFocus();
        verify(page.view.activeFocus);
        const initial = spread(page.view);
        wheel(page.view, -120);
        tryVerify(() => page.flickable.contentY > 0);
        compare(spread(page.view), initial);
    }

    function touchDrag(view, x, y, dx, dy) {
        const touch = touchEvent(view);
        touch.press(1, view, x, y).commit();
        for (let i = 1; i <= 10; ++i)
            touch.move(1, view, x + dx * i / 10, y + dy * i / 10).commit();
        touch.release(1, view, x + dx, y + dy).commit();
    }

    // The Flickable around the model takes over neither a mouse nor a one-finger drag, whatever its
    // direction: a drag there and back ends where it
    // began only if every step arrived.
    function test_dragIsNotStolen_data() {
        return [{ tag: "mouse", touch: false }, { tag: "touch", touch: true }];
    }

    function test_dragIsNotStolen(data) {
        const page = createPage();
        const view = page.view;
        const initial = label(view, "board");
        const touch = touchEvent(view);
        const at = (type, y) => {
            if (data.touch)
                touch[type](1, view, 240, y).commit();
            else
                ({ press: mousePress, move: mouseMove, release: mouseRelease })[type](view, 240, y);
        };
        at("press", 200);
        verify(testSupport.keepsGrab(view));
        for (let y = 190; y >= 130; y -= 10)
            at("move", y);
        tryVerify(() => Math.abs(label(view, "board").y - initial.y) > 5);
        for (let y = 140; y <= 200; y += 10)
            at("move", y);
        at("release", 200);
        verify(!testSupport.keepsGrab(view));
        const back = label(view, "board");
        fuzzyCompare(back.x, initial.x, 0.1);
        fuzzyCompare(back.y, initial.y, 0.1);
        wait(50);
        compare(page.flickable.contentY, 0);
        // Beside the model the page still scrolls with a finger.
        if (data.touch) {
            touchDrag(page, 10, 300, 0, -100);
            tryVerify(() => page.flickable.contentY > 0);
        }
    }

    function test_touchPinchZooms() {
        const page = createPage();
        const view = page.view;
        const initial = spread(view);
        const touch = touchEvent(view);
        // The second finger lands while the first one is down (it holds the grab).
        touch.press(1, view, 200, 135).commit();
        touch.stationary(1).press(2, view, 280, 135).commit();
        for (let i = 1; i <= 10; ++i)
            touch.move(1, view, 200 - 4 * i, 135).move(2, view, 280 + 4 * i, 135).commit();
        // Qt Quick holds the last touch move back until the next frame.
        tryVerify(() => spread(view) > 1.5 * initial);
        for (let i = 9; i >= 0; --i)
            touch.move(1, view, 200 - 4 * i, 135).move(2, view, 280 + 4 * i, 135).commit();
        tryVerify(() => Math.abs(spread(view) - initial) < 0.1);
        // The finger left after a pinch does not turn the model.
        touch.stationary(1).release(2, view, 280, 135).commit();
        touch.move(1, view, 240, 160).commit();
        touch.release(1, view, 240, 160).commit();
        fuzzyCompare(spread(view), initial, 0.1);
        compare(page.flickable.contentY, 0);
        verify(!testSupport.keepsGrab(view));
        // The next drag turns it again.
        const before = label(view, "board");
        touchDrag(view, 240, 135, 60, 0);
        verify(Math.abs(label(view, "board").x - before.x) > 1);
    }

    function test_doubleTapResets() {
        const view = createView({ slot: "chester-app-cable" });
        const initial = label(view, "board");
        touchDrag(view, 240, 135, 60, 20);
        verify(Math.abs(label(view, "board").x - initial.x) > 1);
        const touch = touchEvent(view);
        const turned = label(view, "board");
        touch.press(1, view, 240, 135).commit();
        touch.release(1, view, 240, 135).commit();
        compare(label(view, "board").x, turned.x); // one tap does nothing
        touch.press(1, view, 242, 136).commit();
        touch.release(1, view, 242, 136).commit();
        compare(label(view, "board").x, initial.x);
        compare(label(view, "board").y, initial.y);
    }

    function test_touchpadPinchZooms() {
        const page = createPage();
        const initial = spread(page.view);
        testSupport.touchpadPinch(page.view, 240, 135, 0.25);
        const closer = spread(page.view);
        verify(closer > initial, closer + " vs " + initial);
        testSupport.touchpadPinch(page.view, 240, 135, -0.2); // 1.25 * 0.8 = 1
        fuzzyCompare(spread(page.view), initial, 0.1);
        compare(page.flickable.contentY, 0);
    }

    // A drag whose grab is taken away has ended: moving the mouse no longer turns the model.
    function test_lostGrabEndsTheDrag() {
        const view = createView({ slot: "chester-app-cable" });
        mousePress(view, 240, 135);
        mouseMove(view, 260, 135);
        const turned = label(view, "board");
        testSupport.ungrabAndMove(view, 340, 135);
        compare(label(view, "board").x, turned.x);
        verify(!testSupport.keepsGrab(view));
        mouseRelease(view, 340, 135);
        // Touch: hiding the item cancels its touch points.
        const touch = touchEvent(view);
        touch.press(1, view, 240, 135).commit();
        verify(testSupport.keepsGrab(view));
        view.visible = false;
        verify(!testSupport.keepsGrab(view));
        view.visible = true;
        touch.release(1, view, 240, 135).commit();
        const before = label(view, "board");
        touchDrag(view, 240, 135, 60, 0);
        verify(Math.abs(label(view, "board").x - before.x) > 1);
    }
}
