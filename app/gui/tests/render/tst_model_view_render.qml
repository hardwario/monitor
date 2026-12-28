// ModelView drawing (plan/features/0074 phase 2, S3): a window grab shows the model (the item's
// area is not plain background, the highlighted connector is in the highlight colour), dragging
// changes the picture and resetView() restores it. Needs a hardware graphics API: registered only
// with HWIO_GUI_RENDER_TESTS=ON (the CI job running X11 under xvfb with Mesa llvmpipe); skipped on
// the software backend, or failed there when HWIO_TEST_REQUIRE_RHI=1.
import QtQuick
import QtTest
import HardwarioMonitor

TestCase {
    id: testCase

    name: "ModelViewRender"
    when: windowShown
    visible: true // a TestCase is invisible by default; the views need input and drawing
    width: 480
    height: 270

    readonly property color background: "#204060"
    readonly property color highlight: "#ff00ff"

    Component {
        id: frameComponent

        Rectangle {
            property alias view: modelView

            width: 480
            height: 270
            color: testCase.background

            ModelView {
                id: modelView

                anchors.fill: parent
                slot: "chester-app-cable"
                highlightColor: testCase.highlight
            }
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

    function near(a, b, tolerance) {
        return Math.abs(a.r - b.r) <= tolerance && Math.abs(a.g - b.g) <= tolerance
            && Math.abs(a.b - b.b) <= tolerance;
    }

    // Pixels of a 4 px grid that differ from the background, and those in the (lit) highlight
    // colour: magenta, whatever the shading.
    function countPixels(image) {
        let model = 0;
        let highlighted = 0;
        let total = 0;
        for (let y = 2; y < image.height; y += 4) {
            for (let x = 2; x < image.width; x += 4) {
                const pixel = image.pixel(x, y);
                ++total;
                if (!near(pixel, testCase.background, 0.06))
                    ++model;
                if (pixel.r > 0.35 && pixel.b > 0.35 && pixel.g < 0.6 * Math.min(pixel.r, pixel.b))
                    ++highlighted;
            }
        }
        return { model: model, highlighted: highlighted, total: total };
    }

    function differingPixels(a, b) {
        let count = 0;
        for (let y = 2; y < a.height; y += 4) {
            for (let x = 2; x < a.width; x += 4) {
                if (!near(a.pixel(x, y), b.pixel(x, y), 0.02))
                    ++count;
            }
        }
        return count;
    }

    function settledGrab(item) {
        // QQuickRhiItem renders asynchronously: grab until two frames agree.
        let previous = null;
        for (let i = 0; i < 20; ++i) {
            waitForRendering(item, 500);
            wait(50);
            const image = grabImage(item);
            if (previous !== null && differingPixels(previous, image) === 0)
                return image;
            previous = image;
        }
        return previous;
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

    function test_drawsTheModel() {
        requireHardwareApi();
        const frame = createTemporaryObject(frameComponent, testCase);
        const spy = createTemporaryObject(spyComponent, testCase, { target: frame.view, signalName: "failed" });
        const image = settledGrab(frame);
        compare(spy.count, 0, "failed() on a hardware graphics API");
        const pixels = countPixels(image);
        verify(pixels.model > pixels.total / 10, "model pixels: " + pixels.model + " of " + pixels.total);
        verify(pixels.highlighted > 0, "no pixel in the highlight colour");
    }

    // The centre of the pixels in the highlight colour, in the item's coordinates.
    function highlightCentroid(item, image) {
        let x = 0;
        let y = 0;
        let count = 0;
        for (let py = 0; py < image.height; py += 2) {
            for (let px = 0; px < image.width; px += 2) {
                const pixel = image.pixel(px, py);
                if (pixel.r > 0.35 && pixel.b > 0.35 && pixel.g < 0.6 * Math.min(pixel.r, pixel.b)) {
                    x += px;
                    y += py;
                    ++count;
                }
            }
        }
        verify(count > 0, "no pixel in the highlight colour");
        return Qt.point(x / count * item.width / image.width, y / count * item.height / image.height);
    }

    // The picture is the one the camera describes, which also places the labels: not flipped,
    // mirrored or offset.
    function test_highlightIsWhereTheViewProjectsIt() {
        requireHardwareApi();
        const frame = createTemporaryObject(frameComponent, testCase);
        frame.view.slot = "test-model-offset"; // the wizard's views are centred on the highlight
        frame.view.resetView(); // no animation to the new slot
        const expected = testSupport.highlightCentre(frame.view);
        const found = highlightCentroid(frame, settledGrab(frame));
        const text = "found " + found + ", projected " + expected;
        verify(Math.abs(expected.x - frame.width / 2) > 20 && Math.abs(expected.y - frame.height / 2) > 20,
               "the highlight is too central to notice a flip: " + expected);
        // Not exact: the cable covers a part of the frame.
        verify(Math.hypot(found.x - expected.x, found.y - expected.y) < 10, text);
    }

    function test_resetViewRestoresThePicture() {
        requireHardwareApi();
        const frame = createTemporaryObject(frameComponent, testCase);
        const initial = settledGrab(frame);
        mouseDrag(frame.view, 240, 135, 80, 30);
        const rotated = settledGrab(frame);
        verify(differingPixels(initial, rotated) > 50, "dragging did not change the picture");
        frame.view.resetView();
        const reset = settledGrab(frame);
        compare(differingPixels(initial, reset), 0, "resetView() did not restore the picture");
    }
}
