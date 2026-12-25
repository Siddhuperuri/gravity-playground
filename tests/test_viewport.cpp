// Drives the controller through the real GLFW callbacks. Skipped where OpenGL 3.3 is unavailable.
#include <GL/glew.h>
#include <GLFW/glfw3.h>
#include <gtest/gtest.h>

#include <cmath>
#include <glm/geometric.hpp>
#include <memory>

#include "core/Window.hpp"
#include "physics/Constants.hpp"
#include "physics/Integrator.hpp"
#include "ui/ViewportController.hpp"

using namespace gravity;

namespace {

class Viewport : public testing::Test {
protected:
    void SetUp() override {
        if (!glfwInit()) GTEST_SKIP() << "GLFW is unavailable";
        glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
        try {
            window_ = std::make_unique<Window>(64, 64, "test");
        } catch (const std::exception& e) {
            GTEST_SKIP() << e.what();
        }
        input_ = std::make_unique<Input>(window_->handle());
        onKey_ = glfwSetKeyCallback(window_->handle(), nullptr);
        onButton_ = glfwSetMouseButtonCallback(window_->handle(), nullptr);
        onMove_ = glfwSetCursorPosCallback(window_->handle(), nullptr);
        onScroll_ = glfwSetScrollCallback(window_->handle(), nullptr);

        time_.fixedDt = 3600.0;
        time_.timeScale = 432000.0;
        sun_ = add("Sun", {0.0, 0.0, 0.0}, {0.0, 0.0, 0.0});
        earth_ = add("Earth", {AU, 0.0, 0.0}, {0.0, 29784.0, 0.0});
        moon_ = add("Moon", {AU + 3.844e8, 0.0, 0.0}, {0.0, 29784.0 + 1022.0, 0.0});
    }

    uint64_t add(const char* name, glm::dvec3 position, glm::dvec3 velocity) {
        const ObjectPreset& p = *ObjectCatalog::Find(name);
        const uint64_t id = world_.AddBody(ObjectCatalog::MakeBody(p, position, velocity));
        visuals_[id] = ObjectCatalog::MakeVisuals(p, id);
        return id;
    }
    void frame(bool hovered = true, bool focused = true, double realDt = 0.016) {
        controller_.Update({*input_, camera_, world_, visuals_, time_, realDt, hovered, focused});
        input_->BeginFrame();
    }
    void move(glm::dvec2 to) { onMove_(window_->handle(), to.x, to.y); }
    void moveTo(glm::dvec3 world) { move(glm::dvec2(camera_.WorldToScreen(world))); }
    void button(int which, bool down) { onButton_(window_->handle(), which, down ? GLFW_PRESS : GLFW_RELEASE, 0); }
    void key(int code, bool down = true) { onKey_(window_->handle(), code, 0, down ? GLFW_PRESS : GLFW_RELEASE, 0); }
    void tap(int code) {
        key(code);
        key(code, false);
        frame();
    }
    void scroll(double amount) { onScroll_(window_->handle(), 0.0, amount); }
    void clickAt(glm::dvec3 world) {
        moveTo(world);
        button(0, true);
        frame();
        button(0, false);
        frame();
    }
    void expectInSync() {
        EXPECT_EQ(world_.bodies.size(), visuals_.size());
        for (const Body& b : world_.bodies) {
            ASSERT_TRUE(visuals_.count(b.id));
            EXPECT_EQ(visuals_.at(b.id).bodyId, b.id);
        }
    }

    std::unique_ptr<Window> window_;
    std::unique_ptr<Input> input_;
    GLFWkeyfun onKey_ = nullptr;
    GLFWmousebuttonfun onButton_ = nullptr;
    GLFWcursorposfun onMove_ = nullptr;
    GLFWscrollfun onScroll_ = nullptr;
    Camera3D camera_;
    PhysicsWorld world_;
    VisualsMap visuals_;
    TimeStep time_;
    ViewportController controller_;
    uint64_t sun_ = 0, earth_ = 0, moon_ = 0;
};

}

TEST_F(Viewport, PicksTheRightBodyAtEveryScale) {
    clickAt({AU, 0.0, 0.0});  // overview: Earth and Moon are 0.4 px apart
    EXPECT_EQ(controller_.selectedId, earth_);
    clickAt({0.0, 0.0, 0.0});
    EXPECT_EQ(controller_.selectedId, sun_);
    moveTo({0.0, 0.0, 0.0});
    move(glm::dvec2(camera_.WorldToScreen({AU, 0.0, 0.0})) + glm::dvec2(7.5, 0.0));
    EXPECT_EQ(PickBody(world_, visuals_, camera_, camera_.WorldToScreen({AU, 0.0, 0.0}) + glm::vec2(0.0f, 7.9f)), earth_);
    EXPECT_EQ(PickBody(world_, visuals_, camera_, camera_.WorldToScreen({AU, 0.0, 0.0}) + glm::vec2(0.0f, 8.2f)), 0u);
    clickAt({0.0, 0.3 * AU, 0.0});  // empty space clears the selection
    EXPECT_EQ(controller_.selectedId, 0u);

    camera_.position = {AU, 0.0, 0.0};
    camera_.zoom = 1.0e-6;  // planetary: 384 px apart
    clickAt({AU + 3.844e8, 0.0, 0.0});
    EXPECT_EQ(controller_.selectedId, moon_);
    camera_.zoom = 3.0e-5;  // Earth is 191 px in radius
    clickAt({AU + 0.95 * EARTH_RADIUS, 0.0, 0.0});
    EXPECT_EQ(controller_.selectedId, earth_);
    clickAt({AU + 1.05 * EARTH_RADIUS, 0.0, 0.0});
    EXPECT_EQ(controller_.selectedId, 0u);
}

TEST_F(Viewport, NebulaDoesNotBlockPickingBodiesInsideIt) {
    const uint64_t nebula = add("Orion-style Nebula", {0.998 * AU, 0.0, 0.0}, {0.0, 0.0, 0.0});
    clickAt({AU, 0.0, 0.0});
    EXPECT_EQ(controller_.selectedId, earth_);
    clickAt({0.5 * AU, 0.0, 0.0});
    EXPECT_EQ(controller_.selectedId, nebula);
}

TEST_F(Viewport, SlingshotLaunchesRelativeToTheAttractor) {
    tap(GLFW_KEY_2);
    ASSERT_EQ(controller_.mode, ToolMode::Spawn);
    const glm::dvec3 start(0.0, 1.5 * AU, 0.0);
    moveTo(start);
    button(0, true);
    frame();
    EXPECT_TRUE(controller_.HoldsTime());
    EXPECT_EQ(world_.bodies.size(), 3u);  // nothing is added while aiming
    moveTo(start - glm::dvec3(1.5 * AU, 0.0, 0.0));  // as long as the distance to the Sun: circular speed
    frame();
    ASSERT_TRUE(controller_.spawnDrag());
    EXPECT_EQ(controller_.spawnDrag()->attractorName, "Sun");
    EXPECT_EQ(controller_.spawnDrag()->path.points.size(), 121u);
    EXPECT_EQ(world_.bodies.size(), 3u);
    button(0, false);
    frame();
    EXPECT_FALSE(controller_.HoldsTime());
    ASSERT_EQ(world_.bodies.size(), 4u);
    const Body& added = world_.bodies.back();
    EXPECT_NEAR(added.velocity.x, -std::sqrt(G * 1.989e30 / (1.5 * AU)), 50.0);
    EXPECT_NEAR(added.velocity.y, 0.0, 50.0);
    EXPECT_EQ(controller_.selectedId, added.id);
    expectInSync();

    camera_.position = {AU, 0.0, 0.0};  // near Earth, a click without a drag moves along with Earth
    camera_.zoom = 1.0e-6;
    clickAt({AU, 2.0e8, 0.0});
    EXPECT_EQ(world_.bodies.back().velocity, glm::dvec3(0.0, 29784.0, 0.0));
}

TEST_F(Viewport, WheelAndShiftScaleTheMassWhileAiming) {
    controller_.mode = ToolMode::Spawn;
    const double zoom = camera_.zoom;
    moveTo({0.0, AU, 0.0});
    button(0, true);
    frame();
    scroll(5.0);
    frame();
    const Body scaled = controller_.spawnDrag()->body;
    EXPECT_NEAR(scaled.mass / EARTH_MASS, std::pow(1.15, 5.0), 1e-9);
    EXPECT_DOUBLE_EQ(scaled.radius, ComputeRadiusFromMassDensity(scaled.mass, scaled.density));
    EXPECT_EQ(camera_.zoom, zoom);
    key(GLFW_KEY_LEFT_SHIFT);
    frame(true, true, 1.0);
    EXPECT_NEAR(controller_.spawnDrag()->body.mass / scaled.mass, 2.0, 1e-9);
    button(0, false);
    frame(true, true, 0.0);
    EXPECT_NEAR(world_.bodies.back().mass / scaled.mass, 2.0, 1e-9);
    scroll(1.0);  // not aiming any more
    frame();
    EXPECT_NEAR(camera_.zoom / zoom, 1.15, 1e-9);
}

TEST_F(Viewport, CancelAndFocusLossNeverLaunch) {
    controller_.mode = ToolMode::Spawn;
    moveTo({0.0, AU, 0.0});
    button(0, true);
    frame();
    EXPECT_TRUE(controller_.CancelDrag());
    EXPECT_FALSE(controller_.CancelDrag());
    button(0, false);
    frame();
    button(0, true);
    frame();
    button(0, false);  // what GLFW sends when the window loses focus
    frame(true, false);
    EXPECT_EQ(world_.bodies.size(), 3u);
    button(0, true);  // pressed over a panel
    frame(false);
    button(0, false);
    frame(false);
    EXPECT_EQ(world_.bodies.size(), 3u);
}

TEST_F(Viewport, DuplicateAndDeleteKeepBodiesAndVisualsInSync) {
    clickAt({AU, 0.0, 0.0});
    tap(GLFW_KEY_D);  // without Ctrl
    EXPECT_EQ(world_.bodies.size(), 3u);
    key(GLFW_KEY_LEFT_CONTROL);
    tap(GLFW_KEY_D);
    key(GLFW_KEY_LEFT_CONTROL, false);
    ASSERT_EQ(world_.bodies.size(), 4u);
    expectInSync();
    const Body copy = world_.bodies.back();
    EXPECT_EQ(controller_.selectedId, copy.id);
    EXPECT_NE(copy.id, earth_);
    EXPECT_EQ(copy.mass, EARTH_MASS);
    EXPECT_EQ(visuals_.at(copy.id).name, "Earth");
    EXPECT_GT(glm::length(copy.position - world_.FindBody(earth_)->position), 2.0 * copy.radius);

    tap(GLFW_KEY_DELETE);
    EXPECT_EQ(world_.FindBody(copy.id), nullptr);
    EXPECT_EQ(controller_.selectedId, 0u);
    expectInSync();
    tap(GLFW_KEY_DELETE);  // nothing selected
    EXPECT_EQ(world_.bodies.size(), 3u);

    clickAt({AU, 0.0, 0.0});
    key(GLFW_KEY_DELETE);  // the keyboard belongs to a panel
    frame(true, false);
    EXPECT_EQ(world_.bodies.size(), 3u);

    controller_.followedId = earth_;  // a body removed by a collision
    world_.RemoveBody(earth_);
    frame();
    EXPECT_EQ(controller_.selectedId, 0u);
    EXPECT_EQ(controller_.followedId, 0u);
}

TEST_F(Viewport, OrbitKeyMakesACircularOrbitAndKeepsItsDirection) {
    const uint64_t mars = add("Mars", {0.0, 1.5 * AU, 0.0}, {500.0, 0.0, 0.0});  // clockwise
    controller_.selectedId = mars;
    tap(GLFW_KEY_O);
    EXPECT_GT(world_.FindBody(mars)->velocity.x, 20000.0);
    for (int i = 0; i < 8000; ++i) {
        Integrator::Step(world_, 3600.0);
        ASSERT_NEAR(glm::length(world_.FindBody(mars)->position - world_.FindBody(sun_)->position) / (1.5 * AU), 1.0, 0.002);
    }
    controller_.selectedId = sun_;  // nothing heavier to orbit
    const glm::dvec3 before = world_.FindBody(sun_)->velocity;
    tap(GLFW_KEY_O);
    EXPECT_EQ(world_.FindBody(sun_)->velocity, before);
}

TEST_F(Viewport, DraggingMovesABodyButAShakyClickDoesNot) {
    const glm::dvec3 origin = world_.FindBody(earth_)->position;
    controller_.followedId = earth_;
    moveTo(origin);
    button(0, true);
    frame();
    move(glm::dvec2(camera_.WorldToScreen(origin)) + glm::dvec2(2.0, 0.0));
    frame();
    EXPECT_EQ(world_.FindBody(earth_)->position, origin);
    EXPECT_FALSE(controller_.HoldsTime());
    world_.accelerationsStale = false;
    moveTo({0.5 * AU, 0.5 * AU, 0.0});
    frame();
    EXPECT_TRUE(controller_.HoldsTime());
    EXPECT_TRUE(world_.accelerationsStale);
    EXPECT_EQ(controller_.followedId, 0u);
    button(0, false);
    frame();
    EXPECT_FALSE(controller_.HoldsTime());
    EXPECT_LT(glm::length(world_.FindBody(earth_)->position - glm::dvec3(0.5 * AU, 0.5 * AU, 0.0)), 0.01 * AU);
}

TEST_F(Viewport, CameraAndTimeControls) {
    const glm::dvec3 before = camera_.position;
    move({100.0, 100.0});
    button(GLFW_MOUSE_BUTTON_RIGHT, true);
    frame();
    move({150.0, 100.0});
    frame();
    EXPECT_NEAR(camera_.position.x - before.x, -50.0 / camera_.zoom, 1.0);
    button(GLFW_MOUSE_BUTTON_RIGHT, false);
    move({300.0, 100.0});
    frame();
    EXPECT_NEAR(camera_.position.x - before.x, -50.0 / camera_.zoom, 1.0);

    const glm::dvec3 under = camera_.ScreenToWorld({300.0f, 100.0f});
    scroll(3.0);
    frame();
    EXPECT_LT(glm::length(camera_.ScreenToWorld({300.0f, 100.0f}) - under) / AU, 1e-9);

    controller_.selectedId = moon_;
    tap(GLFW_KEY_F);
    EXPECT_EQ(controller_.followedId, moon_);
    tap(GLFW_KEY_SPACE);
    EXPECT_TRUE(time_.paused);
    tap(GLFW_KEY_SPACE);
    EXPECT_FALSE(time_.paused);
}

TEST_F(Viewport, MiddleDragTurnsTheViewAndShiftPans) {
    controller_.followedId = earth_;
    const glm::dvec3 pivot = camera_.position;
    for (const bool withAlt : {false, true}) {  // Alt and the left button do the same
        camera_.elevation = 1.0;
        const int which = withAlt ? GLFW_MOUSE_BUTTON_LEFT : GLFW_MOUSE_BUTTON_MIDDLE;
        move({100.0, 100.0});
        if (withAlt) key(GLFW_KEY_LEFT_ALT);
        button(which, true);
        frame();
        move({160.0, 70.0});
        frame();
        button(which, false);
        if (withAlt) key(GLFW_KEY_LEFT_ALT, false);
        frame();
        EXPECT_LT(camera_.elevation, 1.0);
        EXPECT_EQ(camera_.position, pivot);
        EXPECT_EQ(controller_.followedId, earth_);
    }
    const double elevation = camera_.elevation;
    key(GLFW_KEY_LEFT_SHIFT);
    button(GLFW_MOUSE_BUTTON_MIDDLE, true);
    frame();
    move({200.0, 90.0});
    frame();
    EXPECT_EQ(camera_.elevation, elevation);
    EXPECT_NE(camera_.position, pivot);
    EXPECT_EQ(controller_.followedId, 0u);
}

TEST_F(Viewport, PickingMovingAndLaunchingWorkFromTheSide) {
    const uint64_t high = add("Mars", {0.3 * AU, 0.2 * AU, 0.4 * AU}, {0.0, 0.0, 0.0});
    for (const bool perspective : {false, true}) {
        SCOPED_TRACE(perspective);
        camera_.perspective = perspective;
        camera_.rotation = 0.5;
        camera_.elevation = 0.3;
        const glm::dvec3 at = world_.FindBody(high)->position;
        clickAt(at);
        EXPECT_EQ(controller_.selectedId, high);
        moveTo(at);
        button(0, true);
        frame();
        move(glm::dvec2(camera_.WorldToScreen(at)) + glm::dvec2(50.0, 20.0));
        frame();
        button(0, false);
        frame();
        const glm::dvec3 moved = world_.FindBody(high)->position - at;
        EXPECT_GT(glm::length(moved), 0.1 * AU);
        EXPECT_LT(std::abs(glm::dot(moved, camera_.Toward())), 1.0e-3 * AU);  // no nearer and no further
        world_.FindBody(high)->position = at;
    }
    controller_.mode = ToolMode::Spawn;
    clickAt({0.0, -0.8 * AU, 0.0});
    const Body& launched = world_.bodies.back();
    EXPECT_EQ(launched.position.z, 0.0);
    EXPECT_LT(glm::length(launched.position - glm::dvec3(0.0, -0.8 * AU, 0.0)), 0.01 * AU);
}

TEST_F(Viewport, FlyingMovesTheEyeAndStopsCleanly) {
    controller_.followedId = earth_;
    camera_.elevation = 0.0;  // looking along +y
    move({400.0, 300.0});
    frame();
    controller_.ToggleFly(camera_);
    EXPECT_TRUE(controller_.IsFlying());
    EXPECT_TRUE(camera_.perspective);
    EXPECT_FALSE(controller_.HoldsTime());
    const glm::dvec3 eye = camera_.Eye();
    key(GLFW_KEY_W);
    frame(true, true, 0.5);
    key(GLFW_KEY_W, false);
    EXPECT_GT(camera_.Eye().y, eye.y);
    EXPECT_NEAR(camera_.Eye().x, eye.x, 1.0);
    const glm::dvec3 there = camera_.Eye();
    move({500.0, 300.0});
    frame();
    EXPECT_LT(glm::length(camera_.Eye() - there) / AU, 1e-9);  // looking around does not move it
    tap(GLFW_KEY_DELETE);  // no other keys meanwhile
    EXPECT_EQ(world_.bodies.size(), 3u);
    EXPECT_TRUE(controller_.CancelDrag());
    EXPECT_FALSE(controller_.IsFlying());
    controller_.ToggleFly(camera_);
    frame(true, false);  // another window
    EXPECT_FALSE(controller_.IsFlying());
}

TEST_F(Viewport, FrameAllShowsEveryBody) {
    add("Mars", {0.0, -9.0 * AU, 3.0 * AU}, {0.0, 0.0, 0.0});
    camera_.elevation = 0.4;
    camera_.perspective = true;
    controller_.FrameAll(world_, visuals_, camera_);
    for (const Body& b : world_.bodies) {
        const glm::vec2 at = camera_.WorldToScreen(b.position);
        EXPECT_TRUE(at.x > 0.0f && at.y > 0.0f && at.x < 1280.0f && at.y < 720.0f);
    }
}

TEST_F(Viewport, KeysMoveAlongAnAxisByAnExactDistance) {
    const Body before = *world_.FindBody(earth_);
    controller_.selectedId = earth_;
    move({700.0, 300.0});
    tap(GLFW_KEY_G);
    ASSERT_TRUE(controller_.IsTransforming());
    EXPECT_TRUE(controller_.HoldsTime());
    move({760.0, 340.0});
    frame();
    EXPECT_NEAR(glm::length(world_.FindBody(earth_)->position - before.position) * camera_.zoom, std::hypot(60.0, 40.0), 0.1);
    tap(GLFW_KEY_X);  // locks it; does not delete
    ASSERT_EQ(world_.bodies.size(), 3u);
    EXPECT_NEAR(world_.FindBody(earth_)->position.x, before.position.x + 60.0 / camera_.zoom, 1.0e-3 * AU);
    EXPECT_EQ(world_.FindBody(earth_)->position.y, before.position.y);
    tap(GLFW_KEY_Z);
    tap(GLFW_KEY_MINUS);
    tap(GLFW_KEY_0);
    tap(GLFW_KEY_PERIOD);
    tap(GLFW_KEY_5);
    EXPECT_NE(controller_.TransformText().find("along Z"), std::string::npos);
    tap(GLFW_KEY_ENTER);
    EXPECT_FALSE(controller_.IsTransforming());
    EXPECT_EQ(controller_.finishedTransform(), TransformKind::Move);
    const Body after = *world_.FindBody(earth_);
    EXPECT_NEAR(after.position.z, -0.5 * AU, 1.0);
    EXPECT_EQ(after.position.x, before.position.x);
    EXPECT_EQ(after.velocity, before.velocity);
}

TEST_F(Viewport, CancellingATransformPutsEverythingBack) {
    const std::vector<Body> before = world_.bodies;
    controller_.SelectAll(world_, visuals_);
    for (const int which : {GLFW_KEY_G, GLFW_KEY_R, GLFW_KEY_S}) {
        for (const bool rightClick : {false, true}) {
            move({900.0, 300.0});
            tap(which);
            ASSERT_TRUE(controller_.IsTransforming());
            move({500.0, 100.0});
            frame();
            if (rightClick) {
                button(GLFW_MOUSE_BUTTON_RIGHT, true);
                frame();
                button(GLFW_MOUSE_BUTTON_RIGHT, false);
                frame();
            } else {
                EXPECT_TRUE(controller_.CancelDrag());
            }
            EXPECT_FALSE(controller_.IsTransforming());
            for (std::size_t i = 0; i < before.size(); ++i) {
                EXPECT_EQ(world_.bodies[i].position, before[i].position);
                EXPECT_EQ(world_.bodies[i].velocity, before[i].velocity);
                EXPECT_EQ(visuals_.at(before[i].id).visualScale, 1.0f);
            }
        }
    }
}

TEST_F(Viewport, RotatingAGroupKeepsItsOrbitsAndScalingKeepsItsPhysics) {
    controller_.SelectAll(world_, visuals_);
    EXPECT_EQ(controller_.Selection().size(), 3u);
    const Body sun = *world_.FindBody(sun_), earth = *world_.FindBody(earth_);
    move({900.0, 300.0});
    tap(GLFW_KEY_R);
    tap(GLFW_KEY_X);
    tap(GLFW_KEY_9);
    tap(GLFW_KEY_0);
    tap(GLFW_KEY_ENTER);
    const Body newSun = *world_.FindBody(sun_), newEarth = *world_.FindBody(earth_);
    EXPECT_NEAR(glm::length(newEarth.position - newSun.position) / AU, 1.0, 1e-9);
    const glm::dvec3 speed = newEarth.velocity - newSun.velocity;
    EXPECT_NEAR(speed.z, glm::length(earth.velocity - sun.velocity), 1e-6);  // the orbit now stands upright
    EXPECT_NEAR(speed.y, 0.0, 1e-6);

    tap(GLFW_KEY_S);
    tap(GLFW_KEY_4);
    tap(GLFW_KEY_ENTER);
    EXPECT_EQ(visuals_.at(earth_).visualScale, 4.0f);
    EXPECT_EQ(world_.FindBody(earth_)->radius, earth.radius);
    EXPECT_EQ(world_.FindBody(earth_)->mass, earth.mass);
    EXPECT_EQ(world_.FindBody(earth_)->position, newEarth.position);
}

TEST_F(Viewport, SelectionGrowsMovesAndIsDeletedTogether) {
    const uint64_t mars = add("Mars", {0.0, 0.8 * AU, 0.0}, {0.0, 0.0, 0.0}), rock = add("Moon", {0.0, -0.8 * AU, 0.0}, {0.0, 0.0, 0.0});
    clickAt({AU, 0.0, 0.0});
    key(GLFW_KEY_LEFT_SHIFT);
    clickAt({0.0, 0.8 * AU, 0.0});
    clickAt({0.0, -0.8 * AU, 0.0});
    clickAt({0.0, -0.8 * AU, 0.0});  // and out again
    key(GLFW_KEY_LEFT_SHIFT, false);
    EXPECT_TRUE(controller_.IsSelected(earth_) && controller_.IsSelected(mars));
    EXPECT_FALSE(controller_.IsSelected(rock));

    moveTo({AU, 0.0, 0.0});
    button(0, true);
    frame();
    moveTo({AU, 0.1 * AU, 0.0});
    frame();
    button(0, false);
    frame();
    EXPECT_NEAR(world_.FindBody(earth_)->position.y, 0.1 * AU, 1.0e-3 * AU);
    EXPECT_NEAR(world_.FindBody(mars)->position.y, 0.9 * AU, 1.0e-3 * AU);
    EXPECT_EQ(controller_.Selection().size(), 2u);

    visuals_.at(mars).locked = true;
    tap(GLFW_KEY_X);
    EXPECT_EQ(world_.FindBody(earth_), nullptr);
    EXPECT_NE(world_.FindBody(mars), nullptr);
    expectInSync();
    tap(GLFW_KEY_A);
    EXPECT_FALSE(controller_.IsSelected(mars));  // locked
    EXPECT_EQ(controller_.Selection().size(), 3u);
    controller_.selectedId = sun_;  // a panel picks one
    clickAt({0.0, 0.0, 0.0});
    EXPECT_EQ(controller_.Selection().size(), 1u);
}

TEST_F(Viewport, HandlesDragAlongTheirAxis) {
    controller_.selectedId = earth_;
    controller_.gizmo = TransformKind::Move;
    camera_.elevation = 0.4;
    const glm::dvec2 centre(camera_.WorldToScreen({AU, 0.0, 0.0}));
    move(centre + glm::dvec2(0.0, -50.0));  // the z handle points up
    button(0, true);
    frame();
    move(centre + glm::dvec2(30.0, -90.0));
    frame();
    button(0, false);
    frame();
    const glm::dvec3 now = world_.FindBody(earth_)->position;
    EXPECT_EQ(now.x, AU);
    EXPECT_EQ(now.y, 0.0);
    EXPECT_NEAR(now.z * std::cos(0.4) * camera_.zoom, 40.0, 0.1);

    controller_.gizmo = TransformKind::Rotate;
    camera_.elevation = 0.5 * PI;
    const float tilt = visuals_.at(earth_).axialTiltDeg;
    const glm::dvec2 at(camera_.WorldToScreen(now));
    move(at + 84.0 * glm::dvec2(std::cos(0.7), -std::sin(0.7)));  // the ring around z
    button(0, true);
    frame();
    move(at + 84.0 * glm::dvec2(std::cos(1.2), -std::sin(1.2)));
    frame();
    button(0, false);
    frame();
    EXPECT_NEAR(visuals_.at(earth_).axialTiltDeg, tilt, 1e-3);
    EXPECT_NEAR(std::remainder(visuals_.at(earth_).poleAzimuthDeg - 0.5 * 180.0 / PI, 360.0), 0.0, 0.1);
    EXPECT_EQ(world_.FindBody(earth_)->position, now);  // one body turns in place
}

TEST_F(Viewport, AddedObjectsStartOnACircularOrbit) {
    controller_.Add(*ObjectCatalog::Find("Mars"), {0.0, 1.5 * AU, 0.2 * AU}, world_, visuals_);
    const Body& mars = world_.bodies.back();
    EXPECT_EQ(controller_.selectedId, mars.id);
    const glm::dvec3 offset = mars.position - world_.FindBody(sun_)->position;
    EXPECT_NEAR(glm::length(mars.velocity), std::sqrt(G * (SOLAR_MASS + mars.mass) / glm::length(offset)), 50.0);
    EXPECT_NEAR(glm::dot(mars.velocity, offset) / glm::length(offset), 0.0, 1.0);
    expectInSync();
}
