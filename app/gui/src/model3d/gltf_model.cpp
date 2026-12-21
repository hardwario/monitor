#include "model3d/gltf_model.h"

#include "hwio/core/error.h"
#include "model3d/model3d_log.h"

#include <QBuffer>
#include <QByteArray>
#include <QIODevice>
#include <QImage>
#include <QImageReader>
#include <QLoggingCategory>
#include <QMatrix4x4>
#include <QSize>
#include <QString>
#include <QVector3D>
#include <QtCore/qnamespace.h>
#include <QtTypes>

// The only translation unit that uses cgltf (plan 0074): a C library, included as a SYSTEM header.
#include <algorithm>
#include <array>
#include <bit>
#include <cgltf.h>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <format>
#include <limits>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace hwio::gui::model3d {

namespace {

// QImage::convertToFormat() splits an image of more than 2 x 65 536 px into segments that Qt
// converts on its internal thread pool. The loader is a pure function of its input (no threads,
// and ThreadSanitizer cannot see the synchronization inside the uninstrumented Qt): convert in
// strips of at most 32 768 px, which Qt converts on the calling thread, and copy their rows.
[[nodiscard]] QImage toRgba8888(const QImage& image) {
    QImage result(image.size(), QImage::Format_RGBA8888);
    if (result.isNull() || image.width() <= 0) {
        return {};
    }
    constexpr int stripPixels = 32'768;
    const int stripRows = std::max(1, stripPixels / image.width());
    const auto rowBytes = static_cast<std::size_t>(image.width()) * 4;
    for (int top = 0; top < image.height(); top += stripRows) {
        const int rows = std::min(stripRows, image.height() - top);
        const QImage strip =
            image.copy(0, top, image.width(), rows).convertToFormat(QImage::Format_RGBA8888);
        if (strip.isNull()) {
            return {};
        }
        for (int y = 0; y < rows; ++y) {
            const std::span<const uchar> from(strip.constScanLine(y), rowBytes);
            std::ranges::copy(from, result.scanLine(top + y));
        }
    }
    return result;
}

// GLB container (glTF 2.0 spec, section 4.4): 12-byte header, then chunks of
// {uint32 length, uint32 type, data}. The first chunk is JSON, the second (optional) BIN.
constexpr std::size_t glbHeaderBytes = 12;
constexpr std::size_t glbChunkHeaderBytes = 8;
constexpr std::uint32_t glbBinChunkType = 0x004E4942; // "BIN\0"

struct CgltfDeleter {
    void operator()(cgltf_data* data) const noexcept { cgltf_free(data); }
};
using CgltfData = std::unique_ptr<cgltf_data, CgltfDeleter>;

[[nodiscard]] hwio::Error modelError(std::string_view detail) {
    return hwio::makeError(hwio::ErrorCode::InternalUnexpected,
                           std::format("glTF model: {}", detail));
}

// Little-endian reads from a byte span (glTF is little-endian; every platform we ship on is too,
// checked below). The caller guarantees the range.
static_assert(std::endian::native == std::endian::little, "glTF data is little-endian");

template <typename T> [[nodiscard]] T readLe(std::span<const std::byte> bytes, std::size_t offset) {
    std::array<std::byte, sizeof(T)> raw{};
    const auto source = bytes.subspan(offset, sizeof(T));
    std::ranges::copy(source, raw.begin());
    return std::bit_cast<T>(raw);
}

// The BIN chunk of a GLB as a view into the input (empty if the file has none). cgltf_parse has
// already checked the chunk lengths; this only re-derives the range without pointer casts.
[[nodiscard]] std::span<const std::byte> binChunk(std::span<const std::byte> glb) {
    if (glb.size() < glbHeaderBytes + glbChunkHeaderBytes) {
        return {};
    }
    const std::size_t jsonLength = readLe<std::uint32_t>(glb, glbHeaderBytes);
    const std::size_t binHeader = glbHeaderBytes + glbChunkHeaderBytes + jsonLength;
    if (binHeader > glb.size() || glb.size() - binHeader < glbChunkHeaderBytes) {
        return {};
    }
    const std::size_t binLength = readLe<std::uint32_t>(glb, binHeader);
    if (readLe<std::uint32_t>(glb, binHeader + 4) != glbBinChunkType ||
        binLength > glb.size() - binHeader - glbChunkHeaderBytes) {
        return {};
    }
    return glb.subspan(binHeader + glbChunkHeaderBytes, binLength);
}

[[nodiscard]] std::string_view cgltfResultText(cgltf_result result) {
    switch (result) {
    case cgltf_result_success:
        return "success";
    case cgltf_result_data_too_short:
        return "data too short";
    case cgltf_result_unknown_format:
        return "not a binary glTF (.glb) file";
    case cgltf_result_invalid_json:
        return "invalid JSON";
    case cgltf_result_invalid_gltf:
        return "invalid glTF";
    case cgltf_result_invalid_options:
        return "invalid options";
    case cgltf_result_file_not_found:
        return "file not found";
    case cgltf_result_io_error:
        return "I/O error";
    case cgltf_result_out_of_memory:
        return "out of memory";
    case cgltf_result_legacy_gltf:
        return "glTF 1.0 (legacy) file";
    case cgltf_result_max_enum:
        break;
    }
    return "unknown error";
}

[[nodiscard]] std::expected<std::string, hwio::Error> boundedName(const char* name,
                                                                  std::string_view what) {
    if (name == nullptr) {
        return std::string{};
    }
    const std::string_view view(name);
    if (view.size() > maxNameBytes) {
        return std::unexpected(
            modelError(std::format("{} name longer than {} bytes", what, maxNameBytes)));
    }
    return std::string(view);
}

[[nodiscard]] std::optional<hwio::Error> checkCounts(const cgltf_data& data) {
    if (data.extensions_required_count != 0) {
        const std::span required(data.extensions_required, data.extensions_required_count);
        const char* first = required.front();
        return modelError(std::format("required extension \"{}\" is not supported",
                                      first != nullptr ? first : ""));
    }
    if (data.nodes_count > maxNodes) {
        return modelError(std::format("more than {} nodes", maxNodes));
    }
    if (data.materials_count > maxMaterials) {
        return modelError(std::format("more than {} materials", maxMaterials));
    }
    if (data.images_count > maxTextures) {
        return modelError(std::format("more than {} images", maxTextures));
    }
    if (data.buffers_count != 1) {
        return modelError("the file must have exactly one buffer (the GLB BIN chunk)");
    }
    if (data.animations_count != 0 || data.skins_count != 0) {
        return modelError("animations and skins are not supported");
    }
    return std::nullopt;
}

[[nodiscard]] std::optional<hwio::Error> checkExternalData(const cgltf_data& data) {
    for (const cgltf_buffer& buffer : std::span(data.buffers, data.buffers_count)) {
        if (buffer.uri != nullptr) {
            return modelError("a buffer refers to a URI (external or data URIs are not allowed)");
        }
    }
    for (const cgltf_image& image : std::span(data.images, data.images_count)) {
        if (image.uri != nullptr) {
            return modelError("an image refers to a URI (external or data URIs are not allowed)");
        }
    }
    return std::nullopt;
}

[[nodiscard]] std::optional<hwio::Error> checkFeatures(const cgltf_data& data) {
    for (const cgltf_accessor& accessor : std::span(data.accessors, data.accessors_count)) {
        if (accessor.is_sparse != 0) {
            return modelError("sparse accessors are not supported");
        }
    }
    for (const cgltf_buffer_view& view : std::span(data.buffer_views, data.buffer_views_count)) {
        if (view.has_meshopt_compression != 0) {
            return modelError("meshopt compression is not supported");
        }
    }
    for (const cgltf_mesh& mesh : std::span(data.meshes, data.meshes_count)) {
        for (const cgltf_primitive& primitive : std::span(mesh.primitives, mesh.primitives_count)) {
            if (primitive.has_draco_mesh_compression != 0) {
                return modelError("Draco compression is not supported");
            }
            if (primitive.targets_count != 0) {
                return modelError("morph targets are not supported");
            }
        }
    }
    return std::nullopt;
}

// Rejects everything the loader does not support before cgltf_validate() runs (it dereferences
// sparse and animation pointers that only these checks make safe to ignore).
[[nodiscard]] std::optional<hwio::Error> checkSupported(const cgltf_data& data) {
    if (auto error = checkCounts(data)) {
        return error;
    }
    if (auto error = checkExternalData(data)) {
        return error;
    }
    return checkFeatures(data);
}

// The bytes of an accessor's elements inside the BIN chunk, bounds-checked against the buffer view
// and the chunk. `elementBytes` is the size of one element, `stride` receives the distance between
// elements. The caller has already bounded accessor.count (so the products cannot overflow).
[[nodiscard]] std::expected<std::span<const std::byte>, hwio::Error>
accessorBytes(const cgltf_data& data, const cgltf_accessor& accessor,
              std::span<const std::byte> bin, std::size_t elementBytes, std::size_t& stride) {
    const cgltf_buffer_view* view = accessor.buffer_view;
    if (view == nullptr || view->buffer != data.buffers || accessor.count == 0) {
        return std::unexpected(modelError("an accessor has no data in the BIN chunk"));
    }
    const std::size_t bufferBytes = std::min<std::size_t>(data.buffers->size, bin.size());
    if (view->offset > bufferBytes || view->size > bufferBytes - view->offset) {
        return std::unexpected(modelError("a buffer view lies outside the BIN chunk"));
    }
    stride = view->stride != 0 ? view->stride : elementBytes;
    // glTF: byteStride is 4..252; anything smaller than an element would overlap.
    if (stride < elementBytes || stride > 252) {
        return std::unexpected(modelError("an accessor has an invalid byte stride"));
    }
    const std::size_t needed = ((accessor.count - 1) * stride) + elementBytes;
    if (accessor.offset > view->size || needed > view->size - accessor.offset) {
        return std::unexpected(modelError("an accessor reads past the end of its buffer view"));
    }
    return bin.subspan(view->offset + accessor.offset, needed);
}

[[nodiscard]] bool isFloatVector(const cgltf_accessor& accessor, cgltf_type type) {
    return accessor.type == type && accessor.component_type == cgltf_component_type_r_32f &&
           accessor.normalized == 0;
}

[[nodiscard]] std::optional<float> readComponent(std::span<const std::byte> bytes,
                                                 std::size_t offset, cgltf_component_type type) {
    switch (type) {
    case cgltf_component_type_r_32f: {
        const auto value = readLe<float>(bytes, offset);
        return std::isfinite(value) ? std::optional(value) : std::nullopt;
    }
    case cgltf_component_type_r_8u:
        return static_cast<float>(readLe<std::uint8_t>(bytes, offset)) / 255.0F;
    case cgltf_component_type_r_16u:
        return static_cast<float>(readLe<std::uint16_t>(bytes, offset)) / 65535.0F;
    default:
        return std::nullopt;
    }
}

[[nodiscard]] std::size_t componentBytes(cgltf_component_type type) {
    switch (type) {
    case cgltf_component_type_r_8u:
        return 1;
    case cgltf_component_type_r_16u:
        return 2;
    case cgltf_component_type_r_32u:
    case cgltf_component_type_r_32f:
        return 4;
    default:
        return 0;
    }
}

// The world matrix of a node (glTF: column-major), walking at most maxNodes ancestors.
[[nodiscard]] std::expected<QMatrix4x4, hwio::Error> worldMatrix(const cgltf_node& node) {
    QMatrix4x4 world;
    std::size_t depth = 0;
    for (const cgltf_node* current = &node; current != nullptr; current = current->parent) {
        if (++depth > maxNodes) {
            return std::unexpected(modelError("the node hierarchy is too deep or has a cycle"));
        }
        std::array<float, 16> local{};
        cgltf_node_transform_local(current, local.data());
        if (!std::ranges::all_of(local, [](float value) { return std::isfinite(value); })) {
            return std::unexpected(modelError("a node transform is not finite"));
        }
        // QMatrix4x4(const float*) takes row-major values; glTF stores column-major.
        world = QMatrix4x4(local.data()).transposed() * world;
    }
    return world;
}

struct Builder {
    const cgltf_data* data = nullptr; // non-owning, outlives the builder
    std::span<const std::byte> bin;
    Model model;
    std::optional<std::size_t> defaultMaterial; // index of the material added for primitives
                                                // without one
    std::vector<std::optional<std::size_t>> imageTexture; // glTF image -> Model::textures

    [[nodiscard]] std::optional<hwio::Error> addMaterials();
    [[nodiscard]] std::expected<std::size_t, hwio::Error> textureOf(const cgltf_image& image);
    [[nodiscard]] std::optional<hwio::Error> addPart(const cgltf_node& node);
    [[nodiscard]] std::optional<hwio::Error> addPrimitive(const cgltf_primitive& primitive,
                                                          const QMatrix4x4& world,
                                                          const QMatrix4x4& normalMatrix);
};

std::expected<std::size_t, hwio::Error> Builder::textureOf(const cgltf_image& image) {
    const std::size_t imageIndex = cgltf_image_index(data, &image);
    if (imageIndex >= imageTexture.size()) {
        return std::unexpected(modelError("a texture refers to an unknown image"));
    }
    if (const std::optional<std::size_t>& cached = imageTexture.at(imageIndex); cached) {
        return *cached;
    }
    if (image.mime_type == nullptr || std::string_view(image.mime_type) != "image/png") {
        return std::unexpected(modelError("a texture image is not a PNG (mimeType image/png)"));
    }
    const cgltf_buffer_view* view = image.buffer_view;
    if (view == nullptr || view->buffer != data->buffers) {
        return std::unexpected(modelError("a texture image is not stored in the BIN chunk"));
    }
    if (view->size > maxTextureBytes) {
        return std::unexpected(
            modelError(std::format("a texture image is larger than {} bytes", maxTextureBytes)));
    }
    const std::size_t bufferBytes = std::min<std::size_t>(data->buffers->size, bin.size());
    if (view->offset > bufferBytes || view->size > bufferBytes - view->offset) {
        return std::unexpected(modelError("a texture image lies outside the BIN chunk"));
    }
    const auto bytes = bin.subspan(view->offset, view->size);
    QByteArray encoded(static_cast<qsizetype>(bytes.size()), Qt::Uninitialized);
    std::ranges::transform(bytes, encoded.begin(),
                           [](std::byte byte) { return static_cast<char>(byte); });
    QBuffer device(&encoded);
    if (!device.open(QIODevice::ReadOnly)) {
        return std::unexpected(modelError("a texture image could not be opened"));
    }
    // Only the PNG handler (built into QtGui) may read it: no format detection, no plugins.
    QImageReader reader(&device, "png");
    reader.setAutoDetectImageFormat(false);
    reader.setDecideFormatFromContent(false);
    const QSize size = reader.size();
    if (!size.isValid() || size.isEmpty()) {
        return std::unexpected(modelError(std::format("a texture image is not a valid PNG: {}",
                                                      reader.errorString().toStdString())));
    }
    if (size.width() > maxTextureSide || size.height() > maxTextureSide ||
        qint64{size.width()} * size.height() > maxTexturePixels) {
        return std::unexpected(
            modelError(std::format("a texture image is {} x {} px (at most {} px, no side over {})",
                                   size.width(), size.height(), maxTexturePixels, maxTextureSide)));
    }
    QImage decoded = reader.read();
    if (decoded.isNull() || decoded.size() != size) {
        return std::unexpected(modelError(std::format("a texture image could not be decoded: {}",
                                                      reader.errorString().toStdString())));
    }
    QImage rgba = toRgba8888(decoded);
    if (rgba.isNull()) {
        return std::unexpected(modelError("a texture image could not be converted to RGBA"));
    }
    model.textures.push_back(std::move(rgba));
    const std::size_t textureIndex = model.textures.size() - 1;
    imageTexture.at(imageIndex) = textureIndex;
    return textureIndex;
}

std::optional<hwio::Error> Builder::addMaterials() {
    imageTexture.assign(data->images_count, std::nullopt);
    for (const cgltf_material& source : std::span(data->materials, data->materials_count)) {
        auto name = boundedName(source.name, "material");
        if (!name) {
            return std::move(name.error());
        }
        Material material{.name = std::move(*name),
                          .baseColor = {1.0F, 1.0F, 1.0F, 1.0F},
                          .texture = std::nullopt,
                          .doubleSided = source.double_sided != 0};
        if (source.has_pbr_metallic_roughness != 0) {
            const cgltf_pbr_metallic_roughness& pbr = source.pbr_metallic_roughness;
            const std::span factor(pbr.base_color_factor);
            if (!std::ranges::all_of(factor, [](float v) { return std::isfinite(v); })) {
                return modelError("a base colour factor is not finite");
            }
            std::ranges::transform(factor, material.baseColor.begin(),
                                   [](float v) { return std::clamp(v, 0.0F, 1.0F); });
            const cgltf_texture_view& view = pbr.base_color_texture;
            if (view.texture != nullptr) {
                if (view.texcoord != 0 || view.has_transform != 0) {
                    return modelError("a base colour texture uses another UV set or a transform");
                }
                if (view.texture->image == nullptr) {
                    return modelError("a base colour texture has no PNG image");
                }
                auto texture = textureOf(*view.texture->image);
                if (!texture) {
                    return std::move(texture.error());
                }
                material.texture = *texture;
            }
        }
        model.materials.push_back(std::move(material));
    }
    return std::nullopt;
}

// The attribute accessors of a primitive that the loader uses (set 0 only).
struct Attributes {
    const cgltf_accessor* positions = nullptr;
    const cgltf_accessor* normals = nullptr;
    const cgltf_accessor* uvs = nullptr; // optional
};

[[nodiscard]] std::expected<Attributes, hwio::Error>
primitiveAttributes(const cgltf_primitive& primitive) {
    Attributes found;
    for (const cgltf_attribute& attribute :
         std::span(primitive.attributes, primitive.attributes_count)) {
        if (attribute.index != 0) {
            continue;
        }
        if (attribute.type == cgltf_attribute_type_position) {
            found.positions = attribute.data;
        } else if (attribute.type == cgltf_attribute_type_normal) {
            found.normals = attribute.data;
        } else if (attribute.type == cgltf_attribute_type_texcoord) {
            found.uvs = attribute.data;
        }
    }
    if (found.positions == nullptr || found.normals == nullptr) {
        return std::unexpected(modelError("a primitive has no POSITION or NORMAL attribute"));
    }
    if (!isFloatVector(*found.positions, cgltf_type_vec3) ||
        !isFloatVector(*found.normals, cgltf_type_vec3)) {
        return std::unexpected(modelError("POSITION and NORMAL must be float VEC3"));
    }
    if (const cgltf_accessor* uvs = found.uvs; uvs != nullptr) {
        const bool normalizedUnsigned = uvs->type == cgltf_type_vec2 && uvs->normalized != 0 &&
                                        (uvs->component_type == cgltf_component_type_r_8u ||
                                         uvs->component_type == cgltf_component_type_r_16u);
        if (!isFloatVector(*uvs, cgltf_type_vec2) && !normalizedUnsigned) {
            return std::unexpected(
                modelError("TEXCOORD_0 must be float or normalized unsigned VEC2"));
        }
    }
    const std::size_t count = found.positions->count;
    if (found.normals->count != count || (found.uvs != nullptr && found.uvs->count != count)) {
        return std::unexpected(modelError("the attributes of a primitive differ in length"));
    }
    return found;
}

[[nodiscard]] std::uint32_t readIndex(std::span<const std::byte> bytes, std::size_t offset,
                                      std::size_t indexBytes) {
    switch (indexBytes) {
    case 1:
        return readLe<std::uint8_t>(bytes, offset);
    case 2:
        return readLe<std::uint16_t>(bytes, offset);
    default:
        return readLe<std::uint32_t>(bytes, offset);
    }
}

// The primitive's indices (local to its vertices), at most `available` of them; every index is
// checked against `vertexCount`. A primitive without indices draws its vertices in order.
[[nodiscard]] std::expected<std::vector<std::uint32_t>, hwio::Error>
primitiveIndices(const cgltf_data& data, const cgltf_primitive& primitive,
                 std::span<const std::byte> bin, std::size_t vertexCount, std::size_t available) {
    std::vector<std::uint32_t> local;
    if (primitive.indices == nullptr) {
        if (vertexCount > available) {
            return std::unexpected(modelError(std::format("more than {} indices", maxIndices)));
        }
        local.reserve(vertexCount);
        for (std::size_t i = 0; i < vertexCount; ++i) {
            local.push_back(static_cast<std::uint32_t>(i));
        }
    } else {
        const cgltf_accessor& indices = *primitive.indices;
        const std::size_t indexBytes = componentBytes(indices.component_type);
        if (indices.type != cgltf_type_scalar || indexBytes == 0 ||
            indices.component_type == cgltf_component_type_r_32f) {
            return std::unexpected(
                modelError("indices must be unsigned byte, short or int scalars"));
        }
        if (indices.count > available) {
            return std::unexpected(modelError(std::format("more than {} indices", maxIndices)));
        }
        std::size_t stride = 0;
        const auto bytes = accessorBytes(data, indices, bin, indexBytes, stride);
        if (!bytes) {
            return std::unexpected(bytes.error());
        }
        local.reserve(indices.count);
        for (std::size_t i = 0; i < indices.count; ++i) {
            const std::size_t at = i * stride;
            const std::uint32_t index = readIndex(*bytes, at, indexBytes);
            if (index >= vertexCount) {
                return std::unexpected(
                    modelError("an index refers past the vertices of its primitive"));
            }
            local.push_back(index);
        }
    }
    if (local.empty() || local.size() % 3 != 0) {
        return std::unexpected(
            modelError("a triangle list must have a positive multiple of 3 indices"));
    }
    return local;
}

// Reads N consecutive values of `type` from `offset`; nullopt if one is not finite.
template <std::size_t N>
[[nodiscard]] std::optional<std::array<float, N>>
readVector(std::span<const std::byte> bytes, std::size_t offset, cgltf_component_type type) {
    std::array<float, N> values{};
    const std::size_t size = componentBytes(type);
    for (std::size_t c = 0; c < N; ++c) {
        const auto value = readComponent(bytes, offset + (c * size), type);
        if (!value) {
            return std::nullopt;
        }
        values.at(c) = *value;
    }
    return values;
}

[[nodiscard]] bool isFinite(const QVector3D& v) {
    return std::isfinite(v.x()) && std::isfinite(v.y()) && std::isfinite(v.z());
}

// The primitive's vertices in model space.
[[nodiscard]] std::expected<std::vector<Vertex>, hwio::Error>
primitiveVertices(const cgltf_data& data, const Attributes& attributes,
                  std::span<const std::byte> bin, const QMatrix4x4& world,
                  const QMatrix4x4& normalMatrix) {
    const std::size_t count = attributes.positions->count;
    std::size_t positionStride = 0;
    std::size_t normalStride = 0;
    std::size_t uvStride = 0;
    const auto positions = accessorBytes(data, *attributes.positions, bin, 12, positionStride);
    if (!positions) {
        return std::unexpected(positions.error());
    }
    const auto normals = accessorBytes(data, *attributes.normals, bin, 12, normalStride);
    if (!normals) {
        return std::unexpected(normals.error());
    }
    std::span<const std::byte> uvs;
    const cgltf_component_type uvType =
        attributes.uvs != nullptr ? attributes.uvs->component_type : cgltf_component_type_r_32f;
    if (attributes.uvs != nullptr) {
        auto bytes =
            accessorBytes(data, *attributes.uvs, bin, 2 * componentBytes(uvType), uvStride);
        if (!bytes) {
            return std::unexpected(bytes.error());
        }
        uvs = *bytes;
    }
    std::vector<Vertex> vertices;
    vertices.reserve(count);
    for (std::size_t i = 0; i < count; ++i) {
        const auto p = readVector<3>(*positions, i * positionStride, cgltf_component_type_r_32f);
        const auto n = readVector<3>(*normals, i * normalStride, cgltf_component_type_r_32f);
        if (!p || !n) {
            return std::unexpected(modelError("a vertex position or normal is not finite"));
        }
        const QVector3D position = world.map(QVector3D((*p)[0], (*p)[1], (*p)[2]));
        const QVector3D normal =
            normalMatrix.mapVector(QVector3D((*n)[0], (*n)[1], (*n)[2])).normalized();
        if (!isFinite(position) || !isFinite(normal)) {
            return std::unexpected(modelError("a transformed vertex is not finite"));
        }
        Vertex vertex{.position = {position.x(), position.y(), position.z()},
                      .normal = {normal.x(), normal.y(), normal.z()},
                      .uv = {}};
        if (attributes.uvs != nullptr) {
            const auto uv = readVector<2>(uvs, i * uvStride, uvType);
            if (!uv) {
                return std::unexpected(modelError("a texture coordinate is not finite"));
            }
            vertex.uv = *uv;
        }
        vertices.push_back(vertex);
    }
    return vertices;
}

std::optional<hwio::Error> Builder::addPrimitive(const cgltf_primitive& primitive,
                                                 const QMatrix4x4& world,
                                                 const QMatrix4x4& normalMatrix) {
    if (model.ranges.size() >= maxDrawRanges) {
        return modelError(std::format("more than {} primitives", maxDrawRanges));
    }
    if (primitive.type != cgltf_primitive_type_triangles) {
        return modelError("only triangle-list primitives are supported");
    }
    const auto attributes = primitiveAttributes(primitive);
    if (!attributes) {
        return attributes.error();
    }
    const std::size_t count = attributes->positions->count;
    if (count > maxVertices - model.vertices.size()) {
        return modelError(std::format("more than {} vertices", maxVertices));
    }
    // Indices and vertices are read before anything is added, so that a bad primitive adds
    // nothing.
    const auto local =
        primitiveIndices(*data, primitive, bin, count, maxIndices - model.indices.size());
    if (!local) {
        return local.error();
    }
    const auto vertices = primitiveVertices(*data, *attributes, bin, world, normalMatrix);
    if (!vertices) {
        return vertices.error();
    }
    std::size_t material = 0;
    if (primitive.material != nullptr) {
        material = cgltf_material_index(data, primitive.material);
    } else {
        if (!defaultMaterial) {
            model.materials.push_back(Material{.name = "default",
                                               .baseColor = {0.8F, 0.8F, 0.8F, 1.0F},
                                               .texture = std::nullopt,
                                               .doubleSided = false});
            defaultMaterial = model.materials.size() - 1;
        }
        material = *defaultMaterial;
    }
    if (material >= model.materials.size()) {
        return modelError("a primitive refers to an unknown material");
    }

    const auto base = static_cast<std::uint32_t>(model.vertices.size());
    model.ranges.push_back(DrawRange{.firstIndex = static_cast<std::uint32_t>(model.indices.size()),
                                     .indexCount = static_cast<std::uint32_t>(local->size()),
                                     .material = material});
    for (const std::uint32_t index : *local) {
        model.indices.push_back(base + index);
    }
    model.vertices.insert(model.vertices.end(), vertices->begin(), vertices->end());
    return std::nullopt;
}

std::optional<hwio::Error> Builder::addPart(const cgltf_node& node) {
    auto name = boundedName(node.name, "node");
    if (!name) {
        return std::move(name.error());
    }
    const auto world = worldMatrix(node);
    if (!world) {
        return world.error();
    }
    bool invertible = false;
    const QMatrix4x4 inverse = world->inverted(&invertible);
    if (!invertible) {
        return modelError("a node transform cannot be inverted (zero scale)");
    }
    const QMatrix4x4 normalMatrix = inverse.transposed();
    Part part{.name = std::move(*name), .firstRange = model.ranges.size(), .rangeCount = 0};
    for (const cgltf_primitive& primitive :
         std::span(node.mesh->primitives, node.mesh->primitives_count)) {
        if (auto error = addPrimitive(primitive, *world, normalMatrix)) {
            return error;
        }
    }
    part.rangeCount = model.ranges.size() - part.firstRange;
    model.parts.push_back(std::move(part));
    return std::nullopt;
}

[[nodiscard]] std::expected<Model, hwio::Error> load(std::span<const std::byte> glb) {
    if (glb.size() > maxFileBytes) {
        return std::unexpected(modelError(std::format("larger than {} bytes", maxFileBytes)));
    }
    cgltf_options options{};
    options.type = cgltf_file_type_glb; // plain JSON glTF is rejected
    cgltf_data* raw = nullptr;
    const cgltf_result parsed = cgltf_parse(&options, glb.data(), glb.size(), &raw);
    const CgltfData data(raw);
    if (parsed != cgltf_result_success || !data) {
        return std::unexpected(modelError(cgltfResultText(parsed)));
    }
    if (auto unsupported = checkSupported(*data)) {
        return std::unexpected(std::move(*unsupported));
    }
    const auto bin = binChunk(glb);
    if (data->buffers->size > bin.size()) {
        return std::unexpected(modelError("the buffer is larger than the BIN chunk"));
    }
    // Structural checks only: buffers[0].data stays unset (cgltf_load_buffers is never called),
    // so every byte is read by this file through the bounds-checked spans above.
    if (const cgltf_result valid = cgltf_validate(data.get()); valid != cgltf_result_success) {
        return std::unexpected(modelError(cgltfResultText(valid)));
    }

    Builder builder{
        .data = data.get(), .bin = bin, .model = {}, .defaultMaterial = {}, .imageTexture = {}};
    if (auto error = builder.addMaterials()) {
        return std::unexpected(std::move(*error));
    }
    for (const cgltf_node& node : std::span(data->nodes, data->nodes_count)) {
        if (node.mesh == nullptr) {
            continue;
        }
        if (auto error = builder.addPart(node)) {
            return std::unexpected(std::move(*error));
        }
    }
    Model& model = builder.model;
    if (model.vertices.empty()) {
        return std::unexpected(modelError("the file has no mesh"));
    }
    if (model.materials.empty()) {
        model.materials.push_back(Material{.name = "default",
                                           .baseColor = {0.8F, 0.8F, 0.8F, 1.0F},
                                           .texture = std::nullopt,
                                           .doubleSided = false});
    }
    model.boundsMin.fill(std::numeric_limits<float>::max());
    model.boundsMax.fill(std::numeric_limits<float>::lowest());
    for (const Vertex& vertex : model.vertices) {
        for (std::size_t c = 0; c < 3; ++c) {
            model.boundsMin.at(c) = std::min(model.boundsMin.at(c), vertex.position.at(c));
            model.boundsMax.at(c) = std::max(model.boundsMax.at(c), vertex.position.at(c));
        }
    }
    return std::move(builder.model);
}

} // namespace

std::optional<std::size_t> Model::findPart(std::string_view name) const {
    const auto it = std::ranges::find(parts, name, &Part::name);
    if (it == parts.end()) {
        return std::nullopt;
    }
    return static_cast<std::size_t>(it - parts.begin());
}

std::expected<Model, hwio::Error> loadGltfModel(std::span<const std::byte> glb) {
    auto model = load(glb);
    if (!model) {
        qCWarning(lcModel3d).noquote()
            << "3D model rejected:" << QString::fromStdString(model.error().detail);
        return model;
    }
    qCDebug(lcModel3d) << "3D model loaded:" << model->vertices.size() << "vertices,"
                       << model->indices.size() << "indices," << model->parts.size() << "parts,"
                       << model->materials.size() << "materials," << model->textures.size()
                       << "textures";
    return model;
}

} // namespace hwio::gui::model3d
