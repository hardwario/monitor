#include "model3d/view_spec.h"

#include "hwio/core/error.h"
#include "model3d/gltf_model.h"
#include "model3d/model3d_log.h"
#include "model3d/orbit_camera.h"

#include <QByteArray>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QJsonValue>
#include <QLoggingCategory>
#include <QString>
#include <QStringLiteral>
#include <QVector3D>
#include <QtCore/qnamespace.h>
#include <QtTypes>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <expected>
#include <format>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace hwio::gui::model3d {

namespace {

constexpr float maxViewYaw = 360.0F;

[[nodiscard]] hwio::Error viewError(std::string_view detail) {
    return hwio::makeError(hwio::ErrorCode::InternalUnexpected,
                           std::format("view file: {}", detail));
}

[[nodiscard]] bool isId(const QString& id) {
    if (id.isEmpty() || std::cmp_greater(id.size(), maxViewIdChars)) {
        return false;
    }
    return std::ranges::all_of(id, [](QChar c) {
        return (c >= u'a' && c <= u'z') || (c >= u'0' && c <= u'9') || c == u'-';
    });
}

[[nodiscard]] std::optional<float> number(const QJsonValue& value, float low, float high) {
    if (!value.isDouble()) {
        return std::nullopt;
    }
    const double v = value.toDouble();
    if (!std::isfinite(v) || v < low || v > high) {
        return std::nullopt;
    }
    return static_cast<float>(v);
}

[[nodiscard]] std::optional<QVector3D> vector3(const QJsonValue& value) {
    if (!value.isArray() || value.toArray().size() != 3) {
        return std::nullopt;
    }
    const QJsonArray array = value.toArray();
    QVector3D result;
    for (qsizetype i = 0; i < 3; ++i) {
        const auto component = number(array.at(i), -maxViewCoordinate, maxViewCoordinate);
        if (!component) {
            return std::nullopt;
        }
        result[static_cast<int>(i)] = *component;
    }
    return result;
}

[[nodiscard]] std::expected<CameraPose, hwio::Error> parseCamera(const QJsonValue& value) {
    if (!value.isObject()) {
        return std::unexpected(viewError("no \"camera\" object"));
    }
    const QJsonObject camera = value.toObject();
    const auto target = vector3(camera.value(QStringLiteral("target")));
    if (!target) {
        return std::unexpected(viewError(
            std::format("camera target must be 3 numbers within +-{} m", maxViewCoordinate)));
    }
    const auto yaw = number(camera.value(QStringLiteral("yaw")), -maxViewYaw, maxViewYaw);
    const auto pitch = number(camera.value(QStringLiteral("pitch")), minPitch, maxPitch);
    const auto distance =
        number(camera.value(QStringLiteral("distance")), minDistance, maxDistance);
    const QJsonValue fovValue = camera.value(QStringLiteral("fovY"));
    const auto fovY =
        fovValue.isUndefined() ? std::optional(defaultFovY) : number(fovValue, minFovY, maxFovY);
    if (!yaw || !pitch || !distance || !fovY) {
        return std::unexpected(viewError(std::format(
            "camera yaw must be within +-{}, pitch {}..{} degrees, distance {}..{} m and fovY "
            "{}..{} degrees",
            maxViewYaw, minPitch, maxPitch, minDistance, maxDistance, minFovY, maxFovY)));
    }
    return CameraPose{
        .target = *target, .yaw = *yaw, .pitch = *pitch, .distance = *distance, .fovY = *fovY};
}

[[nodiscard]] std::expected<std::vector<std::string>, hwio::Error>
parseHighlight(const QJsonValue& value) {
    std::vector<std::string> names;
    if (value.isUndefined()) {
        return names;
    }
    if (!value.isArray()) {
        return std::unexpected(viewError("\"highlight\" must be an array of node names"));
    }
    const QJsonArray array = value.toArray();
    if (std::cmp_greater(array.size(), maxViewHighlights)) {
        return std::unexpected(
            viewError(std::format("more than {} highlighted nodes", maxViewHighlights)));
    }
    for (const auto& entry : array) {
        const std::string name = entry.toString().toStdString();
        if (!entry.isString() || name.empty() || name.size() > maxNameBytes) {
            return std::unexpected(viewError(
                std::format("a highlighted node name must have 1 to {} bytes", maxNameBytes)));
        }
        if (std::ranges::find(names, name) != names.end()) {
            return std::unexpected(viewError(std::format("node \"{}\" highlighted twice", name)));
        }
        names.push_back(name);
    }
    return names;
}

[[nodiscard]] std::expected<std::vector<LabelAnchor>, hwio::Error>
parseLabels(const QJsonValue& value) {
    std::vector<LabelAnchor> labels;
    if (value.isUndefined()) {
        return labels;
    }
    if (!value.isArray()) {
        return std::unexpected(viewError("\"labels\" must be an array"));
    }
    const QJsonArray array = value.toArray();
    if (std::cmp_greater(array.size(), maxViewLabels)) {
        return std::unexpected(viewError(std::format("more than {} labels", maxViewLabels)));
    }
    labels.reserve(static_cast<std::size_t>(array.size()));
    for (const auto& entry : array) {
        if (!entry.isObject()) {
            return std::unexpected(viewError("a label must be an object"));
        }
        const QJsonObject object = entry.toObject();
        const QString id = object.value(QStringLiteral("id")).toString();
        if (!isId(id)) {
            return std::unexpected(viewError(std::format(
                "a label id must have 1 to {} characters a-z, 0-9 or '-'", maxViewIdChars)));
        }
        const std::string idText = id.toStdString();
        if (std::ranges::find(labels, idText, &LabelAnchor::id) != labels.end()) {
            return std::unexpected(viewError(std::format("label \"{}\" appears twice", idText)));
        }
        const auto point = vector3(object.value(QStringLiteral("point")));
        if (!point) {
            return std::unexpected(viewError(std::format(
                "label \"{}\": point must be 3 numbers within +-{} m", idText, maxViewCoordinate)));
        }
        QVector3D normal(0.0F, 1.0F, 0.0F);
        const QJsonValue normalValue = object.value(QStringLiteral("normal"));
        if (!normalValue.isUndefined()) {
            const auto parsed = vector3(normalValue);
            if (!parsed || parsed->length() < 1e-6F) {
                return std::unexpected(viewError(
                    std::format("label \"{}\": normal must be 3 numbers, not all 0", idText)));
            }
            normal = parsed->normalized();
        }
        const QJsonValue highlight = object.value(QStringLiteral("highlight"));
        if (!highlight.isUndefined() && !highlight.isBool()) {
            return std::unexpected(
                viewError(std::format("label \"{}\": highlight must be true or false", idText)));
        }
        labels.push_back(LabelAnchor{
            .id = idText, .point = *point, .normal = normal, .highlight = highlight.toBool(false)});
    }
    return labels;
}

[[nodiscard]] std::expected<ViewSpec, hwio::Error> parse(std::span<const std::byte> json) {
    if (json.size() > maxViewFileBytes) {
        return std::unexpected(viewError(std::format("larger than {} bytes", maxViewFileBytes)));
    }
    QByteArray bytes(static_cast<qsizetype>(json.size()), Qt::Uninitialized);
    std::ranges::transform(json, bytes.begin(),
                           [](std::byte byte) { return static_cast<char>(byte); });
    QJsonParseError parseError{};
    const QJsonDocument document = QJsonDocument::fromJson(bytes, &parseError);
    if (parseError.error != QJsonParseError::NoError) {
        return std::unexpected(viewError(parseError.errorString().toStdString()));
    }
    if (!document.isObject()) {
        return std::unexpected(viewError("not a JSON object"));
    }
    const QJsonObject root = document.object();
    const QString device = root.value(QStringLiteral("device")).toString();
    if (!isId(device)) {
        return std::unexpected(viewError(std::format(
            "\"device\" must have 1 to {} characters a-z, 0-9 or '-'", maxViewIdChars)));
    }
    auto camera = parseCamera(root.value(QStringLiteral("camera")));
    if (!camera) {
        return std::unexpected(std::move(camera.error()));
    }
    auto highlight = parseHighlight(root.value(QStringLiteral("highlight")));
    if (!highlight) {
        return std::unexpected(std::move(highlight.error()));
    }
    auto labels = parseLabels(root.value(QStringLiteral("labels")));
    if (!labels) {
        return std::unexpected(std::move(labels.error()));
    }
    return ViewSpec{.device = device.toStdString(),
                    .camera = *camera,
                    .highlight = std::move(*highlight),
                    .labels = std::move(*labels)};
}

} // namespace

std::expected<ViewSpec, hwio::Error> parseViewSpec(std::span<const std::byte> json) {
    auto spec = parse(json);
    if (!spec) {
        qCWarning(lcModel3d).noquote()
            << "3D view file rejected:" << QString::fromStdString(spec.error().detail);
    }
    return spec;
}

} // namespace hwio::gui::model3d
