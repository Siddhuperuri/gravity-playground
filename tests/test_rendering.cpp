// Renders offscreen on the real GPU driver. Skipped where no OpenGL 3.3 context is available.
#include <GL/glew.h>
#include <GLFW/glfw3.h>
#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <memory>
#include <stdexcept>
#include <type_traits>

#include "astronomy/ObjectCatalog.hpp"
#include "core/Window.hpp"
#include "physics/Constants.hpp"
#include "physics/PhysicsWorld.hpp"
#include "rendering/BloomPass.hpp"
#include "rendering/CelestialOverlayRenderer.hpp"
#include "rendering/GlCheck.hpp"
#include "rendering/GridRenderer.hpp"
#include "rendering/InstancedCircleRenderer.hpp"
#include "rendering/LensingPass.hpp"
#include "rendering/ModelRenderer.hpp"
#include "rendering/PhenomenaRenderer.hpp"
#include "rendering/SceneRenderer.hpp"
#include "rendering/StarfieldRenderer.hpp"
#include "rendering/TrailRenderer.hpp"

using namespace gravity;

static_assert(!std::is_copy_constructible_v<Shader> && std::is_nothrow_move_constructible_v<Shader>);
static_assert(!std::is_copy_constructible_v<Framebuffer> && std::is_move_constructible_v<Framebuffer>);
static_assert(!std::is_copy_constructible_v<BloomPass> && std::is_move_constructible_v<BloomPass>);
static_assert(!std::is_copy_constructible_v<GridRenderer> && std::is_move_constructible_v<GridRenderer>);
static_assert(!std::is_copy_constructible_v<InstancedCircleRenderer> &&
              std::is_move_constructible_v<InstancedCircleRenderer>);

namespace {

constexpr int kWidth = 640, kHeight = 480;

class Rendering : public testing::Test {
protected:
    void SetUp() override {
        if (!glfwInit()) GTEST_SKIP() << "GLFW is unavailable";
        glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);  // kept when Window calls glfwInit again
        try {
            window_ = std::make_unique<Window>(kWidth, kHeight, "test");
        } catch (const std::exception& e) {
            GTEST_SKIP() << e.what();
        }
        camera_.viewportWidth = kWidth;
        camera_.viewportHeight = kHeight;
    }
    void TearDown() override {
        if (window_) EXPECT_EQ(glGetError(), static_cast<GLenum>(GL_NO_ERROR));
    }

    static void begin(const Framebuffer& target) {
        target.Bind();
        glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    }
    // Pixel (0, 0) is bottom-left, so the view centre is (kWidth / 2, kHeight / 2).
    static std::vector<glm::vec4> read(const Framebuffer& target) {
        target.Bind();
        std::vector<glm::vec4> pixels(static_cast<std::size_t>(target.width()) * target.height());
        glReadPixels(0, 0, target.width(), target.height(), GL_RGBA, GL_FLOAT, pixels.data());
        return pixels;
    }
    static glm::vec4 at(const std::vector<glm::vec4>& pixels, int x, int y) {
        return pixels[static_cast<std::size_t>(y) * kWidth + x];
    }

    std::unique_ptr<Window> window_;  // destroyed after the test body's GL objects
    Camera3D camera_;
};

}

TEST_F(Rendering, CircleHasSolidCentreSmoothEdgeAndRightPosition) {
    Framebuffer target(true);
    target.Resize(kWidth, kHeight);
    InstancedCircleRenderer circles;
    begin(target);
    circles.Draw({{{100.0f, 50.0f}, 20.0f, {1.0f, 1.0f, 1.0f, 1.0f}, 0.0f}}, camera_);
    const auto pixels = read(target);
    const int cx = kWidth / 2 + 100, cy = kHeight / 2 + 50;
    EXPECT_GT(at(pixels, cx, cy).r, 0.95f);
    EXPECT_EQ(at(pixels, cx + 23, cy).r, 0.0f);
    EXPECT_EQ(at(pixels, cx, cy - 100).r, 0.0f);

    float area = 0.0f;
    int partial = 0;
    for (const glm::vec4& p : pixels) {
        if (p.r > 0.0f && p.r < 0.5f) ++partial;  // the unlit limb is 0.55, so these are blended edges
        if (p.r > 0.27f) area += 1.0f;
    }
    EXPECT_GT(partial, 20);
    EXPECT_NEAR(area / (3.14159f * 400.0f), 1.0f, 0.04f);
}

TEST_F(Rendering, BloomSpreadsLightOnlyFromGlowingBodies) {
    Framebuffer scene(true), output(false);
    scene.Resize(kWidth, kHeight);
    output.Resize(kWidth, kHeight);
    InstancedCircleRenderer circles;
    BloomPass bloom;
    float halo[2];
    for (int i = 0; i < 2; ++i) {
        begin(scene);
        circles.Draw({{{0.0f, 0.0f}, 8.0f, {1.0f, 0.8f, 0.4f, 1.0f}, i == 0 ? 0.0f : 8.0f}}, camera_);
        output.Bind();
        GLint fbo = 0;
        glGetIntegerv(GL_FRAMEBUFFER_BINDING, &fbo);
        bloom.Render(scene, static_cast<unsigned>(fbo), kWidth, kHeight);
        const auto pixels = read(output);
        halo[i] = at(pixels, kWidth / 2 + 20, kHeight / 2).r;
        for (const glm::vec4& p : pixels) {
            ASSERT_TRUE(p.r >= 0.0f && p.r <= 1.0f && p.g >= 0.0f && p.g <= 1.0f);
        }
    }
    EXPECT_EQ(halo[0], 0.0f);
    EXPECT_GT(halo[1], 0.05f);
}

TEST_F(Rendering, GridWarpIsFiniteAndBendsLines) {
    Framebuffer target(true);
    target.Resize(kWidth, kHeight);
    GridRenderer grid;
    Body sun;
    sun.mass = SOLAR_MASS;
    Body hole = sun;  // on a grid line, with an event horizon wider than the view
    hole.mass = 1.0e9 * SOLAR_MASS;
    hole.position = {AU, 0.0, 0.0};

    begin(target);
    grid.Draw({sun}, camera_);
    const auto flat = read(target);
    EXPECT_TRUE(std::any_of(flat.begin(), flat.end(), [](glm::vec4 p) { return p.b > 0.1f; }));

    grid.deform = true;
    for (const double zoom : {1.0e-9, 1.0e-10, 1.0e-15, 10.0}) {
        camera_.zoom = zoom;
        begin(target);
        grid.Draw({sun, sun, hole}, camera_);  // two bodies at the same place
        const auto warped = read(target);
        for (const glm::vec4& p : warped) ASSERT_TRUE(std::isfinite(p.r) && std::isfinite(p.b));
    }
    camera_.zoom = 1.0e-9;
    begin(target);
    grid.Draw({sun}, camera_);
    EXPECT_NE(read(target), flat);
}

TEST_F(Rendering, DrawsHundredThousandBodies) {
    Framebuffer target(true);
    target.Resize(kWidth, kHeight);
    InstancedCircleRenderer circles;
    std::vector<CircleInstance> many(100000, {{-300.0f, 0.0f}, 2.5f, {1.0f, 0.0f, 0.0f, 1.0f}, 0.0f});
    many.back().relPosPx = {300.0f, 0.0f};
    begin(target);
    circles.Draw(many, camera_);
    EXPECT_GT(at(read(target), kWidth / 2 + 300, kHeight / 2).r, 0.5f);
}

TEST_F(Rendering, FramebufferResizesAndSurvivesMove) {
    Framebuffer target(true);
    target.Resize(64, 32);
    target.Resize(0, 0);  // a minimized window
    EXPECT_EQ(target.width(), 1);
    target.Resize(128, 64);
    Framebuffer moved = std::move(target);
    EXPECT_EQ(target.colorTexture(), 0u);
    begin(moved);
    EXPECT_EQ(read(moved).size(), 128u * 64u);
}

TEST_F(Rendering, ShaderErrorsAreReported) {
    const std::string good = "#version 330 core\nvoid main() { gl_Position = vec4(0.0); }";
    EXPECT_THROW(Shader::LoadFromSource("nonsense", good), std::runtime_error);
    EXPECT_THROW(Shader::LoadFromSource(good, "#version 330 core\nvec4 undefined(); out vec4 c;"
                                              "void main() { c = undefined(); }"),
                 std::runtime_error);
    EXPECT_THROW(Shader::LoadFromFiles("no_such.vert", "circle.frag"), std::runtime_error);
}

TEST(CircleInstance, SmallBodiesStayVisible) {
    Camera3D camera;
    Body earth;
    earth.radius = EARTH_RADIUS;
    EXPECT_EQ(MakeCircleInstance(earth, camera, {}).radiusPx, 2.5f);
    EXPECT_EQ(earth.radius, EARTH_RADIUS);
    camera.zoom = 1.0e-4;
    EXPECT_FLOAT_EQ(MakeCircleInstance(earth, camera, {}).radiusPx, 637.1f);
}

TEST(GridSpacing, IsPowerOfTenAndFadesContinuously) {
    for (double zoom = 1.0e-15; zoom < 10.0; zoom *= 1.07) {
        const GridSpacing s = ComputeGridSpacing(zoom);
        const double exponent = std::log10(s.step);
        EXPECT_NEAR(exponent, std::round(exponent), 1e-9);
        EXPECT_GE(s.step * zoom, 11.99);
        EXPECT_LE(s.step * zoom, 120.01);
    }
}

TEST(GravityWells, KeepsHeaviestAndIgnoresTestParticles) {
    Camera3D camera;
    std::vector<Body> bodies(40);
    for (std::size_t i = 0; i < bodies.size(); ++i) bodies[i].mass = 1.0e20 * static_cast<double>(i + 1);
    Body tracer;
    tracer.mass = SOLAR_MASS;
    tracer.affectsGravity = false;
    bodies.push_back(tracer);
    const auto wells = ComputeGravityWells(bodies, camera, {0.0, 0.0, 0.0});
    ASSERT_EQ(wells.size(), static_cast<std::size_t>(kMaxGravityWells));
    EXPECT_FLOAT_EQ(wells[1].z / wells[0].z, 39.0f / 40.0f);
    EXPECT_TRUE(ComputeGravityWells({tracer}, camera, {0.0, 0.0, 0.0}).empty());
}

namespace {

// Adds a catalog object to the world and its visuals to the map.
uint64_t place(PhysicsWorld& world, VisualsMap& visuals, const char* name, glm::dvec3 position = {0.0, 0.0, 0.0},
               glm::dvec3 velocity = {0.0, 0.0, 0.0}) {
    const ObjectPreset& preset = *ObjectCatalog::Find(name);
    const uint64_t id = world.AddBody(ObjectCatalog::MakeBody(preset, position, velocity));
    visuals[id] = ObjectCatalog::MakeVisuals(preset, id);
    return id;
}

}

TEST(Overlays, CometTailPointsAwayFromNearestStar) {
    PhysicsWorld world;
    VisualsMap visuals;
    Camera3D camera;
    place(world, visuals, "Halley's Comet", {0.0, AU, 0.0}, {-3.0e4, 0.0, 0.0});
    EXPECT_TRUE(BuildOverlays(world.bodies, visuals, camera).empty());  // no star, no tail

    place(world, visuals, "Betelgeuse", {-20.0 * AU, AU, 0.0});
    EXPECT_TRUE(BuildOverlays(world.bodies, visuals, camera).empty());  // too cold
    place(world, visuals, "Sun");
    const auto overlays = BuildOverlays(world.bodies, visuals, camera);
    ASSERT_EQ(overlays.size(), 1u);
    EXPECT_NEAR(overlays[0].angle, PI / 2.0, 1e-6);
    // The comet moves to -x. With +x of the tail frame pointing up, +y of it points to -x, so dust bends to -y.
    EXPECT_LT(overlays[0].param, 0.0f);

    world.bodies[0].position = {0.0, 0.0, 0.0};  // on top of the star: no direction
    EXPECT_TRUE(BuildOverlays(world.bodies, visuals, camera).empty());
}

TEST_F(Rendering, EveryCatalogObjectDrawsFiniteAndLeavesBodiesUnchanged) {
    Framebuffer target(true);
    target.Resize(kWidth, kHeight);
    CelestialOverlayRenderer overlays;
    int withOverlay = 0;
    for (const ObjectPreset& preset : ObjectCatalog::All()) {
        SCOPED_TRACE(preset.name);
        PhysicsWorld world;
        VisualsMap visuals;
        place(world, visuals, preset.name.c_str());
        place(world, visuals, "Sun", {0.0, -AU, 0.0});
        const Body before = world.bodies[0];
        for (const double zoom : {1.0e-15, 1.0e-9, 50.0 / before.radius, 10.0}) {
            camera_.zoom = zoom;
            begin(target);
            overlays.Draw(world.bodies, visuals, camera_);
            float brightest = 0.0f;
            for (const glm::vec4& p : read(target)) {
                ASSERT_TRUE(std::isfinite(p.r) && std::isfinite(p.g) && std::isfinite(p.b));
                brightest = std::max(brightest, p.r + p.g + p.b);
            }
            if (zoom == 50.0 / before.radius && brightest > 0.2f) ++withOverlay;
        }
        EXPECT_EQ(world.bodies[0].mass, before.mass);
        EXPECT_EQ(world.bodies[0].radius, before.radius);
        EXPECT_EQ(DrawsAsCircle(preset.type), preset.type != CelestialType::BlackHole && preset.type != CelestialType::Nebula);
    }
    EXPECT_EQ(withOverlay, 7);  // two comets, pulsar, magnetar, two black holes, nebula
}

TEST_F(Rendering, BlackHoleBlocksLightInsideItsPhotonRing) {
    PhysicsWorld world;
    VisualsMap visuals;
    place(world, visuals, "Stellar Black Hole");
    camera_.zoom = 40.0 / world.bodies[0].radius;
    Framebuffer target(true);
    target.Resize(kWidth, kHeight);
    target.Bind();
    glClearColor(0.5f, 0.5f, 0.5f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    CelestialOverlayRenderer overlays;
    overlays.Draw(world.bodies, visuals, camera_);
    const auto pixels = read(target);
    EXPECT_LT(at(pixels, kWidth / 2, kHeight / 2).r, 0.01f);
    EXPECT_LT(at(pixels, kWidth / 2 + 35, kHeight / 2).r, 0.01f);
    EXPECT_GT(at(pixels, kWidth / 2 + 60, kHeight / 2).r, 2.0f);  // ring at 1.5 radii
}

namespace {
float brightness(glm::vec4 p) { return p.r + p.g + p.b; }
}

TEST_F(Rendering, ModelReplacesCircleAcrossTheThreshold) {
    PhysicsWorld world;
    VisualsMap visuals;
    place(world, visuals, "Mars");
    ModelRenderer models;
    Framebuffer target(true);
    target.Resize(kWidth, kHeight);
    const auto draw = [&](double radiusPx) {
        camera_.zoom = radiusPx / world.bodies[0].radius;
        begin(target);
        std::vector<CircleInstance> circles;
        models.Draw(world.bodies, visuals, camera_, circles);
        const bool drewModel = brightness(at(read(target), kWidth / 2, kHeight / 2)) > 0.0f;
        return std::make_pair(drewModel, circles.empty() ? 0.0f : circles[0].color.a);
    };
    EXPECT_EQ(draw(5.99), std::make_pair(false, 1.0f));
    const auto justAbove = draw(6.01);
    EXPECT_TRUE(justAbove.first);
    EXPECT_GT(justAbove.second, 0.99f);  // the circle still covers the model
    EXPECT_NEAR(draw(7.5).second, 0.5f, 0.01f);
    EXPECT_EQ(draw(9.0), std::make_pair(true, 0.0f));

    visuals.begin()->second.modelPath = "missing.glb";
    EXPECT_EQ(draw(100.0), std::make_pair(false, 1.0f));
    visuals.clear();  // debris
    EXPECT_EQ(draw(100.0), std::make_pair(false, 1.0f));
}

TEST_F(Rendering, ModelIsLitFromTheNearestStarAndRestoresState) {
    PhysicsWorld world;
    VisualsMap visuals;
    place(world, visuals, "Moon", {AU, 0.0, 0.0});
    place(world, visuals, "Sun");
    camera_.position = world.bodies[0].position;
    camera_.zoom = 100.0 / world.bodies[0].radius;
    ModelRenderer models;
    Framebuffer target(true);
    target.Resize(kWidth, kHeight);
    begin(target);
    std::vector<CircleInstance> circles;
    models.Draw(world.bodies, visuals, camera_, circles);
    EXPECT_TRUE(circles.empty());
    EXPECT_FALSE(glIsEnabled(GL_DEPTH_TEST) || glIsEnabled(GL_CULL_FACE));

    const auto pixels = read(target);
    const float lit = brightness(at(pixels, kWidth / 2 - 70, kHeight / 2));
    const float dark = brightness(at(pixels, kWidth / 2 + 70, kHeight / 2));
    EXPECT_GT(lit, 5.0f * dark);
    EXPECT_GT(dark, 0.0f);  // ambient floor
    EXPECT_GT(brightness(at(pixels, kWidth / 2 - 96, kHeight / 2)), 0.0f);
    EXPECT_EQ(brightness(at(pixels, kWidth / 2 - 103, kHeight / 2)), 0.0f);  // right size
}

TEST_F(Rendering, StarlightEmissionTintAndStretchChangeTheModel) {
    PhysicsWorld world;
    VisualsMap visuals;
    place(world, visuals, "Moon", {AU, 0.0, 0.0});
    place(world, visuals, "Sun");
    camera_.position = world.bodies[0].position;
    camera_.zoom = 100.0 / world.bodies[0].radius;
    ModelRenderer models;
    Framebuffer target(true);
    target.Resize(kWidth, kHeight);
    const auto draw = [&] {
        begin(target);
        std::vector<CircleInstance> circles;
        models.Draw(world.bodies, visuals, camera_, circles);
        return read(target);
    };
    CelestialVisuals &moon = visuals[world.bodies[0].id], &sun = visuals[world.bodies[1].id];
    const int litX = kWidth / 2 - 70, darkX = kWidth / 2 + 70, y = kHeight / 2;
    const auto before = draw();
    sun.lightIntensity = 3.0f;
    auto after = draw();
    EXPECT_GT(brightness(at(after, litX, y)), 2.0f * brightness(at(before, litX, y)));
    EXPECT_NEAR(brightness(at(after, darkX, y)), brightness(at(before, darkX, y)), 1.0e-3f);
    sun.lightIntensity = 1.0f;
    moon.emission = 1.0f;
    EXPECT_GT(brightness(at(draw(), darkX, y)), 5.0f * brightness(at(before, darkX, y)));
    moon.emission = 0.0f;
    moon.tint = 1.0f;
    moon.color = {1.0f, 0.0f, 0.0f, 1.0f};
    after = draw();
    EXPECT_GT(at(after, litX, y).r, 0.01f);
    EXPECT_EQ(at(after, litX, y).g, 0.0f);
    moon.stretch = {1.0f, 1.0f, 0.5f};
    moon.axialTiltDeg = 90.0f;  // the pole lies in the picture
    after = draw();
    EXPECT_GT(at(before, kWidth / 2, y + 70).a + brightness(at(before, kWidth / 2, y + 70)), 0.0f);
    EXPECT_EQ(brightness(at(after, kWidth / 2, y + 70)), 0.0f);
    EXPECT_GT(brightness(at(after, litX, y)), 0.0f);
}

TEST_F(Rendering, SaturnKeepsItsSizeAndShowsRingsFromBothSides) {
    PhysicsWorld world;
    VisualsMap visuals;
    const uint64_t id = place(world, visuals, "Saturn");
    camera_.zoom = 100.0 / world.bodies[0].radius;
    ModelRenderer models;
    Framebuffer target(true);
    target.Resize(kWidth, kHeight);
    for (const float tilt : {0.0f, 180.0f}) {  // looking straight at one pole, then at the other
        SCOPED_TRACE(tilt);
        visuals[id].axialTiltDeg = tilt;
        begin(target);
        std::vector<CircleInstance> circles;
        models.Draw(world.bodies, visuals, camera_, circles);
        const auto pixels = read(target);
        EXPECT_GT(brightness(at(pixels, kWidth / 2 + 95, kHeight / 2)), 0.1f);       // globe reaches 100 px
        EXPECT_LT(brightness(at(pixels, kWidth / 2 + 112, kHeight / 2)), 0.05f);     // gap inside the rings
        EXPECT_GT(brightness(at(pixels, kWidth / 2 + 185, kHeight / 2)), 0.1f);      // rings
        EXPECT_GT(brightness(at(pixels, kWidth / 2, kHeight / 2 - 185)), 0.1f);
    }
}

TEST_F(Rendering, TrailKeepsTheNewestPointsAndSkipsSmallMoves) {
    PhysicsWorld world;
    const uint64_t id = world.AddBody(Body{});
    TrailRenderer trails;
    const int total = static_cast<int>(TrailRenderer::maxTrailPoints) + 100;
    for (int i = 0; i < total; ++i) {
        world.bodies[0].position = {10.0 * i, 0.0, 0.0};
        trails.Record(world.bodies, 5.0);
        world.bodies[0].position.x += 4.0;  // below the threshold
        trails.Record(world.bodies, 5.0);
    }
    const auto points = trails.Points(id);
    ASSERT_EQ(points.size(), TrailRenderer::maxTrailPoints);
    for (std::size_t i = 0; i < points.size(); ++i) ASSERT_EQ(points[i].x, 10.0 * (100.0 + static_cast<double>(i)));
    trails.Remove(id);
    EXPECT_TRUE(trails.Points(id).empty());
}

TEST_F(Rendering, TrailRelativeToAMovingBodyAndCleanupWhenBodiesVanish) {
    PhysicsWorld world;
    VisualsMap visuals;
    const uint64_t earth = place(world, visuals, "Earth"), moon = place(world, visuals, "Moon");
    TrailRenderer trails;
    trails.SetReferenceBody(earth);
    for (int i = 0; i < 100; ++i) {
        const double angle = 0.05 * i;
        world.bodies[0].position = {1.0e9 * i, 0.0, 0.0};  // carried along, so in fixed space the path is a wave
        world.bodies[1].position = world.bodies[0].position + 3.844e8 * glm::dvec3(std::cos(angle), std::sin(angle), 0.0);
        trails.Record(world.bodies, 1.0e6);
    }
    EXPECT_TRUE(trails.Points(earth).empty());
    ASSERT_EQ(trails.Points(moon).size(), 100u);
    for (const glm::dvec3& p : trails.Points(moon)) EXPECT_NEAR(std::hypot(p.x, p.y) / 3.844e8, 1.0, 1e-6);

    Framebuffer target(true);
    target.Resize(kWidth, kHeight);
    begin(target);
    world.RemoveBody(earth);
    trails.Draw(world.bodies, visuals, camera_);
    EXPECT_EQ(trails.referenceBodyId(), 0u);
    EXPECT_TRUE(trails.Points(moon).empty());  // measured from a body that is gone
    trails.Record(world.bodies, 1.0);
    EXPECT_EQ(trails.Points(moon).size(), 1u);
    world.RemoveBody(moon);
    trails.Draw(world.bodies, visuals, camera_);
    EXPECT_TRUE(trails.Points(moon).empty());
}

TEST_F(Rendering, TrailFadesTowardsItsOldEndFarFromTheOrigin) {
    PhysicsWorld world;
    VisualsMap visuals;
    place(world, visuals, "Moon");
    const glm::dvec3 centre(30.0 * AU, 0.5, 0.0);  // single precision would be off by whole pixels here
    camera_.position = centre;
    camera_.zoom = 1.0e-3;
    TrailRenderer trails;
    for (int x = -200; x <= 200; x += 4) {
        world.bodies[0].position = centre + glm::dvec3(x * 1000.0, 500.0, 0.0);
        trails.Record(world.bodies, 1.0);
    }
    Framebuffer target(true);
    target.Resize(kWidth, kHeight);
    begin(target);
    trails.Draw(world.bodies, visuals, camera_);
    const auto pixels = read(target);
    const auto column = [&](int x) {
        float sum = 0.0f;
        for (int y = kHeight / 2 - 2; y <= kHeight / 2 + 2; ++y) sum += brightness(at(pixels, kWidth / 2 + x, y));
        return sum;
    };
    EXPECT_GT(column(-100), 0.05f);
    EXPECT_GT(column(0), 1.5f * column(-100));
    EXPECT_GT(column(150), 1.2f * column(0));
    EXPECT_EQ(column(-210), 0.0f);
    EXPECT_EQ(column(210), 0.0f);
}

TEST_F(Rendering, LensingPassesTheSceneThroughWithoutBlackHoles) {
    PhysicsWorld world;
    VisualsMap visuals;
    place(world, visuals, "Sun");
    EXPECT_TRUE(BuildLensSources(world.bodies, visuals, camera_).empty());
    Framebuffer scene(true);
    scene.Resize(kWidth, kHeight);
    begin(scene);
    LensingPass lensing;
    EXPECT_EQ(&lensing.Apply(scene, {}), &scene);
}

TEST_F(Rendering, LensingBendsTheSceneAndShadowsTheHole) {
    PhysicsWorld world;
    VisualsMap visuals;
    place(world, visuals, "Stellar Black Hole");
    camera_.zoom = 20.0 / world.bodies[0].radius;  // the shadow is 20 px, the Einstein radius 60 px
    for (int i = 0; i < 20; ++i) world.AddBody(world.bodies[0]);
    EXPECT_EQ(BuildLensSources(world.bodies, visuals, camera_).size(), static_cast<std::size_t>(LensingPass::MAX_LENS_SOURCES));
    world.bodies.resize(1);
    const auto sources = BuildLensSources(world.bodies, visuals, camera_);
    ASSERT_EQ(sources.size(), 1u);

    Framebuffer scene(true);
    scene.Resize(kWidth, kHeight);
    InstancedCircleRenderer circles;
    begin(scene);
    // The lens equation puts an image of a source at 32 px at 32 = x - 3600 / x, so x = 78 px.
    circles.Draw({{{32.0f, 0.0f}, 5.0f, {1.0f, 1.0f, 1.0f, 1.0f}, 0.0f}}, camera_);
    LensingPass lensing;
    const Framebuffer& result = lensing.Apply(scene, sources);
    ASSERT_NE(&result, &scene);
    const auto pixels = read(result);
    EXPECT_GT(brightness(at(pixels, kWidth / 2 + 78, kHeight / 2)), 0.5f);
    EXPECT_LT(brightness(at(pixels, kWidth / 2 + 100, kHeight / 2)), 0.05f);
    EXPECT_EQ(brightness(at(pixels, kWidth / 2, kHeight / 2)), 0.0f);
    EXPECT_EQ(brightness(at(pixels, kWidth / 2 + 10, kHeight / 2)), 0.0f);
    EXPECT_GT(brightness(at(pixels, kWidth / 2, kHeight / 2 + 30)), 0.2f);  // photon ring
}

TEST_F(Rendering, PhenomenaAddLightInsideTheirRadius) {
    camera_.zoom = 1.0;
    PhenomenaRenderer renderer;
    Framebuffer target(true);
    target.Resize(kWidth, kHeight);
    for (const PhenomenonType type : {PhenomenonType::Supernova, PhenomenonType::Hypernova, PhenomenonType::GammaRayBurst,
                                      PhenomenonType::GravitationalWave}) {
        SCOPED_TRACE(PhenomenonName(type));
        PhenomenaManager manager;
        manager.TriggerPhenomenon(type, {0.0, 0.0, 0.0}, 1.0, 200.0);
        manager.Update(0.4);
        begin(target);
        renderer.Draw(manager.active(), camera_);
        const auto pixels = read(target);
        float inside = 0.0f, brightest = 0.0f;
        for (int y = 0; y < kHeight; ++y) {
            for (int x = 0; x < kWidth; ++x) {
                const float value = brightness(at(pixels, x, y));
                if (std::hypot(x - kWidth / 2, y - kHeight / 2) > 202.0) ASSERT_EQ(value, 0.0f);
                inside += value;
                brightest = std::max(brightest, value);
            }
        }
        EXPECT_GT(inside, 100.0f);
        if (type != PhenomenonType::GravitationalWave) EXPECT_GT(brightest, 1.0f);  // enough to bloom
    }
}

TEST_F(Rendering, StarfieldIsSparseAndTooDimToBloom) {
    Framebuffer target(true);
    target.Resize(kWidth, kHeight);
    StarfieldRenderer stars;
    begin(target);
    stars.Draw(camera_);
    int lit = 0;
    float brightest = 0.0f;
    for (const glm::vec4& pixel : read(target)) {
        lit += brightness(pixel) > 0.05f;
        brightest = std::max({brightest, pixel.r, pixel.g, pixel.b});  // what bloom compares with its threshold of 1
    }
    EXPECT_GT(lit, 200);
    EXPECT_LT(lit, kWidth * kHeight / 50);
    EXPECT_GT(brightest, 0.3f);
    EXPECT_LT(brightest, 1.0f);
}

TEST_F(Rendering, NothingOutsideTheViewIsUploaded) {
    PhysicsWorld world;
    VisualsMap visuals;
    camera_.zoom = 1.0e-6;
    for (const char* name : {"Earth", "Orion-style Nebula", "Crab Pulsar"}) {
        place(world, visuals, name, {0.0, 0.0, 0.0});
        world.bodies.back().radius = 1.0e6;  // 1 px
        place(world, visuals, name, {1.0e9, 0.0, 0.0});  // 1000 px from the centre
        world.bodies.back().radius = 1.0e6;
    }
    Body debris;
    world.AddBody(debris);
    debris.position = {0.0, 1.0e9, 0.0};
    world.AddBody(debris);
    std::vector<CircleInstance> circles;
    ModelRenderer models;
    models.Draw(world.bodies, visuals, camera_, circles);
    EXPECT_EQ(circles.size(), 3u);  // Earth, pulsar, debris
    EXPECT_EQ(BuildOverlays(world.bodies, visuals, camera_).size(), 2u);  // nebula, beams
}

TEST_F(Rendering, TrailCrossingTheViewIsDrawnWhenItsBodyIsOutside) {
    PhysicsWorld world;
    VisualsMap visuals;
    place(world, visuals, "Moon");
    camera_.zoom = 1.0e-6;
    TrailRenderer trails;
    for (int x = -1000; x <= 1000; x += 10) {
        world.bodies[0].position = {x * 1.0e6, 0.5e6, 0.0};
        trails.Record(world.bodies, 1.0);
    }
    Framebuffer target(true);
    target.Resize(kWidth, kHeight);
    const auto brightest = [&] {
        begin(target);
        trails.Draw(world.bodies, visuals, camera_);
        float most = 0.0f;
        for (const glm::vec4& p : read(target)) most = std::max(most, brightness(p));
        return most;
    };
    EXPECT_GT(brightest(), 0.1f);
    camera_.position.y = 1.0e9;
    EXPECT_EQ(brightest(), 0.0f);
}

TEST_F(Rendering, ModelsHideWhatIsBehindThemFromAnyDirection) {
    PhysicsWorld world;
    VisualsMap visuals;
    place(world, visuals, "Mars");
    const double r = world.bodies[0].radius;
    Body moon;  // debris: a grey circle 10 px wide on Mars's 100 px
    moon.radius = 0.1 * r;
    world.AddBody(moon);
    SceneRenderer renderer(std::make_shared<ModelRenderer>());
    Framebuffer target(true);
    target.Resize(kWidth, kHeight);
    RenderOptions options;
    options.grid = options.trails = options.stars = options.measure = false;
    options.bloomPasses = 0;
    const auto centre = [&] {
        renderer.Render(world.bodies, visuals, {}, camera_, options, nullptr, target);
        const glm::vec4 p = at(read(target), kWidth / 2, kHeight / 2);
        return p.r - p.b;  // Mars is red, the moon grey
    };
    camera_.zoom = 100.0 / r;
    for (const bool perspective : {false, true}) {
        for (const double elevation : {0.5 * PI, 0.3, 0.0, -0.7}) {
            SCOPED_TRACE(elevation);
            camera_.perspective = perspective;
            camera_.rotation = 0.6;
            camera_.elevation = elevation;
            world.bodies[1].position = -3.0 * r * camera_.Toward();
            EXPECT_GT(centre(), 0.05f);
            world.bodies[1].position = 3.0 * r * camera_.Toward();
            EXPECT_NEAR(centre(), 0.0f, 0.02f);
        }
    }
}

TEST_F(Rendering, WholeSceneDrawsFromEveryAngleWithoutErrors) {
    PhysicsWorld world;
    VisualsMap visuals;
    place(world, visuals, "Sun");
    place(world, visuals, "Saturn", {AU, 0.0, 0.1 * AU});
    place(world, visuals, "Stellar Black Hole", {-AU, 0.5 * AU, 0.0});
    place(world, visuals, "Halley's Comet", {0.0, AU, -0.3 * AU}, {3.0e4, 0.0, 0.0});
    TrailRenderer trails;
    trails.Record(world.bodies, 0.0);
    PhenomenaManager events;
    events.TriggerPhenomenon(PhenomenonType::GammaRayBurst, {0.0, 0.0, 0.0}, 1.0, 0.5 * AU);
    SceneRenderer renderer(std::make_shared<ModelRenderer>());
    Framebuffer target(true);
    target.Resize(kWidth, kHeight);
    RenderOptions options;
    options.warpGrid = true;
    for (const int samples : {0, 4}) {
        options.msaaSamples = samples;
        for (const double elevation : {1.2, 0.2, 0.0, -0.5}) {
            for (const double height : {0.0, 0.4 * AU}) {
                SCOPED_TRACE(elevation);
                camera_.perspective = true;
                camera_.elevation = elevation;
                camera_.position.z = height;
                renderer.Render(world.bodies, visuals, events.active(), camera_, options, &trails, target);
                float sum = 0.0f;
                for (const glm::vec4& p : read(target)) {
                    ASSERT_TRUE(std::isfinite(p.r + p.g + p.b));
                    sum += brightness(p);
                }
                EXPECT_GT(sum, 1000.0f);
            }
        }
    }
}

TEST_F(Rendering, GlErrorsAreCountedAndCleared) {
    EXPECT_EQ(ReportGlErrors("nothing", __FILE__, __LINE__), 0);
    glEnable(0xFFFF);
    EXPECT_EQ(ReportGlErrors("glEnable(0xFFFF), on purpose", __FILE__, __LINE__), 1);
    EXPECT_EQ(ReportGlErrors("nothing", __FILE__, __LINE__), 0);
}
