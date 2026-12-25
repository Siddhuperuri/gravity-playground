#include <gtest/gtest.h>

#include <cmath>
#include <glm/geometric.hpp>

#include "physics/Constants.hpp"
#include "rendering/Camera3D.hpp"

using namespace gravity;

TEST(Camera3D, RoundTripAtAuScale) {
    Camera3D camera;  // 1e-9 px/m shows about 8 AU
    for (const glm::dvec3 p : {glm::dvec3(AU, 0.0, 0.0), glm::dvec3(-AU, AU, 0.0), glm::dvec3(0.3 * AU, -2.0 * AU, 0.0)}) {
        EXPECT_LT(glm::length(camera.ScreenToWorld(camera.WorldToScreen(p)) - p) / glm::length(p), 1e-6);
    }
}

TEST(Camera3D, RoundTripAtThousandKilometreScaleNearOneAu) {
    Camera3D camera;
    camera.position = {AU, AU, 0.0};
    camera.zoom = 1.0e-4;  // 1e6 m is 100 px
    for (const glm::dvec3 offset : {glm::dvec3(1.0e6, 0.0, 0.0), glm::dvec3(-1.0e6, 2.0e6, 0.0)}) {
        const glm::dvec3 p = camera.position + offset;
        const glm::dvec3 back = camera.ScreenToWorld(camera.WorldToScreen(p));
        // Relative to the local offset, far stricter than relative to 1 AU.
        EXPECT_LT(glm::length(back - p) / glm::length(offset), 1e-6);
    }
}

TEST(Camera3D, KeepsMetreDetailFarFromOrigin) {
    Camera3D camera;
    camera.position = {AU, 0.0, 0.0};
    camera.zoom = 1.0;
    const float gap = camera.Project({AU + 3.0, 0.0, 0.0}).relPx.x - camera.Project({AU + 2.0, 0.0, 0.0}).relPx.x;
    EXPECT_NEAR(gap, 1.0f, 1e-3f);  // casting to float first would lose anything below 16 km
}

TEST(Camera3D, ScreenAxesAndProjection) {
    Camera3D camera;
    camera.zoom = 1.0;
    EXPECT_EQ(camera.WorldToScreen({0.0, 0.0, 0.0}), glm::vec2(640.0f, 360.0f));
    EXPECT_EQ(camera.WorldToScreen({10.0, 20.0, 0.0}), glm::vec2(650.0f, 340.0f));  // world up is screen up
    const glm::vec4 corner = camera.GetProjection() * glm::vec4(640.0f, 360.0f, 0.0f, 1.0f);
    EXPECT_FLOAT_EQ(corner.x, 1.0f);
    EXPECT_FLOAT_EQ(corner.y, 1.0f);
}

TEST(Camera3D, PanMovesWorldWithCursor) {
    Camera3D camera;
    const glm::dvec3 grabbed = camera.ScreenToWorld({100.0f, 200.0f});
    camera.PanByScreenDelta({30.0f, -50.0f});
    EXPECT_LT(glm::length(camera.WorldToScreen(grabbed) - glm::vec2(130.0f, 150.0f)), 1e-3f);
}

TEST(Camera3D, ZoomKeepsPointUnderCursorAndRejectsBadFactors) {
    Camera3D camera;
    camera.position = {AU, -AU, 0.0};
    const glm::vec2 cursor(900.0f, 100.0f);
    const glm::dvec3 anchor = camera.ScreenToWorld(cursor);
    for (int i = 0; i < 50; ++i) camera.ZoomAtScreenPos(1.2, cursor);
    EXPECT_NEAR(camera.zoom / (1.0e-9 * std::pow(1.2, 50)), 1.0, 1e-9);
    EXPECT_LT(glm::length(camera.WorldToScreen(anchor) - cursor), 1e-2f);

    const double before = camera.zoom;
    for (const double bad : {0.0, -1.0, std::nan(""), HUGE_VAL}) camera.ZoomAtScreenPos(bad, cursor);
    EXPECT_EQ(camera.zoom, before);
    for (int i = 0; i < 1000; ++i) camera.ZoomAtScreenPos(0.1, cursor);
    EXPECT_GT(camera.zoom, 0.0);
    EXPECT_TRUE(std::isfinite(camera.position.x));
}

TEST(Camera3D, FollowCentersTarget) {
    Camera3D camera;
    camera.FollowBody({AU, 2.0 * AU, 0.0});
    EXPECT_EQ(camera.WorldToScreen({AU, 2.0 * AU, 0.0}), glm::vec2(640.0f, 360.0f));
}

TEST(Camera3D, SpheresTouchingTheViewAreVisible) {
    Camera3D camera;  // 1280 x 720
    camera.position = {30.0 * AU, -AU, 0.0};
    camera.zoom = 1.0e-6;
    const auto visible = [&](double xPx, double yPx, double radiusPx, double minPx) {
        return camera.IsSphereVisible(camera.position + glm::dvec3(xPx, yPx, 0.0) / camera.zoom, radiusPx / camera.zoom, minPx);
    };
    EXPECT_TRUE(visible(0.0, 0.0, 0.0, 0.0));
    EXPECT_TRUE(visible(-639.0, 359.0, 0.0, 0.0));
    EXPECT_TRUE(visible(700.0, 0.0, 100.0, 0.0));
    EXPECT_FALSE(visible(700.0, 0.0, 50.0, 0.0));
    EXPECT_TRUE(visible(0.0, -365.0, 1.0, 9.0));  // drawn larger than it is
    EXPECT_FALSE(visible(0.0, -375.0, 1.0, 9.0));
    EXPECT_TRUE(visible(5000.0, 5000.0, 1.0e6, 0.0));  // the view is inside the circle
}

namespace {

Camera3D tilted(bool perspective) {
    Camera3D camera;
    camera.position = {AU, 0.2 * AU, 0.1 * AU};
    camera.rotation = 0.7;
    camera.elevation = 0.4;
    camera.roll = 0.3;
    camera.perspective = perspective;
    return camera;
}

}

TEST(Camera3D, AxesAreARightHandedFrameAndStandardViewsLookTheRightWay) {
    const glm::dmat3 a = tilted(true).axes();
    for (int i = 0; i < 3; ++i) for (int j = 0; j < 3; ++j) EXPECT_NEAR(glm::dot(a[i], a[j]), i == j ? 1.0 : 0.0, 1e-12);
    EXPECT_LT(glm::length(glm::cross(a[0], a[1]) - a[2]), 1e-12);

    Camera3D camera;
    EXPECT_LT(glm::length(camera.Toward() - glm::dvec3(0.0, 0.0, 1.0)), 1e-12);
    camera.elevation = 0.0;  // front: x to the right, z up
    EXPECT_LT(glm::length(camera.Right() - glm::dvec3(1.0, 0.0, 0.0)), 1e-12);
    EXPECT_LT(glm::length(camera.Up() - glm::dvec3(0.0, 0.0, 1.0)), 1e-12);
    camera.rotation = 0.5 * PI;  // side: y to the right
    EXPECT_LT(glm::length(camera.Right() - glm::dvec3(0.0, 1.0, 0.0)), 1e-12);
    EXPECT_LT(glm::length(camera.Toward() - glm::dvec3(1.0, 0.0, 0.0)), 1e-12);
}

TEST(Camera3D, PerspectiveChangesNothingAtThePivotAndShrinksWhatIsFurther) {
    const Camera3D flat = tilted(false), deep = tilted(true);
    const glm::dvec3 beside = flat.position + 1.0e11 * flat.Right() + 5.0e10 * flat.Up();
    EXPECT_LT(glm::length(flat.WorldToScreen(beside) - deep.WorldToScreen(beside)), 1e-2f);
    const double distance = glm::length(deep.Eye() - deep.position);
    const Camera3D::Point far = deep.Project(beside - distance * deep.Toward());
    EXPECT_NEAR(far.scale, 0.5f, 1e-5f);
    EXPECT_NEAR(far.relPx.x, 50.0f, 1e-2f);
    EXPECT_FALSE(deep.Project(deep.position + 1.5 * distance * deep.Toward()).inFront);
    EXPECT_TRUE(flat.Project(flat.position + 1.5 * distance * flat.Toward()).inFront);
    EXPECT_GT(deep.Depth(far.z), deep.Depth(0.0));
    EXPECT_GT(flat.Depth(-1.0e9), flat.Depth(-1.0e8));
}

TEST(Camera3D, ScreenPointsGoBackToTheirDepthAndToThePlane) {
    for (const bool perspective : {false, true}) {
        const Camera3D camera = tilted(perspective);
        for (const glm::dvec3 p : {glm::dvec3(AU, 0.5 * AU, 0.3 * AU), glm::dvec3(0.5 * AU, -0.2 * AU, -0.4 * AU)}) {
            const glm::vec2 screen = camera.WorldToScreen(p);
            EXPECT_LT(glm::length(camera.ScreenToWorld(screen, p) - p) / AU, 1e-5);
            const glm::dvec3 onPlane = camera.ScreenToPlane(screen, 0.0);
            EXPECT_EQ(onPlane.z, 0.0);
            EXPECT_LT(glm::length(camera.WorldToScreen(onPlane) - screen), 1e-2f);
        }
    }
    Camera3D edgeOn = tilted(false);
    edgeOn.elevation = 0.0;  // the plane is a line, so the depth of the pivot has to do
    const glm::dvec3 p = edgeOn.ScreenToPlane({100.0f, 100.0f}, 0.0);
    EXPECT_LT(glm::length(edgeOn.WorldToScreen(p) - glm::vec2(100.0f)), 1e-2f);
}

TEST(Camera3D, OrbitKeepsThePivotAndLookingAroundKeepsTheEye) {
    Camera3D camera = tilted(true);
    const glm::dvec3 pivot = camera.position;
    camera.OrbitByScreenDelta({120.0f, -40.0f});
    EXPECT_EQ(camera.position, pivot);
    EXPECT_LT(glm::length(camera.WorldToScreen(pivot) - glm::vec2(640.0f, 360.0f)), 1e-3f);
    for (int i = 0; i < 100; ++i) camera.OrbitByScreenDelta({0.0f, 50.0f});
    EXPECT_DOUBLE_EQ(camera.elevation, 0.5 * PI);  // stops above instead of turning over

    camera = tilted(true);
    const glm::dvec3 eye = camera.Eye();
    camera.LookAround(0.3, -0.2);
    EXPECT_LT(glm::length(camera.Eye() - eye) / AU, 1e-12);
    EXPECT_GT(glm::length(camera.position - pivot) / AU, 0.1);
}

TEST(Camera3D, FramingFitsASphereAndCullingSeesBehind) {
    for (const bool perspective : {false, true}) {
        Camera3D camera = tilted(perspective);
        const glm::dvec3 centre(3.0 * AU, AU, -AU);
        camera.Frame(centre, 2.0 * AU);
        EXPECT_LT(glm::length(camera.WorldToScreen(centre) - glm::vec2(640.0f, 360.0f)), 1e-3f);
        for (const double angle : {0.0, 1.0, 2.0, 3.0, 4.0, 5.0}) {
            const glm::vec2 edge = camera.WorldToScreen(centre + 2.0 * AU * (std::cos(angle) * camera.Up() + std::sin(angle) * camera.Toward()));
            EXPECT_GT(edge.y, 0.0f);
            EXPECT_LT(edge.y, 720.0f);
        }
    }
    const Camera3D camera = tilted(true);
    const double distance = glm::length(camera.Eye() - camera.position);
    const glm::dvec3 behind = camera.position + 2.0 * distance * camera.Toward();
    EXPECT_FALSE(camera.IsSphereVisible(behind, 0.1 * distance, 5.0));
    EXPECT_TRUE(camera.IsSphereVisible(behind, 1.5 * distance, 0.0));  // the viewer is inside it
    const glm::dvec3 aside = camera.position + 0.3 * distance * camera.Right();  // 450 px without perspective
    EXPECT_TRUE(camera.IsSphereVisible(aside, 0.0, 1.0));
    EXPECT_FALSE(camera.IsSphereVisible(aside + 0.6 * distance * camera.Toward(), 0.0, 1.0));  // closer, so further out
}
