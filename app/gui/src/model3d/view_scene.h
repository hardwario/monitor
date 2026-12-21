#pragma once

// What a view file shows of a model (plan/features/0074 phase 2): the same rules as
// tools/models/render_views.py, so that the 3D view and the fallback picture of a slot match.
//   - highlighted: the draw ranges of the view's "highlight" nodes (drawn in the highlight colour);
//   - visible: every range, except the J-Link cable of a header that the view does not highlight
//     (nodes "cable_<x>" and "cable_<x>_red_wire" belong to the header "swd_<x>", ADR-0501,
//     tools/models/README.md "Nodes");
//   - frame: a flat frame in the highlight colour on the board around the highlighted nodes, 1.5 mm
//     outside their bounds and 0.5 mm wide, just above their lowest point (the board top); the
//     picture draws the same frame (render_views.py halo()). It keeps the step's connector visible
//     when the plugged cable covers the header. Empty when nothing is highlighted.
//
// Threads: a pure function of its input.

#include "model3d/gltf_model.h"

#include <cstddef>
#include <span>
#include <string>
#include <vector>

namespace hwio::gui::model3d {

inline constexpr float highlightFrameMargin = 0.0015F; // metres outside the highlighted bounds
inline constexpr float highlightFrameWidth = 0.0005F;  // metres
inline constexpr float highlightFrameLift = 0.00005F;  // metres above the lowest highlighted point
inline constexpr std::size_t highlightFrameVertices =
    std::size_t{4} * 6; // 4 quads, 2 triangles each

struct ViewScene {
    std::vector<bool> highlighted; // per Model::ranges entry
    std::vector<bool> visible;     // per Model::ranges entry
    std::vector<Vertex> frame;     // triangle list, empty or highlightFrameVertices vertices
    std::vector<std::string> unknownHighlights; // highlighted names with no part in the model
};

[[nodiscard]] ViewScene viewScene(const Model& model, std::span<const std::string> highlight);

} // namespace hwio::gui::model3d
