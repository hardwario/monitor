#pragma once

// Test helper (plan 0074 S2): assembles small binary glTF (.glb) files in memory, so the loader's
// limits and error paths can be tested without binary fixtures in the repository.

#include <QByteArray>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>
#include <QString>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <span>
#include <utility>
#include <vector>

namespace hwio::gui::model3d::test {

inline constexpr int componentByte = 5121;
inline constexpr int componentShort = 5123;
inline constexpr int componentInt = 5125;
inline constexpr int componentFloat = 5126;

inline void appendLe32(std::vector<std::byte>& out, std::uint32_t value) {
    for (int shift = 0; shift < 32; shift += 8) {
        out.push_back(static_cast<std::byte>((value >> shift) & 0xFFU));
    }
}

// GLB container: header, JSON chunk (padded with spaces), BIN chunk (padded with zeros) if any.
inline std::vector<std::byte> assembleGlb(const QByteArray& json, std::span<const std::byte> bin,
                                          bool withBin = true, std::uint32_t version = 2) {
    QByteArray paddedJson = json;
    while (paddedJson.size() % 4 != 0) {
        paddedJson.append(' ');
    }
    std::vector<std::byte> paddedBin(bin.begin(), bin.end());
    while (paddedBin.size() % 4 != 0) {
        paddedBin.push_back(std::byte{0});
    }
    const std::size_t total =
        12 + 8 + static_cast<std::size_t>(paddedJson.size()) + (withBin ? 8 + paddedBin.size() : 0);
    std::vector<std::byte> out;
    out.reserve(total);
    appendLe32(out, 0x46546C67); // "glTF"
    appendLe32(out, version);
    appendLe32(out, static_cast<std::uint32_t>(total));
    appendLe32(out, static_cast<std::uint32_t>(paddedJson.size()));
    appendLe32(out, 0x4E4F534A); // "JSON"
    for (const char c : paddedJson) {
        out.push_back(static_cast<std::byte>(c));
    }
    if (withBin) {
        appendLe32(out, static_cast<std::uint32_t>(paddedBin.size()));
        appendLe32(out, 0x004E4942); // "BIN\0"
        out.insert(out.end(), paddedBin.begin(), paddedBin.end());
    }
    return out;
}

class GlbBuilder {
public:
    GlbBuilder() { m_root.insert(QStringLiteral("asset"), QJsonObject{{"version", "2.0"}}); }

    QJsonObject& root() { return m_root; }
    std::vector<std::byte>& bin() { return m_bin; }

    // Appends bytes to the BIN buffer (4-byte aligned) and a buffer view over them.
    int addView(std::span<const std::byte> data) {
        while (m_bin.size() % 4 != 0) {
            m_bin.push_back(std::byte{0});
        }
        QJsonObject view{{"buffer", 0},
                         {"byteOffset", static_cast<qint64>(m_bin.size())},
                         {"byteLength", static_cast<qint64>(data.size())}};
        m_bin.insert(m_bin.end(), data.begin(), data.end());
        return append(QStringLiteral("bufferViews"), view);
    }

    template <typename T> int addView(const std::vector<T>& values) {
        return addView(std::as_bytes(std::span(values)));
    }

    int addAccessor(int view, int componentType, std::size_t count, const QString& type,
                    bool normalized = false) {
        QJsonObject accessor{{"bufferView", view},
                             {"componentType", componentType},
                             {"count", static_cast<qint64>(count)},
                             {"type", type}};
        if (normalized) {
            accessor.insert(QStringLiteral("normalized"), true);
        }
        return append(QStringLiteral("accessors"), accessor);
    }

    int addFloats(const std::vector<float>& values, const QString& type, std::size_t perElement) {
        return addAccessor(addView(values), componentFloat, values.size() / perElement, type);
    }

    int addIndices(const std::vector<std::uint16_t>& indices) {
        return addAccessor(addView(indices), componentShort, indices.size(), "SCALAR");
    }

    // A triangle in the XZ plane (normal +Y); returns the primitive JSON (POSITION, NORMAL,
    // TEXCOORD_0 when withUv, indices).
    QJsonObject trianglePrimitive(bool withUv = false, int material = -1) {
        QJsonObject attributes{{"POSITION", addFloats({0, 0, 0, 1, 0, 0, 0, 0, 1}, "VEC3", 3)},
                               {"NORMAL", addFloats({0, 1, 0, 0, 1, 0, 0, 1, 0}, "VEC3", 3)}};
        if (withUv) {
            attributes.insert(QStringLiteral("TEXCOORD_0"),
                              addFloats({0, 0, 1, 0, 0, 1}, "VEC2", 2));
        }
        QJsonObject primitive{{"attributes", attributes}, {"indices", addIndices({0, 1, 2})}};
        if (material >= 0) {
            primitive.insert(QStringLiteral("material"), material);
        }
        return primitive;
    }

    int addMesh(const QJsonArray& primitives) {
        return append(QStringLiteral("meshes"), QJsonObject{{"primitives", primitives}});
    }

    int addNode(QJsonObject node) { return append(QStringLiteral("nodes"), std::move(node)); }

    int addMaterial(QJsonObject material) {
        return append(QStringLiteral("materials"), std::move(material));
    }

    // A PNG image in a buffer view, a texture and a material using it as base colour.
    int addTexturedMaterial(const QByteArray& png, const QString& mimeType = "image/png") {
        std::vector<std::byte> bytes(static_cast<std::size_t>(png.size()));
        std::memcpy(bytes.data(), png.constData(), bytes.size());
        const int view = addView(bytes);
        const int image = append(QStringLiteral("images"),
                                 QJsonObject{{"bufferView", view}, {"mimeType", mimeType}});
        const int texture = append(QStringLiteral("textures"), QJsonObject{{"source", image}});
        return addMaterial(
            QJsonObject{{"name", "textured"},
                        {"pbrMetallicRoughness",
                         QJsonObject{{"baseColorTexture", QJsonObject{{"index", texture}}}}}});
    }

    // One node "part" with a one-triangle mesh: the smallest valid model.
    void addTriangleNode(const QString& name = "part", bool withUv = false, int material = -1) {
        const int mesh = addMesh(QJsonArray{trianglePrimitive(withUv, material)});
        addNode(QJsonObject{{"name", name}, {"mesh", mesh}});
    }

    [[nodiscard]] std::vector<std::byte> build() const {
        QJsonObject root = m_root;
        if (!root.contains(QStringLiteral("buffers"))) {
            root.insert(QStringLiteral("buffers"),
                        QJsonArray{QJsonObject{{"byteLength", static_cast<qint64>(m_bin.size())}}});
        }
        return assembleGlb(QJsonDocument(root).toJson(QJsonDocument::Compact), m_bin);
    }

private:
    int append(const QString& key, QJsonObject value) {
        QJsonArray array = m_root.value(key).toArray();
        array.append(std::move(value));
        m_root.insert(key, array);
        return static_cast<int>(array.size() - 1);
    }

    QJsonObject m_root;
    std::vector<std::byte> m_bin;
};

} // namespace hwio::gui::model3d::test
