// Plan 0074: what a view shows of a model (view_scene.h) - highlighted ranges, the highlight frame
// on the board and the cables of other headers hidden, as tools/models/render_views.py renders
// the fallback pictures.
#include "model3d/gltf_model.h"
#include "model3d/view_scene.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace hwio::gui::model3d {
namespace {

// One part per name, each an axis-aligned box drawn as one triangle range per corner pair:
// the triangle (min, (max.x, min.y, max.z), max) spans the whole box.
struct BoxPart {
    std::string name;
    std::array<float, 3> min;
    std::array<float, 3> max;
};

Model modelOf(const std::vector<BoxPart>& boxes) {
    Model model;
    model.materials.emplace_back();
    for (const BoxPart& box : boxes) {
        const auto first = static_cast<std::uint32_t>(model.vertices.size());
        for (const std::array<float, 3>& p :
             {box.min, std::array<float, 3>{box.max[0], box.min[1], box.max[2]}, box.max}) {
            model.vertices.push_back(Vertex{.position = p, .normal = {0.0F, 1.0F, 0.0F}, .uv = {}});
        }
        const auto firstIndex = static_cast<std::uint32_t>(model.indices.size());
        model.indices.insert(model.indices.end(), {first, first + 1, first + 2});
        model.parts.push_back(
            Part{.name = box.name, .firstRange = model.ranges.size(), .rangeCount = 1});
        model.ranges.push_back(DrawRange{.firstIndex = firstIndex, .indexCount = 3, .material = 0});
    }
    return model;
}

const std::vector<BoxPart> chesterLike{
    {.name = "board", .min = {-0.0465F, 0.0F, -0.0665F}, .max = {0.0465F, 0.0015F, 0.0665F}},
    {.name = "swd_app", .min = {-0.0443F, 0.0015F, -0.0224F}, .max = {-0.0386F, 0.0055F, -0.016F}},
    {.name = "cable_app",
     .min = {-0.0535F, 0.0026F, -0.0227F},
     .max = {-0.0395F, 0.0081F, -0.0157F}},
    {.name = "cable_app_red_wire",
     .min = {-0.0535F, 0.0075F, -0.0167F},
     .max = {-0.0415F, 0.0081F, -0.0161F}},
    {.name = "swd_lte", .min = {0.0386F, 0.0015F, -0.0281F}, .max = {0.0443F, 0.0055F, -0.0217F}},
    {.name = "cable_lte", .min = {0.0395F, 0.0026F, -0.0284F}, .max = {0.0535F, 0.0081F, -0.0214F}},
    {.name = "conn_battery",
     .min = {-0.0389F, 0.0015F, 0.01F},
     .max = {-0.0331F, 0.0085F, 0.0175F}},
};

// Ranges in the order of chesterLike.
constexpr std::size_t board = 0;
constexpr std::size_t swdApp = 1;
constexpr std::size_t cableApp = 2;
constexpr std::size_t cableAppRed = 3;
constexpr std::size_t swdLte = 4;
constexpr std::size_t cableLte = 5;
constexpr std::size_t connBattery = 6;

struct Rect {
    float x0, x1, z0, z1, y0, y1;
};

Rect boundsOf(const std::vector<Vertex>& vertices) {
    Rect r{.x0 = 1.0F, .x1 = -1.0F, .z0 = 1.0F, .z1 = -1.0F, .y0 = 1.0F, .y1 = -1.0F};
    for (const Vertex& v : vertices) {
        r.x0 = std::min(r.x0, v.position[0]);
        r.x1 = std::max(r.x1, v.position[0]);
        r.y0 = std::min(r.y0, v.position[1]);
        r.y1 = std::max(r.y1, v.position[1]);
        r.z0 = std::min(r.z0, v.position[2]);
        r.z1 = std::max(r.z1, v.position[2]);
    }
    return r;
}

TEST(ViewSceneTest, HighlightsTheNamedPartsAndHidesTheCablesOfOtherHeaders) {
    const Model model = modelOf(chesterLike);
    const std::vector<std::string> highlight{"swd_app"};
    const ViewScene scene = viewScene(model, highlight);
    ASSERT_EQ(scene.highlighted.size(), model.ranges.size());
    ASSERT_EQ(scene.visible.size(), model.ranges.size());
    for (std::size_t i = 0; i < model.ranges.size(); ++i) {
        EXPECT_EQ(scene.highlighted[i], i == swdApp) << i;
    }
    // The APP cable is shown with its header; the LTE cable is not.
    for (std::size_t i : {board, swdApp, cableApp, cableAppRed, swdLte, connBattery}) {
        EXPECT_TRUE(scene.visible[i]) << i;
    }
    EXPECT_FALSE(scene.visible[cableLte]);
    EXPECT_TRUE(scene.unknownHighlights.empty());
}

TEST(ViewSceneTest, AViewWithoutAHeaderHidesEveryCable) {
    const Model model = modelOf(chesterLike);
    const std::vector<std::string> highlight{"conn_battery"};
    const ViewScene scene = viewScene(model, highlight);
    EXPECT_TRUE(scene.highlighted[connBattery]);
    EXPECT_FALSE(scene.visible[cableApp]);
    EXPECT_FALSE(scene.visible[cableAppRed]);
    EXPECT_FALSE(scene.visible[cableLte]);
    EXPECT_TRUE(scene.visible[swdApp]);
}

TEST(ViewSceneTest, TheFrameSurroundsTheHighlightedPartsOnTheBoard) {
    const Model model = modelOf(chesterLike);
    const std::vector<std::string> highlight{"swd_app"};
    const ViewScene scene = viewScene(model, highlight);
    ASSERT_EQ(scene.frame.size(), highlightFrameVertices);
    const Rect r = boundsOf(scene.frame);
    // 1.5 mm outside the header, as render_views.py halo().
    EXPECT_NEAR(r.x0, -0.0443F - highlightFrameMargin, 1e-6F);
    EXPECT_NEAR(r.x1, -0.0386F + highlightFrameMargin, 1e-6F);
    EXPECT_NEAR(r.z0, -0.0224F - highlightFrameMargin, 1e-6F);
    EXPECT_NEAR(r.z1, -0.016F + highlightFrameMargin, 1e-6F);
    // Flat, just above the board top (the header's lowest point).
    EXPECT_NEAR(r.y0, 0.0015F + highlightFrameLift, 1e-7F);
    EXPECT_NEAR(r.y1, r.y0, 1e-7F);
    for (const Vertex& v : scene.frame) {
        EXPECT_EQ(v.normal, (std::array<float, 3>{0.0F, 1.0F, 0.0F}));
    }
    // A frame, not a filled rectangle: the header's centre is not covered by any triangle's
    // bounding box (each quad is highlightFrameWidth wide).
    for (std::size_t q = 0; q < 4; ++q) {
        const Rect quad = boundsOf(
            std::vector<Vertex>(scene.frame.begin() + static_cast<std::ptrdiff_t>(q * 6),
                                scene.frame.begin() + static_cast<std::ptrdiff_t>((q + 1) * 6)));
        EXPECT_NEAR(std::min(quad.x1 - quad.x0, quad.z1 - quad.z0), highlightFrameWidth, 1e-6F)
            << q;
        const bool coversCentre =
            quad.x0 < -0.04145F && quad.x1 > -0.04145F && quad.z0 < -0.0192F && quad.z1 > -0.0192F;
        EXPECT_FALSE(coversCentre) << q;
    }
}

TEST(ViewSceneTest, SeveralHighlightsShareOneFrame) {
    const Model model = modelOf(chesterLike);
    const std::vector<std::string> highlight{"swd_app", "conn_battery"};
    const ViewScene scene = viewScene(model, highlight);
    ASSERT_EQ(scene.frame.size(), highlightFrameVertices);
    const Rect r = boundsOf(scene.frame);
    EXPECT_NEAR(r.z0, -0.0224F - highlightFrameMargin, 1e-6F);
    EXPECT_NEAR(r.z1, 0.0175F + highlightFrameMargin, 1e-6F);
}

TEST(ViewSceneTest, NoHighlightNoFrameAndUnknownNamesAreReported) {
    const Model model = modelOf(chesterLike);
    const ViewScene none = viewScene(model, {});
    EXPECT_TRUE(none.frame.empty());
    EXPECT_TRUE(std::ranges::none_of(none.highlighted, [](bool b) { return b; }));
    const std::vector<std::string> unknown{"no-such-part"};
    const ViewScene scene = viewScene(model, unknown);
    EXPECT_TRUE(scene.frame.empty());
    EXPECT_EQ(scene.unknownHighlights, unknown);
}

TEST(ViewSceneTest, AnEmptyModelHasNothing) {
    const std::vector<std::string> highlight{"swd_app"};
    const ViewScene scene = viewScene(Model{}, highlight);
    EXPECT_TRUE(scene.highlighted.empty());
    EXPECT_TRUE(scene.visible.empty());
    EXPECT_TRUE(scene.frame.empty());
    EXPECT_EQ(scene.unknownHighlights, highlight);
}

} // namespace
} // namespace hwio::gui::model3d
