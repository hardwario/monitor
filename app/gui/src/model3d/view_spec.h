#pragma once

// View file of a wizard illustration slot, app/gui/assets/wizard/<slot>.view.json (plan 0074,
// ADR-0498): the camera pose of the step, the highlighted model nodes and the 3D label anchors.
// tools/models/render_views.py renders the fallback pictures from the same file.
//
//   {"device": "chester-m",
//    "camera": {"target": [x, y, z], "yaw": deg, "pitch": deg, "distance": m, "fovY": deg},
//    "highlight": ["swd_app"],
//    "labels": [{"id": "app", "point": [x, y, z], "normal": [0, 1, 0], "highlight": true}, ...]}
//
// Fields: camera as in orbit_camera.h ("fovY" optional, default 30); "highlight" names model nodes
// (gltf_model.h Part::name; optional, default none); "labels" optional, each with an ADR-0489 label
// id, a model-space anchor point and an outward surface normal (optional, default +Y; normalized),
// "highlight" optional (default false). Unknown keys are ignored (as in <slot>.labels.json).
// Whether a label id has a text (WizardViewModel::illustrationLabelText) and whether the
// highlighted names exist in the model are checked by the caller that knows both (plan 0074 S4).
//
// Limits: file <= 16 KiB, <= 16 labels, <= 32 highlighted nodes; device and label ids 1..32
// characters a-z, 0-9 and '-', unique; node names 1..128 bytes; coordinates finite and within
// +-10 m; camera values finite and within the orbit_camera.h limits (pitch, distance, fovY) and yaw
// within +-360 degrees. A file that breaks any of them is rejected (hwio::Error, English detail,
// logged to hwio.gui.model3d).

#include "hwio/core/error.h"
#include "model3d/orbit_camera.h"

#include <QVector3D>

#include <cstddef>
#include <expected>
#include <span>
#include <string>
#include <vector>

namespace hwio::gui::model3d {

inline constexpr std::size_t maxViewFileBytes = std::size_t{16} * 1024;
inline constexpr std::size_t maxViewLabels = 16;
inline constexpr std::size_t maxViewHighlights = 32;
inline constexpr std::size_t maxViewIdChars = 32;
inline constexpr float maxViewCoordinate = 10.0F; // metres

struct LabelAnchor {
    std::string id;                     // ADR-0489 label id
    QVector3D point;                    // model space, metres
    QVector3D normal{0.0F, 1.0F, 0.0F}; // unit length
    bool highlight = false;
};

struct ViewSpec {
    std::string device;                 // model file name without .glb ("chester-m")
    CameraPose camera;                  // within the orbit_camera.h limits
    std::vector<std::string> highlight; // node names
    std::vector<LabelAnchor> labels;
};

[[nodiscard]] std::expected<ViewSpec, hwio::Error> parseViewSpec(std::span<const std::byte> json);

} // namespace hwio::gui::model3d
