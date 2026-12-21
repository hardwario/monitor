// libFuzzer target: loadGltfModel() on arbitrary input (plan 0074 S2). The loader must never crash,
// never read out of bounds, and every model it accepts keeps its limits and invariants: indices
// inside the vertices, draw ranges inside the indices, parts inside the ranges, valid material and
// texture references.

#include "model3d/gltf_model.h"

#include <QLoggingCategory>
#include <QString>

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <span>

namespace {

using hwio::gui::model3d::Model;

void check(bool condition) {
    if (!condition) {
        std::abort();
    }
}

void checkModel(const Model& model) {
    namespace m3 = hwio::gui::model3d;
    check(!model.vertices.empty() && model.vertices.size() <= m3::maxVertices);
    check(model.indices.size() <= m3::maxIndices && model.ranges.size() <= m3::maxDrawRanges);
    check(!model.materials.empty() && model.materials.size() <= m3::maxMaterials + 1);
    check(model.textures.size() <= m3::maxTextures);
    for (const std::uint32_t index : model.indices) {
        check(index < model.vertices.size());
    }
    for (const m3::DrawRange& range : model.ranges) {
        check(range.indexCount > 0 && range.indexCount % 3 == 0);
        check(std::size_t{range.firstIndex} + range.indexCount <= model.indices.size());
        check(range.material < model.materials.size());
    }
    for (const m3::Part& part : model.parts) {
        check(part.firstRange + part.rangeCount <= model.ranges.size());
        check(part.name.size() <= m3::maxNameBytes);
    }
    for (const m3::Material& material : model.materials) {
        check(!material.texture || *material.texture < model.textures.size());
    }
    for (const auto& texture : model.textures) {
        check(!texture.isNull() && texture.width() <= m3::maxTextureSide &&
              texture.height() <= m3::maxTextureSide);
    }
}

} // namespace

// NOLINTNEXTLINE(readability-identifier-naming) - libFuzzer's entry point
extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    static const bool quiet = [] {
        QLoggingCategory::setFilterRules(QStringLiteral("hwio.*=false"));
        return true;
    }();
    static_cast<void>(quiet);
    const auto model = hwio::gui::model3d::loadGltfModel(std::as_bytes(std::span(data, size)));
    if (model) {
        checkModel(*model);
    }
    return 0;
}
