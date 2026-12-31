#include "model3d/view_scene.h"

#include "model3d/gltf_model.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <limits>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace hwio::gui::model3d {

namespace {

constexpr std::string_view cablePrefix = "cable_";
constexpr std::string_view redWireSuffix = "_red_wire";

// The header a cable node belongs to ("cable_app_red_wire" -> "swd_app"), empty for other nodes.
[[nodiscard]] std::string cableHeader(std::string_view name) {
    if (!name.starts_with(cablePrefix)) {
        return {};
    }
    name.remove_prefix(cablePrefix.size());
    if (name.ends_with(redWireSuffix)) {
        name.remove_suffix(redWireSuffix.size());
    }
    return "swd_" + std::string(name);
}

struct Bounds {
    std::array<float, 3> min{std::numeric_limits<float>::max(), std::numeric_limits<float>::max(),
                             std::numeric_limits<float>::max()};
    std::array<float, 3> max{std::numeric_limits<float>::lowest(),
                             std::numeric_limits<float>::lowest(),
                             std::numeric_limits<float>::lowest()};
    bool empty = true;

    void add(const std::array<float, 3>& p) {
        for (std::size_t c = 0; c < 3; ++c) {
            min.at(c) = std::min(min.at(c), p.at(c));
            max.at(c) = std::max(max.at(c), p.at(c));
        }
        empty = false;
    }
};

// One quad of the frame in the XZ plane at height y, as two triangles facing +Y.
void appendQuad(std::vector<Vertex>& out, float x0, float z0, float x1, float z1, float y) {
    const auto vertex = [y](float x, float z) {
        return Vertex{.position = {x, y, z}, .normal = {0.0F, 1.0F, 0.0F}, .uv = {0.0F, 0.0F}};
    };
    out.push_back(vertex(x0, z0));
    out.push_back(vertex(x0, z1));
    out.push_back(vertex(x1, z1));
    out.push_back(vertex(x0, z0));
    out.push_back(vertex(x1, z1));
    out.push_back(vertex(x1, z0));
}

} // namespace

ViewScene viewScene(const Model& model, std::span<const std::string> highlight) {
    ViewScene scene;
    scene.highlighted.assign(model.ranges.size(), false);
    scene.visible.assign(model.ranges.size(), true);
    const auto highlighted = [&](std::string_view name) {
        return std::ranges::find(highlight, name) != highlight.end();
    };

    Bounds bounds;
    for (const std::string& name : highlight) {
        bool found = false;
        for (const Part& part : model.parts) {
            if (part.name != name) {
                continue;
            }
            found = true;
            for (std::size_t r = part.firstRange; r < part.firstRange + part.rangeCount; ++r) {
                scene.highlighted.at(r) = true;
                const DrawRange& range = model.ranges.at(r);
                for (std::size_t i = range.firstIndex; i < range.firstIndex + range.indexCount;
                     ++i) {
                    bounds.add(model.vertices.at(model.indices.at(i)).position);
                }
            }
        }
        if (!found) {
            scene.unknownHighlights.push_back(name);
        }
    }

    for (const Part& part : model.parts) {
        const std::string header = cableHeader(part.name);
        if (header.empty() || highlighted(header)) {
            continue;
        }
        for (std::size_t r = part.firstRange; r < part.firstRange + part.rangeCount; ++r) {
            scene.visible.at(r) = false;
        }
    }

    if (!bounds.empty) {
        const float x0 = bounds.min[0] - highlightFrameMargin;
        const float x1 = bounds.max[0] + highlightFrameMargin;
        const float z0 = bounds.min[2] - highlightFrameMargin;
        const float z1 = bounds.max[2] + highlightFrameMargin;
        const float y = bounds.min[1] + highlightFrameLift;
        const float w = highlightFrameWidth;
        scene.frame.reserve(highlightFrameVertices);
        appendQuad(scene.frame, x0, z0, x1, z0 + w, y); // far side (-Z)
        appendQuad(scene.frame, x0, z1 - w, x1, z1, y); // near side (+Z)
        appendQuad(scene.frame, x0, z0, x0 + w, z1, y); // left (-X)
        appendQuad(scene.frame, x1 - w, z0, x1, z1, y); // right (+X)
    }
    return scene;
}

} // namespace hwio::gui::model3d
