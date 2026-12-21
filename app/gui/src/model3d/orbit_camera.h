#pragma once

// Orbit camera of the wizard 3D models (plan/features/0074 phase 2, ADR-0496): pure maths, no Qt
// Quick, no rendering. The renderer (S3) and the label overlay use the same matrices.
//
// Pose (the convention of tools/models/render_views.py, which renders the fallback pictures):
// glTF model space (metres, +Y up). The eye sits at
//   target + distance * (cos(pitch) * sin(yaw), sin(pitch), cos(pitch) * cos(yaw))
// and looks at the target with +Y up: yaw 0 looks from +Z, pitch 90 would look from above.
// fovY is the vertical field of view; the horizontal one follows from the aspect ratio.
//
// Matrices use the OpenGL convention (right-handed view space, clip z in -1..1, y up); the QRhi
// renderer multiplies the projection by QRhi::clipSpaceCorrMatrix() for its backend.
//
// Limits (plan 0074 "User experience": pitch limited to +-80 degrees, zoom limited):
//   pitch            -80 .. 80 degrees (never straight from above: the +Y up vector stays valid)
//   distance         0.03 .. 0.6 m (CHESTER-M is 0.093 x 0.133 m; the views use 0.1 to 0.14 m)
//   fovY             5 .. 90 degrees
//   near / far       0.005 m / 2 m (as the Blender camera of the pictures)
//   yaw              any; kept in -180 .. 180 after every change
//
// Threads: plain values, no shared state.

#include <QMatrix4x4>
#include <QPointF>
#include <QSizeF>
#include <QVector3D>

namespace hwio::gui::model3d {

inline constexpr float minPitch = -80.0F;
inline constexpr float maxPitch = 80.0F;
inline constexpr float minDistance = 0.03F;
inline constexpr float maxDistance = 0.6F;
inline constexpr float minFovY = 5.0F;
inline constexpr float maxFovY = 90.0F;
inline constexpr float defaultFovY = 30.0F; // when a view file has no fovY (render_views.py)
inline constexpr float nearPlane = 0.005F;
inline constexpr float farPlane = 2.0F;

struct CameraPose {
    QVector3D target;         // model space, metres
    float yaw = 0.0F;         // degrees
    float pitch = 0.0F;       // degrees
    float distance = 0.1F;    // metres from the target
    float fovY = defaultFovY; // degrees

    [[nodiscard]] bool operator==(const CameraPose& other) const = default;
};

// The pose with pitch, distance and fovY clamped to the limits and yaw wrapped into -180..180.
[[nodiscard]] CameraPose clampedPose(CameraPose pose);
[[nodiscard]] QVector3D eyePosition(const CameraPose& pose);
[[nodiscard]] QMatrix4x4 viewMatrix(const CameraPose& pose);
// aspect = viewport width / height (> 0).
[[nodiscard]] QMatrix4x4 projectionMatrix(const CameraPose& pose, float aspect);

// Where a 3D label anchor lands in a viewport (pixels, origin top left, y down) and whether the
// label should be shown: the anchor is in front of the camera (beyond the near plane), its surface
// faces the camera (normal towards the eye) and it lies inside the viewport.
struct AnchorProjection {
    QPointF position; // meaningful only when inFront
    bool inFront = false;
    bool facing = false;
    bool inside = false;

    [[nodiscard]] bool visible() const { return inFront && facing && inside; }
};

[[nodiscard]] AnchorProjection projectAnchor(const CameraPose& pose, const QSizeF& viewport,
                                             const QVector3D& point, const QVector3D& normal);

// The interactive camera: the current pose, user rotation and zoom within the limits, and the
// animated move to a wizard step's pose (plan 0074: 250 ms; 0 ms with reduced motion).
class OrbitCamera {
public:
    OrbitCamera() = default;
    explicit OrbitCamera(const CameraPose& pose);

    [[nodiscard]] const CameraPose& pose() const { return m_pose; }
    [[nodiscard]] bool animating() const { return m_durationMs > 0; }

    // Jumps to `pose` (clamped) and stops a running animation.
    void setPose(const CameraPose& pose);
    // Drag / arrow keys: degrees added to yaw and pitch (pitch clamped). Stops an animation.
    void rotate(float deltaYaw, float deltaPitch);
    // Wheel / pinch / + and -: distance multiplied by `factor` (> 0, clamped). Stops an animation.
    void zoom(float factor);
    // Starts moving to `pose` (clamped) over `durationMs`; <= 0 jumps there at once. Yaw takes the
    // shorter way round.
    void animateTo(const CameraPose& pose, int durationMs);
    // Advances a running animation by `elapsedMs` (>= 0); returns true while it is still running.
    bool advance(int elapsedMs);

private:
    CameraPose m_pose;
    CameraPose m_from;
    CameraPose m_to;
    int m_durationMs = 0; // 0: no animation
    int m_elapsedMs = 0;
};

} // namespace hwio::gui::model3d
