// Plan 0074 S2: the view files of the wizard 3D models (<slot>.view.json) - the four CHESTER-M
// files, every limit and malformed input.

#include "hwio/core/error.h"
#include "model3d/gltf_model.h"
#include "model3d/orbit_camera.h"
#include "model3d/view_spec.h"

#include <QByteArray>
#include <QFile>
#include <QIODevice>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>
#include <QSizeF>
#include <QString>
#include <QStringLiteral>
#include <QVector3D>
#include <QtTypes>

#include <gtest/gtest.h>

#include <cstddef>
#include <expected>
#include <span>
#include <string>
#include <vector>

namespace hwio::gui::model3d {
namespace {

const std::vector<QString> viewSlots{
    QStringLiteral("chester-app-cable"), QStringLiteral("chester-lte-cable"),
    QStringLiteral("chester-lrw-cable"), QStringLiteral("chester-power")};

QByteArray readWizardFile(const QString& name) {
    QFile file(QStringLiteral(HWIO_GUI_ASSETS_DIR "/wizard/") + name);
    EXPECT_TRUE(file.open(QIODevice::ReadOnly)) << file.fileName().toStdString();
    return file.readAll();
}

std::span<const std::byte> bytesOf(const QByteArray& bytes) {
    return std::as_bytes(std::span(bytes.constData(), static_cast<std::size_t>(bytes.size())));
}

// A valid view file to modify.
QJsonObject validView() {
    return QJsonObject{{"device", "chester-m"},
                       {"camera", QJsonObject{{"target", QJsonArray{0.0, 0.0, 0.0}},
                                              {"yaw", 10},
                                              {"pitch", 45},
                                              {"distance", 0.1},
                                              {"fovY", 20}}},
                       {"highlight", QJsonArray{"swd_app"}},
                       {"labels", QJsonArray{QJsonObject{{"id", "app"},
                                                         {"point", QJsonArray{0.01, 0.002, -0.03}},
                                                         {"normal", QJsonArray{0, 2, 0}},
                                                         {"highlight", true}}}}};
}

std::expected<ViewSpec, hwio::Error> parse(const QJsonObject& object) {
    const QByteArray json = QJsonDocument(object).toJson();
    return parseViewSpec(bytesOf(json));
}

void expectRejected(const QJsonObject& object, const std::string& text) {
    const auto spec = parse(object);
    ASSERT_FALSE(spec.has_value()) << "expected a rejection containing: " << text;
    EXPECT_NE(spec.error().detail.find(text), std::string::npos) << spec.error().detail;
}

// Replaces object[key] (key may be "camera.<field>").
QJsonObject with(QJsonObject object, const QString& key, const QJsonValue& value) {
    if (key.startsWith(QStringLiteral("camera."))) {
        QJsonObject camera = object.value(QStringLiteral("camera")).toObject();
        if (value.isUndefined()) {
            camera.remove(key.mid(7));
        } else {
            camera.insert(key.mid(7), value);
        }
        object.insert(QStringLiteral("camera"), camera);
    } else if (value.isUndefined()) {
        object.remove(key);
    } else {
        object.insert(key, value);
    }
    return object;
}

TEST(ViewSpecTest, TheChesterMViewFilesParse) {
    for (const QString& slot : viewSlots) {
        const QByteArray json = readWizardFile(slot + QStringLiteral(".view.json"));
        const auto spec = parseViewSpec(bytesOf(json));
        ASSERT_TRUE(spec.has_value()) << slot.toStdString() << ": " << spec.error().detail;
        EXPECT_EQ(spec->device, "chester-m");
        EXPECT_FALSE(spec->highlight.empty());
    }
    const QByteArray json = readWizardFile(QStringLiteral("chester-app-cable.view.json"));
    const auto app = parseViewSpec(bytesOf(json));
    ASSERT_TRUE(app.has_value());
    EXPECT_EQ(app->camera.target, QVector3D(-0.0365F, 0.004F, -0.02F));
    EXPECT_EQ(app->camera.yaw, -8.0F);
    EXPECT_EQ(app->camera.pitch, 62.0F);
    EXPECT_EQ(app->camera.distance, 0.1F);
    EXPECT_EQ(app->camera.fovY, 18.0F);
    EXPECT_EQ(app->highlight, (std::vector<std::string>{"swd_app"}));
    ASSERT_EQ(app->labels.size(), 4U);
    EXPECT_EQ(app->labels[1].id, "app");
    EXPECT_TRUE(app->labels[1].highlight);
    EXPECT_FALSE(app->labels[0].highlight);
    EXPECT_EQ(app->labels[3].id, "red-wire");
    EXPECT_EQ(app->labels[3].point, QVector3D(-0.0505F, 0.0085F, -0.0139F));
    EXPECT_EQ(app->labels[3].normal, QVector3D(0.0F, 1.0F, 0.0F));
}

TEST(ViewSpecTest, HighlightedNodesExistInTheModel) {
    QFile file(QStringLiteral(HWIO_GUI_ASSETS_DIR "/models/chester-m.glb"));
    ASSERT_TRUE(file.open(QIODevice::ReadOnly));
    const QByteArray glb = file.readAll();
    const auto model = loadGltfModel(bytesOf(glb));
    ASSERT_TRUE(model.has_value()) << model.error().detail;
    for (const QString& slot : viewSlots) {
        const QByteArray json = readWizardFile(slot + QStringLiteral(".view.json"));
        const auto spec = parseViewSpec(bytesOf(json));
        ASSERT_TRUE(spec.has_value());
        for (const std::string& name : spec->highlight) {
            EXPECT_TRUE(model->findPart(name).has_value()) << slot.toStdString() << ": " << name;
        }
    }
}

// The 3D anchors land where tools/models/render_views.py put the 2D labels of the pictures
// (<slot>.labels.json, 960 x 540): the camera convention matches the Blender camera.
TEST(ViewSpecTest, AnchorsProjectToThePictureLabels) {
    for (const QString& slot : viewSlots) {
        const QByteArray json = readWizardFile(slot + QStringLiteral(".view.json"));
        const auto spec = parseViewSpec(bytesOf(json));
        ASSERT_TRUE(spec.has_value());
        if (!QFile::exists(QStringLiteral(HWIO_GUI_ASSETS_DIR "/wizard/") + slot +
                           QStringLiteral(".labels.json"))) {
            EXPECT_TRUE(spec->labels.empty()) << slot.toStdString(); // chester-power
            continue;
        }
        const QJsonArray pictureLabels =
            QJsonDocument::fromJson(readWizardFile(slot + QStringLiteral(".labels.json")))
                .object()
                .value(QStringLiteral("labels"))
                .toArray();
        ASSERT_EQ(static_cast<std::size_t>(pictureLabels.size()), spec->labels.size())
            << slot.toStdString();
        for (qsizetype i = 0; i < pictureLabels.size(); ++i) {
            const QJsonObject expected = pictureLabels.at(i).toObject();
            const LabelAnchor& anchor = spec->labels.at(static_cast<std::size_t>(i));
            ASSERT_EQ(expected.value(QStringLiteral("id")).toString().toStdString(), anchor.id);
            const AnchorProjection projected =
                projectAnchor(spec->camera, QSizeF(960, 540), anchor.point, anchor.normal);
            EXPECT_TRUE(projected.visible()) << slot.toStdString() << " " << anchor.id;
            EXPECT_NEAR(projected.position.x() / 960.0,
                        expected.value(QStringLiteral("x")).toDouble(), 2e-3)
                << slot.toStdString() << " " << anchor.id;
            EXPECT_NEAR(projected.position.y() / 540.0,
                        expected.value(QStringLiteral("y")).toDouble(), 2e-3)
                << slot.toStdString() << " " << anchor.id;
            EXPECT_EQ(anchor.highlight, expected.value(QStringLiteral("highlight")).toBool(false));
        }
    }
}

TEST(ViewSpecTest, DefaultsAndNormalization) {
    QJsonObject object = with(validView(), QStringLiteral("camera.fovY"), QJsonValue::Undefined);
    object.remove(QStringLiteral("highlight"));
    QJsonObject label{{"id", "board"}, {"point", QJsonArray{0, 0, 0}}};
    object.insert(QStringLiteral("labels"), QJsonArray{label});
    object.insert(QStringLiteral("unknown"), 1); // ignored
    const auto spec = parse(object);
    ASSERT_TRUE(spec.has_value()) << spec.error().detail;
    EXPECT_EQ(spec->camera.fovY, 30.0F);
    EXPECT_TRUE(spec->highlight.empty());
    ASSERT_EQ(spec->labels.size(), 1U);
    EXPECT_EQ(spec->labels[0].normal, QVector3D(0, 1, 0));
    EXPECT_FALSE(spec->labels[0].highlight);
    // The normal of the valid view, (0, 2, 0), is normalized.
    const auto valid = parse(validView());
    ASSERT_TRUE(valid.has_value());
    EXPECT_EQ(valid->labels[0].normal, QVector3D(0, 1, 0));
    // No labels at all (chester-power).
    EXPECT_TRUE(
        parse(with(validView(), QStringLiteral("labels"), QJsonValue::Undefined)).has_value());
}

TEST(ViewSpecLimitsTest, FileSize) {
    QByteArray json = QJsonDocument(validView()).toJson();
    json.append(QByteArray(static_cast<qsizetype>(maxViewFileBytes) - json.size(), ' '));
    EXPECT_TRUE(parseViewSpec(bytesOf(json)).has_value());
    json.append(' ');
    const auto spec = parseViewSpec(bytesOf(json));
    ASSERT_FALSE(spec.has_value());
    EXPECT_NE(spec.error().detail.find("larger than 16384 bytes"), std::string::npos);
}

TEST(ViewSpecLimitsTest, Labels) {
    QJsonArray labels;
    for (std::size_t i = 0; i < maxViewLabels; ++i) {
        labels.append(
            QJsonObject{{"id", QStringLiteral("l%1").arg(i)}, {"point", QJsonArray{0, 0, 0}}});
    }
    EXPECT_TRUE(parse(with(validView(), QStringLiteral("labels"), labels)).has_value());
    labels.append(QJsonObject{{"id", "one-more"}, {"point", QJsonArray{0, 0, 0}}});
    expectRejected(with(validView(), QStringLiteral("labels"), labels), "more than 16 labels");
}

TEST(ViewSpecLimitsTest, Highlights) {
    QJsonArray names;
    for (std::size_t i = 0; i < maxViewHighlights; ++i) {
        names.append(QStringLiteral("node_%1").arg(i));
    }
    EXPECT_TRUE(parse(with(validView(), QStringLiteral("highlight"), names)).has_value());
    names.append(QStringLiteral("one_more"));
    expectRejected(with(validView(), QStringLiteral("highlight"), names),
                   "more than 32 highlighted nodes");
    expectRejected(with(validView(), QStringLiteral("highlight"), QJsonArray{"a", "a"}),
                   "highlighted twice");
    expectRejected(with(validView(), QStringLiteral("highlight"), QJsonArray{""}),
                   "1 to 128 bytes");
    expectRejected(with(validView(), QStringLiteral("highlight"), QJsonArray{QString(129, u'n')}),
                   "1 to 128 bytes");
    expectRejected(with(validView(), QStringLiteral("highlight"), QJsonArray{1}), "1 to 128 bytes");
    expectRejected(with(validView(), QStringLiteral("highlight"), "swd_app"), "must be an array");
}

TEST(ViewSpecLimitsTest, Ids) {
    for (const QJsonValue& device :
         {QJsonValue("../etc"), QJsonValue("Chester"), QJsonValue(""),
          QJsonValue(QString(33, u'a')), QJsonValue(1), QJsonValue(QJsonValue::Undefined)}) {
        expectRejected(with(validView(), QStringLiteral("device"), device), "\"device\" must have");
    }
    EXPECT_TRUE(parse(with(validView(), QStringLiteral("device"), QString(32, u'a'))).has_value());
    for (const QJsonValue& id :
         {QJsonValue("App"), QJsonValue("a b"), QJsonValue(""), QJsonValue(QString(33, u'a'))}) {
        expectRejected(with(validView(), QStringLiteral("labels"),
                            QJsonArray{QJsonObject{{"id", id}, {"point", QJsonArray{0, 0, 0}}}}),
                       "a label id must have");
    }
    const QJsonObject label{{"id", "app"}, {"point", QJsonArray{0, 0, 0}}};
    expectRejected(with(validView(), QStringLiteral("labels"), QJsonArray{label, label}),
                   "appears twice");
}

TEST(ViewSpecLimitsTest, Camera) {
    struct Case {
        const char* key;
        QJsonValue value;
        bool ok;
    };
    const std::vector<Case> cases{
        {"camera.pitch", 80, true},
        {"camera.pitch", 80.5, false},
        {"camera.pitch", -81, false},
        {"camera.distance", 0.03, true},
        {"camera.distance", 0.02, false},
        {"camera.distance", 0.61, false},
        {"camera.fovY", 5, true},
        {"camera.fovY", 4.9, false},
        {"camera.fovY", 91, false},
        {"camera.yaw", -360, true},
        {"camera.yaw", 361, false},
        {"camera.yaw", "10", false},
        {"camera.distance", QJsonValue::Undefined, false},
        {"camera.target", QJsonArray{0, 0}, false},
        {"camera.target", QJsonArray{0, 0, 10.5}, false},
        {"camera.target", QJsonArray{0, 0, "0"}, false},
        {"camera", QJsonValue::Undefined, false},
        {"camera", QJsonArray{}, false},
    };
    for (const Case& c : cases) {
        const auto spec = parse(with(validView(), QString::fromLatin1(c.key), c.value));
        EXPECT_EQ(spec.has_value(), c.ok)
            << c.key << " " << QJsonDocument(QJsonArray{c.value}).toJson().toStdString();
    }
}

TEST(ViewSpecLimitsTest, LabelFields) {
    const auto label = [](const QJsonObject& changes) {
        QJsonObject object{{"id", "app"}, {"point", QJsonArray{0, 0, 0}}};
        for (auto it = changes.begin(); it != changes.end(); ++it) {
            object.insert(it.key(), it.value());
        }
        return with(validView(), QStringLiteral("labels"), QJsonArray{object});
    };
    expectRejected(label({{"point", QJsonArray{0, 0, 11}}}), "point must be 3 numbers");
    expectRejected(label({{"point", QJsonArray{0, 0}}}), "point must be 3 numbers");
    expectRejected(label({{"point", QJsonValue::Null}}), "point must be 3 numbers");
    expectRejected(label({{"normal", QJsonArray{0, 0, 0}}}), "normal must be 3 numbers, not all 0");
    expectRejected(label({{"normal", "up"}}), "normal must be 3 numbers");
    expectRejected(label({{"highlight", 1}}), "highlight must be true or false");
    expectRejected(with(validView(), QStringLiteral("labels"), QJsonArray{"app"}),
                   "a label must be an object");
    expectRejected(with(validView(), QStringLiteral("labels"), QJsonObject{}),
                   "\"labels\" must be an array");
}

TEST(ViewSpecMalformedTest, NotAViewFile) {
    for (const QByteArray& json :
         {QByteArray(), QByteArray("{"), QByteArray("[]"), QByteArray("null"),
          QByteArray(R"({"device": "chester-m"})"), QByteArray::fromHex("fffe")}) {
        EXPECT_FALSE(parseViewSpec(bytesOf(json)).has_value()) << json.toStdString();
    }
    const QByteArray real = readWizardFile(QStringLiteral("chester-app-cable.view.json"));
    for (qsizetype size = 0; size < real.size(); size += 7) {
        EXPECT_FALSE(parseViewSpec(bytesOf(real.left(size))).has_value()) << size;
    }
}

} // namespace
} // namespace hwio::gui::model3d
