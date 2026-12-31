// ModelView render errors (plan/features/0074 phase 2; review of PR 32): the render path runs on QRhi's
// Null backend (QSG_RHI_BACKEND=null, tests/CMakeLists.txt: every call succeeds, nothing is drawn,
// no GPU needed) and testSupport.setRenderFault() makes one step fail. Every error must reach the
// item without another item update, also for later slots, and the illustration then shows its
// picture. With HWIO_GUI_RENDER_TESTS=ON it also runs on OpenGL.
import QtQuick
import QtTest
import HardwarioMonitor

TestCase {
    id: testCase

    name: "ModelViewFaults"
    when: windowShown
    visible: true
    width: 480
    height: 330

    Component {
        id: viewComponent

        ModelView {
            width: 480
            height: 270
        }
    }

    Component {
        id: illustrationComponent

        Illustration {
            width: 480
            height: implicitHeight
        }
    }

    Component {
        id: spyComponent

        SignalSpy {
            signalName: "failed"
        }
    }

    function init() {
        verify(GraphicsInfo.api !== GraphicsInfo.Software, "Qt Quick runs on the software backend");
        testSupport.setRenderFault("");
    }

    function cleanup() {
        testSupport.resetRenderFault();
    }

    function faults() {
        return [{ tag: "base" }, { tag: "pipeline" }, { tag: "mesh" }, { tag: "texture" }];
    }

    function test_noFault() {
        const view = createTemporaryObject(viewComponent, testCase, { slot: "chester-app-cable" });
        const spy = createTemporaryObject(spyComponent, testCase, { target: view });
        wait(200);
        compare(spy.count, 0);
        verify(view.drawable);
    }

    function test_errorReachesTheItem_data() {
        return faults();
    }

    // Nothing touches the item after its creation: only the renderer can bring failed() about.
    function test_errorReachesTheItem(data) {
        testSupport.setRenderFault(data.tag);
        const view = createTemporaryObject(viewComponent, testCase, { slot: "chester-app-cable" });
        const spy = createTemporaryObject(spyComponent, testCase, { target: view });
        verify(view.drawable);
        spy.wait(2000);
        compare(spy.count, 1);
        verify(!view.drawable);
        // Updates and resizes after the error (initialize() runs again): no crash, no second signal.
        for (let i = 1; i <= 5; ++i) {
            view.width = 480 - 20 * i;
            wait(20);
        }
        compare(spy.count, 1);
    }

    function test_laterSlotsFailToo_data() {
        return faults();
    }

    function test_laterSlotsFailToo(data) {
        testSupport.setRenderFault(data.tag);
        const view = createTemporaryObject(viewComponent, testCase, { slot: "chester-app-cable" });
        const spy = createTemporaryObject(spyComponent, testCase, { target: view });
        spy.wait(2000);
        compare(spy.count, 1);
        view.slot = "chester-lte-cable"; // the same model
        verify(!view.drawable); // known at once: a caller never shows an empty frame
        tryCompare(spy, "count", 2);
        // Another model ("test-model-missing" drops this one, then it is loaded again).
        view.slot = "test-model-missing";
        tryCompare(spy, "count", 3);
        testSupport.setRenderFault("");
        view.slot = "chester-power";
        if (data.tag === "base" || data.tag === "pipeline") {
            // Permanent: this renderer cannot draw any model.
            verify(!view.drawable);
            tryCompare(spy, "count", 4);
        } else {
            // Only the old model was concerned.
            verify(view.drawable);
            wait(200);
            compare(spy.count, 3);
            verify(view.drawable);
        }
    }

    function test_illustrationFallsBack_data() {
        return faults();
    }

    function test_illustrationFallsBack(data) {
        testSupport.setRenderFault(data.tag);
        const item = createTemporaryObject(illustrationComponent, testCase, { slot: "chester-app-cable" });
        verify(item.modelShown);
        tryCompare(item, "modelFailed", true, 2000);
        verify(!item.modelShown);
        verify(findChild(item, "illustrationImage").visible);
        tryVerify(() => findChild(item, "illustrationModel") === null);
    }

    // The item is destroyed while an error may be on its way.
    function test_destroyedMeanwhile() {
        testSupport.setRenderFault("mesh");
        for (let i = 0; i < 20; ++i) {
            const view = viewComponent.createObject(testCase, { slot: "chester-app-cable" });
            wait(i);
            view.destroy();
        }
        wait(50);
    }
}
