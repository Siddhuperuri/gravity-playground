#include "ui/Transform.hpp"

#include <gtest/gtest.h>

#include <cmath>
#include <glm/geometric.hpp>

#include "physics/Constants.hpp"

using namespace gravity;

namespace {

Camera3D tilted(bool perspective) {
    Camera3D camera;
    camera.position = {AU, 0.0, 0.0};
    camera.rotation = 0.6;
    camera.elevation = 0.5;
    camera.perspective = perspective;
    return camera;
}

}

TEST(Transform, DragPointStaysOnTheAxisOrPlaneAndUnderThePointer) {
    const glm::dvec3 pivot(1.1 * AU, 0.2 * AU, 0.1 * AU);
    for (const bool perspective : {false, true}) {
        const Camera3D camera = tilted(perspective);
        for (int axis = 0; axis < 3; ++axis) {
            const glm::dvec3 way = AxisLock{axis, false}.Direction(), target = pivot + 0.3 * AU * way;
            const auto on = DragPoint(camera, camera.WorldToScreen(target), pivot, {axis, false});
            ASSERT_TRUE(on);
            EXPECT_LT(glm::length(*on - target) / AU, 1e-5);
            glm::dvec3 inPlane = pivot + glm::dvec3(0.1, -0.2, 0.15) * AU;
            inPlane[axis] = pivot[axis];
            const auto flat = DragPoint(camera, camera.WorldToScreen(inPlane), pivot, {axis, true});
            ASSERT_TRUE(flat);
            EXPECT_LT(glm::length(*flat - inPlane) / AU, 1e-5);
        }
        const glm::vec2 anywhere(300.0f, 200.0f);
        EXPECT_LT(glm::length(camera.WorldToScreen(*DragPoint(camera, anywhere, pivot, {})) - anywhere), 1e-2f);
    }
    const Camera3D top;
    EXPECT_FALSE(DragPoint(top, {100.0f, 100.0f}, {0.0, 0.0, 0.0}, {2, false}));  // z points at the viewer
    EXPECT_FALSE(DragPoint(top, {100.0f, 100.0f}, {0.0, 0.0, 0.0}, {0, true}));   // and this plane is a line
}

TEST(Transform, TurningThePoleMatchesTurningItsDirection) {
    const auto pole = [](const CelestialVisuals& v) {
        const glm::dvec3 x(1.0, 0.0, 0.0), z(0.0, 0.0, 1.0);
        return Rotated(Rotated(z, x, v.axialTiltDeg * PI / 180.0), z, v.poleAzimuthDeg * PI / 180.0);
    };
    for (const float tilt : {0.0f, 23.4f, -40.0f, 177.0f}) {
        for (int axis = 0; axis < 3; ++axis) {
            CelestialVisuals v;
            v.axialTiltDeg = tilt;
            v.poleAzimuthDeg = 30.0f;
            const glm::dvec3 way = AxisLock{axis, false}.Direction(), expected = Rotated(pole(v), way, 0.8);
            TurnPole(v, way, 0.8);
            EXPECT_LT(glm::length(pole(v) - expected), 1e-6);
        }
    }
    CelestialVisuals still;
    still.axialTiltDeg = -23.0f;
    TurnPole(still, {1.0, 0.0, 0.0}, 0.0);
    EXPECT_EQ(still.axialTiltDeg, -23.0f);
}

TEST(Transform, TypedNumbers) {
    EXPECT_EQ(TypedNumber("-1.5"), -1.5);
    EXPECT_EQ(TypedNumber("2e3"), 2000.0);
    for (const char* bad : {"", "-", ".", "1-2", "1..2", "1e999"}) EXPECT_FALSE(TypedNumber(bad)) << bad;
}
