// ModelView, the wizard 3D model item (plan/features/0074 phase 2, S3): the QML API. Runs with
// QT_QUICK_BACKEND=software (tests/CMakeLists.txt), where the item never draws: failed() must come
// (plan 0074 "Backend check"), while the label positions are still computed on the GUI thread.
// Drawing is tested by render/tst_model_view_render.qml in the xvfb + llvmpipe CI job.
import QtQuick
import QtTest
import HardwarioMonitor

TestCase {
    id: testCase

    name: "ModelView"
    when: windowShown
    visible: true // a TestCase is invisible by default; the views need input and drawing
    width: 480
    height: 270

    Component {
        id: viewComponent

        ModelView {
            width: 480
            height: 270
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
        mouseWheel(view, 240, 135, 0, 120);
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
}
