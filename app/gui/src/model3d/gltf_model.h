#pragma once

// glTF 2.0 model loader of the wizard 3D models (plan/features/0074 phase 2, ADR-0496, ADR-0498).
//
// loadGltfModel() reads one binary glTF (.glb) from memory with cgltf (MIT, cmake/HWioDeps.cmake;
// gltf_model.cpp is the only file that includes it) and flattens it into GPU-ready arrays:
//   - every node with a mesh becomes a Part (its name, used by the view files' "highlight" list)
//     with one DrawRange per primitive (index range + material);
//   - vertex positions and normals are transformed to model (world) space with the node's world
//     matrix, so the renderer draws the whole model with one model matrix;
//   - materials keep their base colour factor and at most one embedded base-colour texture
//     (plan decision D9), a PNG stored in a buffer view of the file and decoded with QImage.
// The models are application resources: an error is logged by the caller (category
// hwio.gui.model3d) and the wizard step falls back to the picture; it is never shown to the user.
//
// Accepted input (everything else is rejected with an hwio::Error, English detail):
//   - GLB container (magic "glTF", version 2) with one BIN chunk; plain JSON glTF is rejected
//   - no buffer or image with a "uri" (no file or data-URI access), no extensionsRequired at all
//     (Draco, meshopt, KHR_texture_basisu, ...), no sparse accessors, animations, skins or morph
//     targets
//   - triangle-list primitives with POSITION and NORMAL (float VEC3) and an optional TEXCOORD_0
//     (float VEC2, or normalized unsigned byte / short); unsigned byte, short or int indices (or
//     none: the vertices are drawn in order); cgltf_validate() must pass
//   - base-colour textures: PNG in a buffer view, texCoord 0, no texture transform
//
// Limits (ADR-0498, amended by D9 for the texture coordinates; checked before anything is
// allocated for the counted data):
//   maxFileBytes      3 MiB     the whole .glb (D3)
//   maxVertices       90 000    32-byte vertices (position, normal, uv) in memory: 2.9 MB, so the
//                               vertex buffer stays below the 3 MiB file cap (was 120 000 x 24
//                               bytes before the texture coordinates, D9)
//   maxIndices        270 000   3 per vertex (90 000 triangles), 4 bytes each in memory: 1.08 MB
//   maxNodes          512       nodes in the file (D3)
//   maxDrawRanges     1 024     primitives drawn (over all parts)
//   maxMaterials      64
//   maxTextures       4         images in the file, each a PNG of at most 1 MiB
//   maxTexturePixels  2048 × 4096 (8 Mi px, 32 MiB as RGBA), neither side over 4096 px
//   maxNameBytes      128       UTF-8 bytes of a node or material name
//
// Threads: a pure function of its input, callable from any thread (QImage decoding included).

#include "hwio/core/error.h"

#include <QImage>

#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace hwio::gui::model3d {

inline constexpr std::size_t maxFileBytes = std::size_t{3} * 1024 * 1024;
inline constexpr std::size_t maxVertices = 90'000;
inline constexpr std::size_t maxIndices = 270'000;
inline constexpr std::size_t maxNodes = 512;
inline constexpr std::size_t maxDrawRanges = 1'024;
inline constexpr std::size_t maxMaterials = 64;
inline constexpr std::size_t maxTextures = 4;
inline constexpr std::size_t maxTextureBytes = std::size_t{1024} * 1024;
inline constexpr int maxTextureSide = 4096;
inline constexpr qint64 maxTexturePixels = qint64{2048} * 4096;
inline constexpr std::size_t maxNameBytes = 128;

// One vertex as the renderer uploads it (tightly packed, 32 bytes).
struct Vertex {
    std::array<float, 3> position{}; // model space, metres, +Y up (the glTF frame)
    std::array<float, 3> normal{};   // model space, unit length
    std::array<float, 2> uv{};       // TEXCOORD_0, (0, 0) when the primitive has none

    friend bool operator==(const Vertex&, const Vertex&) = default;
};
static_assert(sizeof(Vertex) == 32, "Vertex must be tightly packed (vertex buffer layout)");

// A contiguous range of Model::indices drawn with one material (one glTF primitive).
struct DrawRange {
    std::uint32_t firstIndex = 0;
    std::uint32_t indexCount = 0; // a multiple of 3, > 0
    std::size_t material = 0;     // index into Model::materials
};

// A node with a mesh: its name and its draw ranges (Model::ranges[firstRange, +rangeCount)).
struct Part {
    std::string name; // UTF-8, may be empty
    std::size_t firstRange = 0;
    std::size_t rangeCount = 0;
};

struct Material {
    std::string name;
    std::array<float, 4> baseColor{1.0F, 1.0F, 1.0F, 1.0F}; // linear RGBA factor
    std::optional<std::size_t> texture; // index into Model::textures (base colour, sRGB)
    bool doubleSided = false;
};

struct Model {
    std::vector<Vertex> vertices;
    std::vector<std::uint32_t> indices; // every index < vertices.size()
    std::vector<DrawRange> ranges;
    std::vector<Part> parts;
    std::vector<Material> materials; // never empty: a default material when the file has none
    std::vector<QImage> textures;    // QImage::Format_RGBA8888
    std::array<float, 3> boundsMin{};
    std::array<float, 3> boundsMax{};

    // The first part with this name, if any.
    [[nodiscard]] std::optional<std::size_t> findPart(std::string_view name) const;
};

[[nodiscard]] std::expected<Model, hwio::Error> loadGltfModel(std::span<const std::byte> glb);

} // namespace hwio::gui::model3d
