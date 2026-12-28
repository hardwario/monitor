// Plan 0074 S2: the glTF loader of the wizard 3D models - the real CHESTER-M model, every limit,
// malformed and truncated input, external URIs and unsupported extensions.

#include "glb_builder.h"
#include "glb_seeds.h"
#include "hwio/core/error.h"
#include "model3d/gltf_model.h"

#include <QBuffer>
#include <QByteArray>
#include <QColor>
#include <QFile>
#include <QIODevice>
#include <QImage>
#include <QJsonArray>
#include <QJsonObject>
#include <QSize>
#include <QString>
#include <QStringLiteral>
#include <QtTypes>

#include <gtest/gtest.h>

#include <array>
#include <clocale>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace hwio::gui::model3d {
namespace {

using test::GlbBuilder;

std::vector<std::byte> readAsset(const QString& relative) {
    QFile file(QStringLiteral(HWIO_GUI_ASSETS_DIR "/") + relative);
    EXPECT_TRUE(file.open(QIODevice::ReadOnly)) << file.fileName().toStdString();
    const QByteArray bytes = file.readAll();
    std::vector<std::byte> out(static_cast<std::size_t>(bytes.size()));
    for (std::size_t i = 0; i < out.size(); ++i) {
        out[i] = static_cast<std::byte>(bytes[static_cast<qsizetype>(i)]);
    }
    return out;
}

QByteArray png(int width, int height) {
    QImage image(width, height, QImage::Format_RGB32);
    image.fill(QColor(200, 100, 50));
    QByteArray bytes;
    QBuffer buffer(&bytes);
    EXPECT_TRUE(buffer.open(QIODevice::WriteOnly));
    EXPECT_TRUE(image.save(&buffer, "PNG"));
    return bytes;
}

// The load fails and the error detail contains `text`.
void expectRejected(const std::vector<std::byte>& glb, const std::string& text) {
    const auto model = loadGltfModel(glb);
    ASSERT_FALSE(model.has_value()) << "expected a rejection containing: " << text;
    EXPECT_EQ(model.error().code, hwio::ErrorCode::InternalUnexpected);
    EXPECT_NE(model.error().detail.find(text), std::string::npos) << model.error().detail;
}

// Structural invariants every loaded model keeps (also checked by the fuzz target).
void expectConsistent(const Model& model) {
    ASSERT_FALSE(model.vertices.empty());
    EXPECT_LE(model.vertices.size(), maxVertices);
    EXPECT_LE(model.indices.size(), maxIndices);
    EXPECT_LE(model.ranges.size(), maxDrawRanges);
    for (const std::uint32_t index : model.indices) {
        ASSERT_LT(index, model.vertices.size());
    }
    for (const DrawRange& range : model.ranges) {
        EXPECT_GT(range.indexCount, 0U);
        EXPECT_EQ(range.indexCount % 3, 0U);
        EXPECT_LE(std::size_t{range.firstIndex} + range.indexCount, model.indices.size());
        EXPECT_LT(range.material, model.materials.size());
    }
    for (const Part& part : model.parts) {
        EXPECT_LE(part.firstRange + part.rangeCount, model.ranges.size());
    }
    for (const Material& material : model.materials) {
        if (material.texture) {
            EXPECT_LT(*material.texture, model.textures.size());
        }
    }
}

TEST(GltfModelTest, TheChesterMModelLoads) {
    const auto glb = readAsset(QStringLiteral("models/chester-m.glb"));
    ASSERT_GT(glb.size(), 1000U) << "Git LFS file not checked out?";
    const auto model = loadGltfModel(glb);
    ASSERT_TRUE(model.has_value()) << model.error().detail;
    expectConsistent(*model);
    EXPECT_EQ(model->vertices.size(), 13168U);
    EXPECT_EQ(model->indices.size(), 28404U);
    EXPECT_EQ(model->parts.size(), 43U);
    EXPECT_EQ(model->ranges.size(), 80U);
    EXPECT_EQ(model->materials.size(), 19U);
    ASSERT_EQ(model->textures.size(), 1U);
    EXPECT_EQ(model->textures.front().size(), QSize(1839, 2627));
    EXPECT_EQ(model->textures.front().format(), QImage::Format_RGBA8888);
    // The board: two primitives, the top one with the silkscreen texture.
    const std::size_t board = model->findPart("board").value_or(model->parts.size());
    ASSERT_LT(board, model->parts.size());
    const Part& part = model->parts.at(board);
    EXPECT_EQ(part.rangeCount, 2U);
    EXPECT_TRUE(model->materials.at(model->ranges.at(part.firstRange).material).texture);
    // The parts the wizard views highlight.
    for (const char* name :
         {"swd_app", "swd_lte", "swd_lrw", "conn_battery", "cable_app_red_wire"}) {
        EXPECT_TRUE(model->findPart(name).has_value()) << name;
    }
    EXPECT_FALSE(model->findPart("no-such-part").has_value());
    // CHESTER-M is 93 x 133 mm (X x Z), a few millimetres high.
    // (X also includes the J-Link cables beside the board.)
    EXPECT_GE(model->boundsMax[0] - model->boundsMin[0], 0.09F);
    EXPECT_LE(model->boundsMax[0] - model->boundsMin[0], 0.12F);
    EXPECT_NEAR(model->boundsMax[2] - model->boundsMin[2], 0.133, 0.01);
    EXPECT_LT(model->boundsMax[1] - model->boundsMin[1], 0.05F);
    for (const Vertex& vertex : model->vertices) {
        const float length = std::hypot(vertex.normal[0], vertex.normal[1], vertex.normal[2]);
        ASSERT_NEAR(length, 1.0F, 1e-3F);
    }
}

TEST(GltfModelTest, ATriangleLoadsWithItsNodeTransform) {
    GlbBuilder builder;
    const int mesh = builder.addMesh(QJsonArray{builder.trianglePrimitive(true)});
    // Translated by (1, 2, 3) and scaled by 2 in X: positions move, normals stay unit length.
    builder.addNode(QJsonObject{{"name", "moved"},
                                {"mesh", mesh},
                                {"translation", QJsonArray{1, 2, 3}},
                                {"scale", QJsonArray{2, 1, 1}}});
    const auto model = loadGltfModel(builder.build());
    ASSERT_TRUE(model.has_value()) << model.error().detail;
    expectConsistent(*model);
    ASSERT_EQ(model->vertices.size(), 3U);
    EXPECT_EQ(model->vertices[1].position, (std::array<float, 3>{3.0F, 2.0F, 3.0F}));
    EXPECT_EQ(model->vertices[2].position, (std::array<float, 3>{1.0F, 2.0F, 4.0F}));
    EXPECT_EQ(model->vertices[0].normal, (std::array<float, 3>{0.0F, 1.0F, 0.0F}));
    EXPECT_EQ(model->vertices[1].uv, (std::array<float, 2>{1.0F, 0.0F}));
    EXPECT_EQ(model->indices, (std::vector<std::uint32_t>{0, 1, 2}));
    ASSERT_EQ(model->parts.size(), 1U);
    EXPECT_EQ(model->parts[0].name, "moved");
    // No material in the file: a default one.
    ASSERT_EQ(model->materials.size(), 1U);
    EXPECT_FALSE(model->materials[0].texture.has_value());
    EXPECT_EQ(model->boundsMin, (std::array<float, 3>{1.0F, 2.0F, 3.0F}));
    EXPECT_EQ(model->boundsMax, (std::array<float, 3>{3.0F, 2.0F, 4.0F}));
}

TEST(GltfModelTest, ChildNodesUseTheParentTransform) {
    GlbBuilder builder;
    const int mesh = builder.addMesh(QJsonArray{builder.trianglePrimitive()});
    builder.addNode(QJsonObject{{"name", "child"}, {"mesh", mesh}});
    builder.addNode(QJsonObject{
        {"name", "group"}, {"children", QJsonArray{0}}, {"translation", QJsonArray{0, 0, -1}}});
    const auto model = loadGltfModel(builder.build());
    ASSERT_TRUE(model.has_value()) << model.error().detail;
    EXPECT_EQ(model->parts.size(), 1U); // the group has no mesh
    EXPECT_EQ(model->vertices[2].position, (std::array<float, 3>{0.0F, 0.0F, 0.0F}));
}

TEST(GltfModelTest, NonIndexedAndOtherIndexTypesLoad) {
    GlbBuilder builder;
    const int positions = builder.addFloats({0, 0, 0, 1, 0, 0, 0, 0, 1}, "VEC3", 3);
    const int normals = builder.addFloats({0, 1, 0, 0, 1, 0, 0, 1, 0}, "VEC3", 3);
    const QJsonObject attributes{{"POSITION", positions}, {"NORMAL", normals}};
    const int bytes = builder.addAccessor(builder.addView(std::vector<std::uint8_t>{2, 1, 0, 0}),
                                          test::componentByte, 3, "SCALAR");
    const int ints = builder.addAccessor(builder.addView(std::vector<std::uint32_t>{1, 2, 0}),
                                         test::componentInt, 3, "SCALAR");
    const int mesh =
        builder.addMesh(QJsonArray{QJsonObject{{"attributes", attributes}},
                                   QJsonObject{{"attributes", attributes}, {"indices", bytes}},
                                   QJsonObject{{"attributes", attributes}, {"indices", ints}}});
    builder.addNode(QJsonObject{{"mesh", mesh}});
    const auto model = loadGltfModel(builder.build());
    ASSERT_TRUE(model.has_value()) << model.error().detail;
    expectConsistent(*model);
    EXPECT_EQ(model->indices, (std::vector<std::uint32_t>{0, 1, 2, 5, 4, 3, 7, 8, 6}));
    EXPECT_EQ(model->ranges.size(), 3U);
    EXPECT_EQ(model->parts[0].name, ""); // unnamed node
}

TEST(GltfModelTest, NormalizedTextureCoordinatesLoad) {
    GlbBuilder builder;
    const int positions = builder.addFloats({0, 0, 0, 1, 0, 0, 0, 0, 1}, "VEC3", 3);
    const int normals = builder.addFloats({0, 1, 0, 0, 1, 0, 0, 1, 0}, "VEC3", 3);
    const int uvs =
        builder.addAccessor(builder.addView(std::vector<std::uint16_t>{0, 65535, 65535, 0, 0, 0}),
                            test::componentShort, 3, "VEC2", true);
    const int mesh = builder.addMesh(QJsonArray{QJsonObject{
        {"attributes",
         QJsonObject{{"POSITION", positions}, {"NORMAL", normals}, {"TEXCOORD_0", uvs}}}}});
    builder.addNode(QJsonObject{{"mesh", mesh}});
    const auto model = loadGltfModel(builder.build());
    ASSERT_TRUE(model.has_value()) << model.error().detail;
    EXPECT_EQ(model->vertices[0].uv, (std::array<float, 2>{0.0F, 1.0F}));
    EXPECT_EQ(model->vertices[1].uv, (std::array<float, 2>{1.0F, 0.0F}));
}

TEST(GltfModelTest, MaterialsKeepBaseColourAndTexture) {
    GlbBuilder builder;
    const int plain = builder.addMaterial(
        QJsonObject{{"name", "orange"},
                    {"doubleSided", true},
                    {"pbrMetallicRoughness",
                     QJsonObject{{"baseColorFactor", QJsonArray{1.0, 0.5, 0.25, 1.0}}}}});
    const int textured = builder.addTexturedMaterial(png(8, 4));
    const int mesh = builder.addMesh(QJsonArray{builder.trianglePrimitive(false, plain),
                                                builder.trianglePrimitive(true, textured)});
    builder.addNode(QJsonObject{{"name", "part"}, {"mesh", mesh}});
    const auto model = loadGltfModel(builder.build());
    ASSERT_TRUE(model.has_value()) << model.error().detail;
    expectConsistent(*model);
    ASSERT_EQ(model->materials.size(), 2U);
    EXPECT_EQ(model->materials[0].name, "orange");
    EXPECT_EQ(model->materials[0].baseColor, (std::array<float, 4>{1.0F, 0.5F, 0.25F, 1.0F}));
    EXPECT_TRUE(model->materials[0].doubleSided);
    EXPECT_FALSE(model->materials[0].texture.has_value());
    ASSERT_EQ(model->materials[1].texture, std::optional<std::size_t>(0));
    EXPECT_EQ(model->materials[1].baseColor, (std::array<float, 4>{1.0F, 1.0F, 1.0F, 1.0F}));
    ASSERT_EQ(model->textures.size(), 1U);
    EXPECT_EQ(model->textures[0].size(), QSize(8, 4));
    EXPECT_EQ(model->textures[0].pixelColor(0, 0), QColor(200, 100, 50));
    EXPECT_EQ(model->ranges[0].material, 0U);
    EXPECT_EQ(model->ranges[1].material, 1U);
}

// A texture larger than Qt's threaded-conversion threshold (2 x 65 536 px) is converted in strips
// on the calling thread (gltf_model.cpp toRgba8888): every pixel, odd width, same as one
// conversion.
TEST(GltfModelTest, LargeTextureConvertsEveryPixel) {
    QImage source(701, 401, QImage::Format_ARGB32);
    for (int y = 0; y < source.height(); ++y) {
        for (int x = 0; x < source.width(); ++x) {
            source.setPixelColor(x, y, QColor(x % 256, y % 256, (x + y) % 256, 255 - (x % 128)));
        }
    }
    QByteArray bytes;
    QBuffer buffer(&bytes);
    ASSERT_TRUE(buffer.open(QIODevice::WriteOnly));
    ASSERT_TRUE(source.save(&buffer, "PNG"));
    GlbBuilder builder;
    const int textured = builder.addTexturedMaterial(bytes);
    const int mesh = builder.addMesh(QJsonArray{builder.trianglePrimitive(true, textured)});
    builder.addNode(QJsonObject{{"name", "part"}, {"mesh", mesh}});
    const auto model = loadGltfModel(builder.build());
    ASSERT_TRUE(model.has_value()) << model.error().detail;
    ASSERT_EQ(model->textures.size(), 1U);
    const QImage& texture = model->textures[0];
    EXPECT_EQ(texture.format(), QImage::Format_RGBA8888);
    EXPECT_EQ(texture, source.convertToFormat(QImage::Format_RGBA8888));
}

// cgltf reads JSON numbers with '.' whatever the process locale (QGuiApplication sets it from the
// system: a decimal comma in Czech, German, Polish and Slovak).
TEST(GltfModelTest, NumbersDoNotDependOnTheLocale) {
    const std::string previous = std::setlocale(LC_NUMERIC, nullptr);
    bool found = false;
    for (const char* name : {"cs_CZ.UTF-8", "de_DE.UTF-8", "pl_PL.UTF-8", "sk_SK.UTF-8"}) {
        if (std::setlocale(LC_NUMERIC, name) != nullptr) {
            found = true;
            break;
        }
    }
    if (!found) {
        GTEST_SKIP() << "no locale with a decimal comma installed";
    }
    GlbBuilder builder;
    const int material = builder.addMaterial(
        QJsonObject{{"pbrMetallicRoughness",
                     QJsonObject{{"baseColorFactor", QJsonArray{0.25, 0.5, 0.75, 1.0}}}}});
    const int mesh = builder.addMesh(QJsonArray{builder.trianglePrimitive(false, material)});
    builder.addNode(QJsonObject{{"mesh", mesh}, {"translation", QJsonArray{0.5, 0, 0}}});
    const auto model = loadGltfModel(builder.build());
    std::setlocale(LC_NUMERIC, previous.c_str());
    ASSERT_TRUE(model.has_value()) << model.error().detail;
    EXPECT_EQ(model->materials[0].baseColor, (std::array<float, 4>{0.25F, 0.5F, 0.75F, 1.0F}));
    EXPECT_EQ(model->vertices[0].position, (std::array<float, 3>{0.5F, 0.0F, 0.0F}));
}

// ---- limits -------------------------------------------------------------------------------------

TEST(GltfModelLimitsTest, FileSize) {
    expectRejected(std::vector<std::byte>(maxFileBytes + 1), "larger than 3145728 bytes");
}

TEST(GltfModelLimitsTest, Vertices) {
    const std::size_t count = maxVertices + 3; // a multiple of 3: a valid non-indexed list
    GlbBuilder builder;
    std::vector<float> positions(count * 3, 0.0F);
    std::vector<float> normals(count * 3, 0.0F);
    for (std::size_t i = 0; i < count; ++i) {
        normals[(i * 3) + 1] = 1.0F;
    }
    const int mesh = builder.addMesh(QJsonArray{QJsonObject{
        {"attributes", QJsonObject{{"POSITION", builder.addFloats(positions, "VEC3", 3)},
                                   {"NORMAL", builder.addFloats(normals, "VEC3", 3)}}}}});
    builder.addNode(QJsonObject{{"mesh", mesh}});
    expectRejected(builder.build(), "more than 90000 vertices");
}

TEST(GltfModelLimitsTest, VerticesCountOverAllNodes) {
    // Half the limit plus one, used by two nodes: the emitted total is over the limit.
    const std::size_t count = (maxVertices / 2) + 3;
    GlbBuilder builder;
    std::vector<float> positions(count * 3, 0.0F);
    std::vector<float> normals(count * 3, 1.0F);
    const int mesh = builder.addMesh(QJsonArray{QJsonObject{
        {"attributes", QJsonObject{{"POSITION", builder.addFloats(positions, "VEC3", 3)},
                                   {"NORMAL", builder.addFloats(normals, "VEC3", 3)}}}}});
    builder.addNode(QJsonObject{{"mesh", mesh}});
    EXPECT_TRUE(loadGltfModel(builder.build()).has_value());
    builder.addNode(QJsonObject{{"mesh", mesh}});
    expectRejected(builder.build(), "more than 90000 vertices");
}

TEST(GltfModelLimitsTest, Indices) {
    GlbBuilder builder;
    const int positions = builder.addFloats({0, 0, 0, 1, 0, 0, 0, 0, 1}, "VEC3", 3);
    const int normals = builder.addFloats({0, 1, 0, 0, 1, 0, 0, 1, 0}, "VEC3", 3);
    const int indices = builder.addIndices(std::vector<std::uint16_t>(maxIndices + 3, 0));
    const int mesh = builder.addMesh(QJsonArray{
        QJsonObject{{"attributes", QJsonObject{{"POSITION", positions}, {"NORMAL", normals}}},
                    {"indices", indices}}});
    builder.addNode(QJsonObject{{"mesh", mesh}});
    expectRejected(builder.build(), "more than 270000 indices");
}

TEST(GltfModelLimitsTest, Nodes) {
    GlbBuilder builder;
    builder.addTriangleNode();
    for (std::size_t i = 1; i < maxNodes; ++i) {
        builder.addNode(QJsonObject{{"name", "empty"}});
    }
    EXPECT_TRUE(loadGltfModel(builder.build()).has_value());
    builder.addNode(QJsonObject{{"name", "one-too-many"}});
    expectRejected(builder.build(), "more than 512 nodes");
}

TEST(GltfModelLimitsTest, DrawRanges) {
    GlbBuilder builder;
    const QJsonObject primitive = builder.trianglePrimitive();
    QJsonArray primitives;
    for (std::size_t i = 0; i <= maxDrawRanges; ++i) {
        primitives.append(primitive);
    }
    builder.addNode(QJsonObject{{"mesh", builder.addMesh(primitives)}});
    expectRejected(builder.build(), "more than 1024 primitives");
}

TEST(GltfModelLimitsTest, Materials) {
    GlbBuilder builder;
    builder.addTriangleNode();
    for (std::size_t i = 0; i <= maxMaterials; ++i) {
        builder.addMaterial(QJsonObject{{"name", "m"}});
    }
    expectRejected(builder.build(), "more than 64 materials");
}

TEST(GltfModelLimitsTest, Images) {
    GlbBuilder builder;
    builder.addTriangleNode();
    for (std::size_t i = 0; i <= maxTextures; ++i) {
        builder.addTexturedMaterial(png(1, 1));
    }
    expectRejected(builder.build(), "more than 4 images");
}

TEST(GltfModelLimitsTest, TextureBytes) {
    GlbBuilder builder;
    QByteArray big = png(1, 1);
    big.append(QByteArray(static_cast<qsizetype>(maxTextureBytes), '\0'));
    const int material = builder.addTexturedMaterial(big);
    builder.addTriangleNode("part", true, material);
    expectRejected(builder.build(), "larger than 1048576 bytes");
}

TEST(GltfModelLimitsTest, TextureSize) {
    for (const auto& [width, height] : std::vector<std::pair<int, int>>{
             {maxTextureSide + 1, 1}, {1, maxTextureSide + 1}, {4096, 2049}}) {
        GlbBuilder builder;
        const int material = builder.addTexturedMaterial(png(width, height));
        builder.addTriangleNode("part", true, material);
        expectRejected(builder.build(), "a texture image is " + std::to_string(width) + " x " +
                                            std::to_string(height) + " px");
    }
}

TEST(GltfModelLimitsTest, NameLength) {
    GlbBuilder builder;
    builder.addTriangleNode(QString(static_cast<qsizetype>(maxNameBytes), u'n'));
    EXPECT_TRUE(loadGltfModel(builder.build()).has_value());
    GlbBuilder tooLong;
    tooLong.addTriangleNode(QString(static_cast<qsizetype>(maxNameBytes + 1), u'n'));
    expectRejected(tooLong.build(), "node name longer than 128 bytes");
}

// ---- malformed input ----------------------------------------------------------------------------

TEST(GltfModelMalformedTest, NotAGlb) {
    expectRejected({}, "data too short");
    expectRejected(std::vector<std::byte>(11), "data too short");
    const QByteArray json = R"({"asset":{"version":"2.0"}})";
    std::vector<std::byte> text;
    for (const char c : json) {
        text.push_back(static_cast<std::byte>(c));
    }
    expectRejected(text, "not a binary glTF");
    expectRejected(test::assembleGlb(json, {}, false, 1), "glTF 1.0");
    expectRejected(test::assembleGlb(json, {}, false, 3), "not a binary glTF");
    expectRejected(test::assembleGlb("{\"asset\":", {}), "invalid JSON");
}

TEST(GltfModelMalformedTest, TruncatedModel) {
    const auto glb = readAsset(QStringLiteral("models/chester-m.glb"));
    for (const std::size_t size : {std::size_t{0}, std::size_t{12}, std::size_t{20},
                                   std::size_t{100}, glb.size() / 2, glb.size() - 1}) {
        const std::span<const std::byte> part(glb.data(), size);
        EXPECT_FALSE(loadGltfModel(part).has_value()) << size;
    }
}

TEST(GltfModelMalformedTest, CorruptBytesNeverCrash) {
    // Bytes all over the file flipped in turn: each result is a consistent model or an error.
    auto glb = readAsset(QStringLiteral("models/chester-m.glb"));
    for (std::size_t at = 0; at < glb.size(); at += 19997) {
        auto copy = glb;
        copy[at] ^= std::byte{0xA5};
        const auto model = loadGltfModel(copy);
        if (model) {
            expectConsistent(*model);
        }
    }
}

TEST(GltfModelMalformedTest, NoMesh) {
    GlbBuilder builder;
    builder.addNode(QJsonObject{{"name", "empty"}});
    builder.addView(std::vector<std::uint32_t>{0});
    expectRejected(builder.build(), "the file has no mesh");
}

TEST(GltfModelMalformedTest, IndexOutOfRange) {
    GlbBuilder builder;
    const int positions = builder.addFloats({0, 0, 0, 1, 0, 0, 0, 0, 1}, "VEC3", 3);
    const int normals = builder.addFloats({0, 1, 0, 0, 1, 0, 0, 1, 0}, "VEC3", 3);
    const int indices = builder.addIndices({0, 1, 3});
    builder.addNode(QJsonObject{
        {"mesh", builder.addMesh(QJsonArray{QJsonObject{
                     {"attributes", QJsonObject{{"POSITION", positions}, {"NORMAL", normals}}},
                     {"indices", indices}}})}});
    expectRejected(builder.build(), "an index refers past the vertices");
}

TEST(GltfModelMalformedTest, AccessorPastItsBufferView) {
    GlbBuilder builder;
    builder.addTriangleNode();
    QJsonArray accessors = builder.root().value("accessors").toArray();
    QJsonObject first = accessors[0].toObject();
    first.insert("count", 4); // the view holds 3 positions
    accessors[0] = first;
    builder.root().insert("accessors", accessors);
    const auto model = loadGltfModel(builder.build());
    ASSERT_FALSE(model.has_value());
}

TEST(GltfModelMalformedTest, BufferViewPastTheBinChunk) {
    GlbBuilder builder;
    builder.addTriangleNode();
    QJsonArray views = builder.root().value("bufferViews").toArray();
    QJsonObject first = views[0].toObject();
    first.insert("byteOffset", 1 << 20);
    views[0] = first;
    builder.root().insert("bufferViews", views);
    EXPECT_FALSE(loadGltfModel(builder.build()).has_value());
}

TEST(GltfModelMalformedTest, BufferLargerThanTheBinChunk) {
    GlbBuilder builder;
    builder.addTriangleNode();
    builder.root().insert("buffers", QJsonArray{QJsonObject{{"byteLength", 1 << 20}}});
    expectRejected(builder.build(), "larger than the BIN chunk");
}

TEST(GltfModelMalformedTest, UnsupportedPrimitives) {
    {
        GlbBuilder builder;
        QJsonObject primitive = builder.trianglePrimitive();
        primitive.insert("mode", 0); // points
        builder.addNode(QJsonObject{{"mesh", builder.addMesh(QJsonArray{primitive})}});
        expectRejected(builder.build(), "only triangle-list primitives");
    }
    {
        GlbBuilder builder;
        const int positions = builder.addFloats({0, 0, 0, 1, 0, 0, 0, 0, 1}, "VEC3", 3);
        builder.addNode(
            QJsonObject{{"mesh", builder.addMesh(QJsonArray{QJsonObject{
                                     {"attributes", QJsonObject{{"POSITION", positions}}}}})}});
        expectRejected(builder.build(), "no POSITION or NORMAL");
    }
    {
        GlbBuilder builder;
        const int positions = builder.addAccessor(builder.addView(std::vector<std::uint16_t>(9, 0)),
                                                  test::componentShort, 3, "VEC3");
        const int normals = builder.addFloats({0, 1, 0, 0, 1, 0, 0, 1, 0}, "VEC3", 3);
        builder.addNode(QJsonObject{
            {"mesh",
             builder.addMesh(QJsonArray{QJsonObject{
                 {"attributes", QJsonObject{{"POSITION", positions}, {"NORMAL", normals}}}}})}});
        expectRejected(builder.build(), "POSITION and NORMAL must be float VEC3");
    }
}

TEST(GltfModelMalformedTest, NonFiniteValues) {
    GlbBuilder builder;
    const float nan = std::nanf("");
    const int positions = builder.addFloats({0, 0, 0, nan, 0, 0, 0, 0, 1}, "VEC3", 3);
    const int normals = builder.addFloats({0, 1, 0, 0, 1, 0, 0, 1, 0}, "VEC3", 3);
    builder.addNode(QJsonObject{
        {"mesh",
         builder.addMesh(QJsonArray{QJsonObject{
             {"attributes", QJsonObject{{"POSITION", positions}, {"NORMAL", normals}}}}})}});
    expectRejected(builder.build(), "not finite");
}

TEST(GltfModelMalformedTest, ZeroScaleNode) {
    GlbBuilder builder;
    const int mesh = builder.addMesh(QJsonArray{builder.trianglePrimitive()});
    builder.addNode(QJsonObject{{"mesh", mesh}, {"scale", QJsonArray{0, 1, 1}}});
    expectRejected(builder.build(), "cannot be inverted");
}

TEST(GltfModelMalformedTest, BadTextures) {
    {
        GlbBuilder builder;
        const int material = builder.addTexturedMaterial(png(2, 2), "image/jpeg");
        builder.addTriangleNode("part", true, material);
        expectRejected(builder.build(), "not a PNG");
    }
    {
        GlbBuilder builder;
        const int material = builder.addTexturedMaterial(QByteArray("not a png at all"));
        builder.addTriangleNode("part", true, material);
        expectRejected(builder.build(), "not a valid PNG");
    }
    {
        // A truncated PNG: the header (size) is readable, the pixels are not.
        GlbBuilder builder;
        const int material = builder.addTexturedMaterial(png(64, 64).left(40));
        builder.addTriangleNode("part", true, material);
        EXPECT_FALSE(loadGltfModel(builder.build()).has_value());
    }
    {
        GlbBuilder builder;
        builder.addView(std::vector<std::uint8_t>{0});
        builder.root().insert(
            "images", QJsonArray{QJsonObject{{"bufferView", 0}, {"mimeType", "image/png"}}});
        builder.root().insert("textures", QJsonArray{QJsonObject{{"source", 0}}});
        builder.addMaterial(QJsonObject{
            {"pbrMetallicRoughness",
             QJsonObject{{"baseColorTexture", QJsonObject{{"index", 0}, {"texCoord", 1}}}}}});
        builder.addTriangleNode("part", true, 0);
        expectRejected(builder.build(), "another UV set");
    }
}

// ---- external data and extensions --------------------------------------------------------------

TEST(GltfModelSecurityTest, BufferWithUriIsRejected) {
    for (const char* uri :
         {"model.bin", "/etc/passwd", "data:application/octet-stream;base64,AAAA"}) {
        GlbBuilder builder;
        builder.addTriangleNode();
        builder.root().insert(
            "buffers",
            QJsonArray{QJsonObject{{"byteLength", static_cast<qint64>(builder.bin().size())},
                                   {"uri", uri}}});
        expectRejected(builder.build(), "a buffer refers to a URI");
    }
}

TEST(GltfModelSecurityTest, SecondBufferIsRejected) {
    GlbBuilder builder;
    builder.addTriangleNode();
    builder.root().insert(
        "buffers",
        QJsonArray{QJsonObject{{"byteLength", static_cast<qint64>(builder.bin().size())}},
                   QJsonObject{{"byteLength", 4}, {"uri", "more.bin"}}});
    expectRejected(builder.build(), "exactly one buffer");
}

TEST(GltfModelSecurityTest, ImageWithUriIsRejected) {
    GlbBuilder builder;
    builder.addTriangleNode();
    builder.root().insert("images", QJsonArray{QJsonObject{{"uri", "texture.png"}}});
    expectRejected(builder.build(), "an image refers to a URI");
}

TEST(GltfModelSecurityTest, RequiredExtensionsAreRejected) {
    for (const char* extension : {"KHR_draco_mesh_compression", "EXT_meshopt_compression",
                                  "KHR_texture_basisu", "KHR_mesh_quantization"}) {
        GlbBuilder builder;
        builder.addTriangleNode();
        builder.root().insert("extensionsUsed", QJsonArray{extension});
        builder.root().insert("extensionsRequired", QJsonArray{extension});
        expectRejected(builder.build(), std::string("required extension \"") + extension);
    }
}

TEST(GltfModelSecurityTest, DracoWithoutRequiredIsRejected) {
    GlbBuilder builder;
    QJsonObject primitive = builder.trianglePrimitive();
    primitive.insert("extensions",
                     QJsonObject{{"KHR_draco_mesh_compression",
                                  QJsonObject{{"bufferView", 0},
                                              {"attributes", QJsonObject{{"POSITION", 0}}}}}});
    builder.addNode(QJsonObject{{"mesh", builder.addMesh(QJsonArray{primitive})}});
    builder.root().insert("extensionsUsed", QJsonArray{"KHR_draco_mesh_compression"});
    expectRejected(builder.build(), "Draco compression is not supported");
}

TEST(GltfModelSecurityTest, SparseAccessorsAreRejected) {
    GlbBuilder builder;
    builder.addTriangleNode();
    const int indices = builder.addView(std::vector<std::uint16_t>{0, 0});
    const int values = builder.addView(std::vector<float>{0, 0, 0});
    QJsonArray accessors = builder.root().value("accessors").toArray();
    QJsonObject first = accessors[0].toObject();
    first.insert("sparse", QJsonObject{{"count", 1},
                                       {"indices", QJsonObject{{"bufferView", indices},
                                                               {"componentType", 5123}}},
                                       {"values", QJsonObject{{"bufferView", values}}}});
    accessors[0] = first;
    builder.root().insert("accessors", accessors);
    expectRejected(builder.build(), "sparse accessors are not supported");
}

TEST(GltfModelSecurityTest, AnimationsAreRejected) {
    GlbBuilder builder;
    builder.addTriangleNode();
    const int times = builder.addFloats({0, 1}, "SCALAR", 1);
    const int moves = builder.addFloats({0, 0, 0, 1, 1, 1}, "VEC3", 3);
    builder.root().insert(
        "animations",
        QJsonArray{QJsonObject{
            {"samplers", QJsonArray{QJsonObject{{"input", times}, {"output", moves}}}},
            {"channels", QJsonArray{QJsonObject{
                             {"sampler", 0},
                             {"target", QJsonObject{{"node", 0}, {"path", "translation"}}}}}}}});
    expectRejected(builder.build(), "animations and skins are not supported");
}

// The seeds of gltf_model_fuzz: a rejected or cut one would fuzz only the header checks.
TEST(GltfModelFuzzSeeds, AreAcceptedAndCoverTheModelKinds) {
    bool textured = false;
    bool untextured = false;
    bool severalParts = false;
    bool severalMaterials = false;
    for (const test::GlbSeed& seed : test::glbSeeds()) {
        EXPECT_LE(seed.glb.size(), test::fuzzMaxLen) << seed.name;
        const auto model = loadGltfModel(seed.glb);
        ASSERT_TRUE(model) << seed.name << ": " << model.error().detail;
        (model->textures.empty() ? untextured : textured) = true;
        severalParts = severalParts || model->parts.size() > 1;
        severalMaterials = severalMaterials || model->materials.size() > 2;
    }
    EXPECT_TRUE(textured && untextured && severalParts && severalMaterials);
}

} // namespace
} // namespace hwio::gui::model3d
