#include "model3d/orbit_camera.h"

#include <QMatrix4x4>
#include <QPointF>
#include <QSizeF>
#include <QVector3D>
#include <QVector4D>

#include <algorithm>
#include <cmath>
#include <numbers>

namespace hwio::gui::model3d {

namespace {

[[nodiscard]] float radians(float degrees) { return degrees * std::numbers::pi_v<float> / 180.0F; }

// -180 .. 180 (a non-finite yaw becomes 0).
[[nodiscard]] float wrapYaw(float yaw) {
    if (!std::isfinite(yaw)) {
        return 0.0F;
    }
    float wrapped = std::fmod(yaw, 360.0F);
    if (wrapped > 180.0F) {
        wrapped -= 360.0F;
    } else if (wrapped < -180.0F) {
        wrapped += 360.0F;
    }
    return wrapped;
}

[[nodiscard]] float clampFinite(float value, float low, float high) {
    return std::isfinite(value) ? std::clamp(value, low, high) : low;
}

[[nodiscard]] float lerp(float from, float to, float t) { return from + ((to - from) * t); }

} // namespace

CameraPose clampedPose(CameraPose pose) {
    pose.yaw = wrapYaw(pose.yaw);
    pose.pitch = clampFinite(pose.pitch, minPitch, maxPitch);
    pose.distance = clampFinite(pose.distance, minDistance, maxDistance);
    pose.fovY = clampFinite(pose.fovY, minFovY, maxFovY);
    return pose;
}

QVector3D eyePosition(const CameraPose& pose) {
    const float yaw = radians(pose.yaw);
    const float pitch = radians(pose.pitch);
    const QVector3D offset(std::cos(pitch) * std::sin(yaw), std::sin(pitch),
                           std::cos(pitch) * std::cos(yaw));
    return pose.target + (offset * pose.distance);
}

QMatrix4x4 viewMatrix(const CameraPose& pose) {
    QMatrix4x4 view;
    view.lookAt(eyePosition(pose), pose.target, QVector3D(0.0F, 1.0F, 0.0F));
    return view;
}

QMatrix4x4 projectionMatrix(const CameraPose& pose, float aspect) {
    QMatrix4x4 projection;
    projection.perspective(pose.fovY, aspect > 0.0F && std::isfinite(aspect) ? aspect : 1.0F,
                           nearPlane, farPlane);
    return projection;
}

AnchorProjection projectAnchor(const CameraPose& pose, const QSizeF& viewport,
                               const QVector3D& point, const QVector3D& normal) {
    AnchorProjection result;
    if (viewport.width() <= 0.0 || viewport.height() <= 0.0) {
        return result;
    }
    const auto aspect = static_cast<float>(viewport.width() / viewport.height());
    const QVector3D eye = eyePosition(pose);
    result.facing = QVector3D::dotProduct(normal, eye - point) > 0.0F;
    const QVector4D clip =
        projectionMatrix(pose, aspect) * viewMatrix(pose) * QVector4D(point, 1.0F);
    // Clip w is the distance in front of the eye along the view axis.
    result.inFront = clip.w() >= nearPlane;
    if (!result.inFront) {
        return result;
    }
    const double ndcX = clip.x() / clip.w();
    const double ndcY = clip.y() / clip.w();
    result.position =
        QPointF((ndcX + 1.0) * 0.5 * viewport.width(), (1.0 - ndcY) * 0.5 * viewport.height());
    result.inside = result.position.x() >= 0.0 && result.position.x() <= viewport.width() &&
                    result.position.y() >= 0.0 && result.position.y() <= viewport.height();
    return result;
}

OrbitCamera::OrbitCamera(const CameraPose& pose) : m_pose(clampedPose(pose)) {}

void OrbitCamera::setPose(const CameraPose& pose) {
    m_pose = clampedPose(pose);
    m_durationMs = 0;
    m_elapsedMs = 0;
}

void OrbitCamera::rotate(float deltaYaw, float deltaPitch) {
    CameraPose pose = m_pose;
    if (std::isfinite(deltaYaw)) {
        pose.yaw += deltaYaw;
    }
    if (std::isfinite(deltaPitch)) {
        pose.pitch += deltaPitch;
    }
    setPose(pose);
}

void OrbitCamera::zoom(float factor) {
    CameraPose pose = m_pose;
    if (std::isfinite(factor) && factor > 0.0F) {
        pose.distance *= factor;
    }
    setPose(pose);
}

void OrbitCamera::animateTo(const CameraPose& pose, int durationMs) {
    const CameraPose to = clampedPose(pose);
    if (durationMs <= 0 || to == m_pose) {
        setPose(to);
        return;
    }
    m_from = m_pose;
    m_to = to;
    m_durationMs = durationMs;
    m_elapsedMs = 0;
}

bool OrbitCamera::advance(int elapsedMs) {
    if (m_durationMs <= 0) {
        return false;
    }
    m_elapsedMs = std::min(m_durationMs, m_elapsedMs + std::max(0, elapsedMs));
    if (m_elapsedMs >= m_durationMs) {
        setPose(m_to);
        return false;
    }
    const float linear = static_cast<float>(m_elapsedMs) / static_cast<float>(m_durationMs);
    const float t = linear * linear * (3.0F - (2.0F * linear)); // smoothstep: eases in and out
    const float yawDelta = wrapYaw(m_to.yaw - m_from.yaw);      // the shorter way round
    m_pose.target = m_from.target + ((m_to.target - m_from.target) * t);
    m_pose.yaw = wrapYaw(m_from.yaw + (yawDelta * t));
    m_pose.pitch = lerp(m_from.pitch, m_to.pitch, t);
    m_pose.distance = lerp(m_from.distance, m_to.distance, t);
    m_pose.fovY = lerp(m_from.fovY, m_to.fovY, t);
    return true;
}

} // namespace hwio::gui::model3d
