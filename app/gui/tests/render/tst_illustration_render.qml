// The wizard illustration with a 3D model (plan/features/0074 phase 2, S4): a CHESTER-M slot shows
// ModelView instead of its picture from the first frame on, the labels follow the model, the row
// under the frame has "Drag to rotate" (hidden after the first drag) and Reset view (restores the
// step's pose), the model view takes keyboard focus; a slot without a model, and a slot whose model
// cannot be loaded ("test-model-missing", a test-only view file), show their picture. Needs a
// hardware graphics API: registered only with HWIO_GUI_RENDER_TESTS=ON (the CI job running X11 under
// xvfb with Mesa llvmpipe); skipped on the software backend, or failed there when
// HWIO_TEST_REQUIRE_RHI=1.
import QtQuick
import QtTest
import HardwarioMonitor

TestCase {
    id: testCase

    name: "IllustrationRender"
    when: windowShown
    visible: true // a TestCase is invisible by default; the views need input and drawing
    width: 480
    height: 330

    Component {
        id: illustrationComponent

        Illustration {
            width: 480
            height: implicitHeight
        }
    }

    Component {
        id: spyComponent

        SignalSpy {}
    }

    function hardwareApi() {
        return GraphicsInfo.api === GraphicsInfo.OpenGL || GraphicsInfo.api === GraphicsInfo.Vulkan
            || GraphicsInfo.api === GraphicsInfo.Metal || GraphicsInfo.api === GraphicsInfo.Direct3D11
            || GraphicsInfo.api === GraphicsInfo.Direct3D12;
    }

    // Every test first: skip() in initTestCase() would not skip the other tests.
    function requireHardwareApi() {
        if (hardwareApi())
            return;
        if (testSupport.requireHardwareRendering)
            fail("Qt Quick runs without a hardware graphics API (GraphicsInfo.api " + GraphicsInfo.api
                 + "); HWIO_TEST_REQUIRE_RHI=1");
        skip("no hardware graphics API (GraphicsInfo.api " + GraphicsInfo.api + ")");
    }

    // A plain copy of the model view's label positions.
    function positions(view) {
        const result = [];
        for (let i = 0; i < view.labelPositions.length; ++i)
            result.push({ x: view.labelPositions[i].x, y: view.labelPositions[i].y });
        return result;
    }

    function create(slot) {
        const item = createTemporaryObject(illustrationComponent, testCase, { slot: slot });
        verify(item);
        return item;
    }

    function test_showsTheModelWithLabelsAndControls() {
        requireHardwareApi();
        const item = create("chester-app-cable");
        // Synchronously: the model, not the picture (no frame with the picture first).
        verify(item.hasModel);
        verify(item.modelShown);
        const view = findChild(item, "illustrationModel");
        verify(view !== null);
        verify(view.visible);
        verify(!findChild(item, "illustrationImage").visible);
        const failed = createTemporaryObject(spyComponent, testCase, { target: view, signalName: "failed" });
        waitForRendering(item, 2000);
        wait(100);
        compare(failed.count, 0, "failed() on a hardware graphics API");
        verify(item.modelShown);
        // The row under the 16:9 frame.
        verify(findChild(item, "illustrationModelControls").visible);
        verify(item.controlsHeight > 0);
        compare(item.implicitHeight, 270 + item.controlsHeight);
        compare(findChild(item, "illustrationFrame").height, 270);
        compare(findChild(item, "illustrationResetView").text, "Reset view");
        compare(findChild(item, "illustrationDragHint").text, "Drag to rotate");
        // The labels follow their 3D anchors, in the frame, with their texts; the step's connector
        // in the accent colour.
        const expected = { "board": "CHESTER", "app": "APP", "red-wire": "Red wire", "connect-here": "Connect here" };
        for (const id in expected) {
            const box = findChild(item, "illustrationModelLabel_" + id);
            verify(box !== null, id);
            verify(box.visible, id);
            compare(box.text, expected[id]);
            const centre = box.mapToItem(view, box.width / 2, box.height / 2);
            verify(centre.x >= 0 && centre.x <= view.width && centre.y >= 0 && centre.y <= view.height,
                   id + " at " + centre.x + ", " + centre.y);
            compare(findChild(box, "illustrationLabelText").color, id === "app" || id === "connect-here" ? Theme.accent : Theme.textMuted);
        }
        // The picture's labels are hidden with the picture.
        verify(!findChild(item, "illustrationLabel_app").visible);
    }

    function test_dragHidesTheHintAndResetViewRestores() {
        requireHardwareApi();
        const item = create("chester-lte-cable");
        const view = findChild(item, "illustrationModel");
        const hint = findChild(item, "illustrationDragHint");
        const initial = positions(view);
        verify(initial.length > 0);
        compare(hint.visible, AppViewModel.globalWizard.modelHintVisible);
        mouseDrag(view, view.width / 2, view.height / 2, 80, 30);
        tryCompare(AppViewModel.globalWizard, "modelHintVisible", false);
        // Focus by the mouse: no focus ring.
        verify(view.activeFocus);
        verify(!findChild(item, "illustrationModelFocusRing").visible);
        verify(!hint.visible);
        // The row stays (Reset view), so the frame does not jump.
        verify(findChild(item, "illustrationModelControls").visible);
        verify(JSON.stringify(positions(view)) !== JSON.stringify(initial), "dragging did not move the labels");
        mouseClick(findChild(item, "illustrationResetView"));
        compare(JSON.stringify(positions(view)), JSON.stringify(initial));
    }

    function test_keyboard() {
        requireHardwareApi();
        const item = create("chester-lrw-cable");
        const view = findChild(item, "illustrationModel");
        const initial = positions(view);
        view.forceActiveFocus(Qt.TabFocusReason);
        verify(view.activeFocus);
        verify(findChild(item, "illustrationModelFocusRing").visible);
        compare(view.Accessible.role, Accessible.Graphic);
        keyClick(Qt.Key_Left);
        verify(JSON.stringify(positions(view)) !== JSON.stringify(initial), "the arrow key did not rotate");
        // Tab goes on to Reset view; Space presses it.
        keyClick(Qt.Key_Tab);
        verify(findChild(item, "illustrationResetView").activeFocus);
        keyClick(Qt.Key_Space);
        compare(JSON.stringify(positions(view)), JSON.stringify(initial));
    }

    function test_slotsWithoutAModelOrWithABrokenOneShowThePicture() {
        requireHardwareApi();
        const item = create("chester-app-cable");
        verify(item.modelShown);
        // A step without a model: the model view is released, the picture is shown.
        item.slot = "jlink-usb";
        verify(!item.modelShown);
        tryVerify(() => findChild(item, "illustrationModel") === null);
        verify(findChild(item, "illustrationImage").visible);
        compare(item.controlsHeight, 0);
        // Back to a model slot: a new model view (no failed() from the released one).
        item.slot = "chester-power";
        verify(item.modelShown);
        wait(50);
        verify(!item.modelFailed);
        verify(item.modelShown);
        // A view file whose model is missing: the picture from the start, then no model view.
        const broken = create("test-model-missing");
        verify(broken.hasModel);
        verify(!broken.modelShown);
        verify(findChild(broken, "illustrationImage").visible);
        tryCompare(broken, "modelFailed", true);
        tryVerify(() => findChild(broken, "illustrationModel") === null);
        verify(findChild(broken, "illustrationImage").visible);
    }
}
