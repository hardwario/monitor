// Plan 0074 S2: orbit camera maths of the wizard 3D models - eye position, view and projection
// matrices, limits, animation and the projection of label anchors (behind the camera, facing away,
// outside the viewport).

#include "model3d/orbit_camera.h"

#include <QMatrix4x4>
#include <QPointF>
#include <QSizeF>
#include <QVector3D>
#include <QVector4D>

#include <gtest/gtest.h>

#include <cmath>
#include <limits>

namespace hwio::gui::model3d {
namespace {

constexpr float tolerance = 1e-5F;

void expectNear(const QVector3D& actual, const QVector3D& expected, float eps = tolerance) {
    EXPECT_NEAR(actual.x(), expected.x(), eps);
    EXPECT_NEAR(actual.y(), expected.y(), eps);
    EXPECT_NEAR(actual.z(), expected.z(), eps);
}

void expectMatrixNear(const QMatrix4x4& actual, const QMatrix4x4& expected) {
    for (int row = 0; row < 4; ++row) {
        for (int column = 0; column < 4; ++column) {
            EXPECT_NEAR(actual(row, column), expected(row, column), tolerance)
                << row << "," << column;
        }
    }
}

CameraPose pose(float yaw, float pitch, float distance, float fovY = 90.0F,
                QVector3D target = QVector3D()) {
    return CameraPose{
        .target = target, .yaw = yaw, .pitch = pitch, .distance = distance, .fovY = fovY};
}

TEST(OrbitCameraTest, EyePositionFollowsTheViewFileConvention) {
    // yaw 0 looks from +Z, yaw 90 from +X, pitch 90 from above (+Y).
    expectNear(eyePosition(pose(0, 0, 0.5F)), QVector3D(0, 0, 0.5F));
    expectNear(eyePosition(pose(90, 0, 0.5F)), QVector3D(0.5F, 0, 0));
    expectNear(eyePosition(pose(-90, 0, 0.5F)), QVector3D(-0.5F, 0, 0));
    expectNear(eyePosition(pose(0, 90, 0.5F)), QVector3D(0, 0.5F, 0));
    const float half = std::sqrt(0.5F) * 0.2F;
    expectNear(eyePosition(pose(0, 45, 0.2F, 30, QVector3D(1, 2, 3))),
               QVector3D(1, 2 + half, 3 + half));
}

TEST(OrbitCameraTest, ViewMatrix) {
    // From +Z at distance 1: a translation by -1 along Z.
    QMatrix4x4 expected;
    expected.translate(0, 0, -1);
    expectMatrixNear(viewMatrix(pose(0, 0, 1)), expected);
    // From +X: the world +X axis points at the viewer (view +Z), world -Z to the right.
    const QMatrix4x4 side = viewMatrix(pose(90, 0, 1));
    expectNear(side.map(QVector3D(0, 0, 0)), QVector3D(0, 0, -1));
    expectNear(side.map(QVector3D(0, 0, -1)), QVector3D(1, 0, -1));
    expectNear(side.map(QVector3D(0, 1, 0)), QVector3D(0, 1, -1));
}

TEST(OrbitCameraTest, ProjectionMatrix) {
    const float n = nearPlane;
    const float f = farPlane;
    QMatrix4x4 expected(1, 0, 0, 0,                                     //
                        0, 1, 0, 0,                                     //
                        0, 0, -(f + n) / (f - n), -2 * f * n / (f - n), //
                        0, 0, -1, 0);
    expectMatrixNear(projectionMatrix(pose(0, 0, 1, 90), 1.0F), expected);
    expected(0, 0) = 0.5F;
    expectMatrixNear(projectionMatrix(pose(0, 0, 1, 90), 2.0F), expected);
    // An invalid aspect is treated as 1.
    expectMatrixNear(projectionMatrix(pose(0, 0, 1, 90), 0.0F),
                     projectionMatrix(pose(0, 0, 1, 90), 1.0F));
    // The near plane maps to clip z = -w, the far plane to +w (OpenGL convention).
    const QMatrix4x4 projection = projectionMatrix(pose(0, 0, 1, 90), 1.0F);
    const QVector4D nearPoint = projection * QVector4D(0, 0, -n, 1);
    const QVector4D farPoint = projection * QVector4D(0, 0, -f, 1);
    EXPECT_NEAR(nearPoint.z() / nearPoint.w(), -1.0F, 1e-4F);
    EXPECT_NEAR(farPoint.z() / farPoint.w(), 1.0F, 1e-4F);
}

TEST(OrbitCameraTest, AnchorProjection) {
    const CameraPose camera = pose(0, 0, 1, 90); // eye (0, 0, 1) looking at the origin
    const QSizeF viewport(200, 100);
    const QVector3D towardsEye(0, 0, 1);

    const AnchorProjection centre = projectAnchor(camera, viewport, QVector3D(), towardsEye);
    EXPECT_TRUE(centre.visible());
    EXPECT_NEAR(centre.position.x(), 100.0, 1e-3);
    EXPECT_NEAR(centre.position.y(), 50.0, 1e-3);

    // fovY 90 at distance 1: y = 0.5 is half way to the top edge; aspect 2: x = 1 is half way to
    // the right edge.
    const AnchorProjection up = projectAnchor(camera, viewport, QVector3D(0, 0.5F, 0), towardsEye);
    EXPECT_NEAR(up.position.y(), 25.0, 1e-3);
    const AnchorProjection right =
        projectAnchor(camera, viewport, QVector3D(1.0F, 0, 0), towardsEye);
    EXPECT_NEAR(right.position.x(), 150.0, 1e-3);
    EXPECT_TRUE(right.visible());

    // Facing away from the camera: projected, but not visible.
    const AnchorProjection away = projectAnchor(camera, viewport, QVector3D(), QVector3D(0, 0, -1));
    EXPECT_TRUE(away.inFront);
    EXPECT_FALSE(away.facing);
    EXPECT_FALSE(away.visible());
    // Edge-on (normal perpendicular to the view direction) counts as facing away.
    EXPECT_FALSE(projectAnchor(camera, viewport, QVector3D(), QVector3D(1, 0, 0)).facing);

    // Behind the camera and between the eye and the near plane.
    const AnchorProjection behind = projectAnchor(camera, viewport, QVector3D(0, 0, 2), towardsEye);
    EXPECT_FALSE(behind.inFront);
    EXPECT_FALSE(behind.visible());
    EXPECT_FALSE(projectAnchor(camera, viewport, QVector3D(0, 0, 0.999F), towardsEye).inFront);
    EXPECT_TRUE(projectAnchor(camera, viewport, QVector3D(0, 0, 0.99F), towardsEye).inFront);

    // Outside the viewport.
    const AnchorProjection outside =
        projectAnchor(camera, viewport, QVector3D(0, 2, 0), towardsEye);
    EXPECT_TRUE(outside.inFront);
    EXPECT_FALSE(outside.inside);
    EXPECT_FALSE(outside.visible());

    // An empty viewport shows nothing.
    EXPECT_FALSE(projectAnchor(camera, QSizeF(0, 100), QVector3D(), towardsEye).visible());
}

TEST(OrbitCameraTest, PoseLimits) {
    const CameraPose clamped = clampedPose(pose(540, 95, 5.0F, 120));
    EXPECT_FLOAT_EQ(clamped.yaw, 180.0F);
    EXPECT_FLOAT_EQ(clamped.pitch, maxPitch);
    EXPECT_FLOAT_EQ(clamped.distance, maxDistance);
    EXPECT_FLOAT_EQ(clamped.fovY, maxFovY);
    const CameraPose low = clampedPose(pose(-190, -95, 0.001F, 1));
    EXPECT_FLOAT_EQ(low.yaw, 170.0F);
    EXPECT_FLOAT_EQ(low.pitch, minPitch);
    EXPECT_FLOAT_EQ(low.distance, minDistance);
    EXPECT_FLOAT_EQ(low.fovY, minFovY);
    const float nan = std::numeric_limits<float>::quiet_NaN();
    const CameraPose invalid = clampedPose(pose(nan, nan, nan, nan));
    EXPECT_FLOAT_EQ(invalid.yaw, 0.0F);
    EXPECT_FLOAT_EQ(invalid.pitch, minPitch);
    EXPECT_FLOAT_EQ(invalid.distance, minDistance);
    EXPECT_FLOAT_EQ(invalid.fovY, minFovY);
}

TEST(OrbitCameraTest, RotateAndZoomStayWithinTheLimits) {
    OrbitCamera camera(pose(170, 60, 0.1F, 20));
    camera.rotate(20, 30);
    EXPECT_FLOAT_EQ(camera.pose().yaw, -170.0F);
    EXPECT_FLOAT_EQ(camera.pose().pitch, maxPitch);
    camera.rotate(0, -200);
    EXPECT_FLOAT_EQ(camera.pose().pitch, minPitch);
    camera.zoom(0.5F);
    EXPECT_FLOAT_EQ(camera.pose().distance, 0.05F);
    camera.zoom(0.1F);
    EXPECT_FLOAT_EQ(camera.pose().distance, minDistance);
    camera.zoom(1000.0F);
    EXPECT_FLOAT_EQ(camera.pose().distance, maxDistance);
    // Invalid input changes nothing.
    const CameraPose before = camera.pose();
    camera.zoom(0.0F);
    camera.zoom(-2.0F);
    camera.zoom(std::numeric_limits<float>::infinity());
    camera.rotate(std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity());
    EXPECT_EQ(camera.pose(), before);
}

TEST(OrbitCameraTest, AnimationEasesToTheTargetPose) {
    OrbitCamera camera(pose(0, 20, 0.1F, 20, QVector3D(0, 0, 0)));
    const CameraPose target = pose(40, 60, 0.2F, 30, QVector3D(1, 0, -1));
    camera.animateTo(target, 250);
    EXPECT_TRUE(camera.animating());
    EXPECT_FLOAT_EQ(camera.pose().yaw, 0.0F); // nothing moves before the first step
    EXPECT_TRUE(camera.advance(125));         // half the time: smoothstep(0.5) = 0.5
    EXPECT_NEAR(camera.pose().yaw, 20.0F, tolerance);
    EXPECT_NEAR(camera.pose().pitch, 40.0F, tolerance);
    EXPECT_NEAR(camera.pose().distance, 0.15F, tolerance);
    EXPECT_NEAR(camera.pose().fovY, 25.0F, tolerance);
    expectNear(camera.pose().target, QVector3D(0.5F, 0, -0.5F));
    EXPECT_TRUE(camera.advance(60)); // eases: 3/4 of the time is more than 3/4 of the way
    EXPECT_GT(camera.pose().yaw, 30.0F);
    EXPECT_FALSE(camera.advance(100)); // past the end: exactly the target
    EXPECT_FALSE(camera.animating());
    EXPECT_EQ(camera.pose(), target);
    EXPECT_FALSE(camera.advance(10));
}

TEST(OrbitCameraTest, AnimationTakesTheShorterWayRound) {
    OrbitCamera camera(pose(170, 0, 0.1F));
    camera.animateTo(pose(-170, 0, 0.1F), 100);
    EXPECT_TRUE(camera.advance(50));
    EXPECT_NEAR(std::abs(camera.pose().yaw), 180.0F, tolerance);
    camera.advance(50);
    EXPECT_FLOAT_EQ(camera.pose().yaw, -170.0F);
}

TEST(OrbitCameraTest, ZeroDurationJumpsAndUserInputStopsTheAnimation) {
    OrbitCamera camera(pose(0, 0, 0.1F));
    camera.animateTo(pose(30, 10, 0.2F), 0); // reduced motion
    EXPECT_FALSE(camera.animating());
    EXPECT_FLOAT_EQ(camera.pose().yaw, 30.0F);

    camera.animateTo(pose(60, 10, 0.2F), 250);
    camera.advance(100);
    camera.rotate(1, 0);
    EXPECT_FALSE(camera.animating());
    const float yaw = camera.pose().yaw;
    EXPECT_FALSE(camera.advance(100));
    EXPECT_FLOAT_EQ(camera.pose().yaw, yaw);

    // Animating to the current pose does nothing; the target is clamped.
    camera.animateTo(camera.pose(), 250);
    EXPECT_FALSE(camera.animating());
    camera.animateTo(pose(0, 89, 9.0F), 0);
    EXPECT_FLOAT_EQ(camera.pose().pitch, maxPitch);
    EXPECT_FLOAT_EQ(camera.pose().distance, maxDistance);
}

} // namespace
} // namespace hwio::gui::model3d
