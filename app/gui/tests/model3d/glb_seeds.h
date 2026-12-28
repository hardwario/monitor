#pragma once

// Seed models of the fuzz target gltf_model_fuzz (plan 0074): small valid .glb files built with
// glb_builder.h, so that no binary corpus is committed. app/gui/fuzz/gltf_model_seeds.cpp writes
// them to the build tree; gltf_model_test.cpp checks that the loader accepts each of them and that
// they fit into the fuzzer's -max_len.

#include "glb_builder.h"

#include <QBuffer>
#include <QByteArray>
#include <QColor>
#include <QIODevice>
#include <QImage>
#include <QJsonArray>
#include <QJsonObject>
#include <QStringLiteral>

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace hwio::gui::model3d::test {

inline constexpr std::size_t fuzzMaxLen = 65536; // -max_len of gltf_model_fuzz

struct GlbSeed {
    std::string name;
    std::vector<std::byte> glb;
};

// A `side` x `side` PNG with a different colour in every pixel; empty when Qt cannot write it.
inline QByteArray seedPng(int side) {
    QImage image(side, side, QImage::Format_RGB32);
    for (int y = 0; y < side; ++y) {
        for (int x = 0; x < side; ++x) {
            image.setPixelColor(x, y, QColor(255 * x / side, 255 * y / side, 128));
        }
    }
    QByteArray bytes;
    QBuffer buffer(&bytes);
    if (!buffer.open(QIODevice::WriteOnly) || !image.save(&buffer, "PNG")) {
        return {};
    }
    return bytes;
}

inline QJsonObject colorMaterial(double red, double green, double blue) {
    return QJsonObject{{"pbrMetallicRoughness",
                        QJsonObject{{"baseColorFactor", QJsonArray{red, green, blue, 1.0}}}}};
}

inline std::vector<GlbSeed> glbSeeds() {
    std::vector<GlbSeed> seeds;
    {
        GlbBuilder glb; // indexed, 16-bit indices, no material
        glb.addTriangleNode();
        seeds.push_back({.name = "indexed", .glb = glb.build()});
    }
    {
        GlbBuilder glb; // no index accessor
        QJsonObject primitive = glb.trianglePrimitive();
        primitive.remove(QStringLiteral("indices"));
        glb.addNode(QJsonObject{{"name", "part"}, {"mesh", glb.addMesh(QJsonArray{primitive})}});
        seeds.push_back({.name = "non-indexed", .glb = glb.build()});
    }
    {
        GlbBuilder glb; // 8-bit and 32-bit indices
        QJsonObject bytes = glb.trianglePrimitive();
        bytes[QStringLiteral("indices")] = glb.addAccessor(
            glb.addView(std::vector<std::uint8_t>{0, 1, 2}), componentByte, 3, "SCALAR");
        QJsonObject words = glb.trianglePrimitive();
        words[QStringLiteral("indices")] = glb.addAccessor(
            glb.addView(std::vector<std::uint32_t>{2, 1, 0}), componentInt, 3, "SCALAR");
        glb.addNode(QJsonObject{{"name", "part"}, {"mesh", glb.addMesh(QJsonArray{bytes, words})}});
        seeds.push_back({.name = "index-types", .glb = glb.build()});
    }
    {
        GlbBuilder glb; // a PNG base colour texture
        const int material = glb.addTexturedMaterial(seedPng(8));
        glb.addTriangleNode("board", true, material);
        seeds.push_back({.name = "textured", .glb = glb.build()});
    }
    {
        GlbBuilder glb; // a node tree with every kind of transform, two nodes sharing a mesh
        const int mesh = glb.addMesh(QJsonArray{glb.trianglePrimitive()});
        const int moved =
            glb.addNode(QJsonObject{{"name", "moved"},
                                    {"mesh", mesh},
                                    {"translation", QJsonArray{0.1, 0.2, 0.3}},
                                    {"rotation", QJsonArray{0.0, 0.7071068, 0.0, 0.7071068}},
                                    {"scale", QJsonArray{0.5, 0.5, 0.5}}});
        const int matrix = glb.addNode(
            QJsonObject{{"name", "matrix"},
                        {"mesh", mesh},
                        {"matrix", QJsonArray{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0.5, 0, 0, 1}}});
        const int parent = glb.addNode(QJsonObject{{"name", "parent"},
                                                   {"translation", QJsonArray{0, 0.01, 0}},
                                                   {"children", QJsonArray{moved, matrix}}});
        glb.root().insert(QStringLiteral("scenes"),
                          QJsonArray{QJsonObject{{"nodes", QJsonArray{parent}}}});
        glb.root().insert(QStringLiteral("scene"), 0);
        seeds.push_back({.name = "multi-node", .glb = glb.build()});
    }
    {
        GlbBuilder glb; // one mesh with a textured and two coloured primitives, a second node
        const int red = glb.addMaterial(colorMaterial(1.0, 0.0, 0.0));
        const int green = glb.addMaterial(colorMaterial(0.0, 1.0, 0.0));
        const int textured = glb.addTexturedMaterial(seedPng(4));
        const QJsonArray primitives{glb.trianglePrimitive(false, red),
                                    glb.trianglePrimitive(true, textured),
                                    glb.trianglePrimitive(false, green)};
        glb.addNode(QJsonObject{{"name", "board"}, {"mesh", glb.addMesh(primitives)}});
        glb.addTriangleNode("header", false, green);
        seeds.push_back({.name = "multi-material", .glb = glb.build()});
    }
    return seeds;
}

} // namespace hwio::gui::model3d::test
