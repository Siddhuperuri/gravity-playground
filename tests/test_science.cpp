#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <glm/geometric.hpp>

#include "astronomy/GravityField.hpp"
#include "astronomy/ObjectCatalog.hpp"
#include "astronomy/OrbitalMechanics.hpp"
#include "rendering/MapOverlay.hpp"
#include "rendering/ScienceOverlay.hpp"

using namespace gravity;

namespace {

struct SunAndEarth : testing::Test {
    void SetUp() override {
        world.softeningLength = 0.0;
        for (const char* name : {"Sun", "Earth"}) {
            const ObjectPreset& p = *ObjectCatalog::Find(name);
            const uint64_t id = world.AddBody(ObjectCatalog::MakeBody(p));
            visuals[id] = ObjectCatalog::MakeVisuals(p, id);
        }
        earth().position = {AU, 0.0, 0.0};
        earth().velocity = {0.0, std::sqrt(G * (sun().mass + earth().mass) / AU), 0.0};
    }
    Body& sun() { return world.bodies[0]; }
    Body& earth() { return world.bodies[1]; }
    PhysicsWorld world;
    VisualsMap visuals;
    Camera3D camera;
};

}

TEST_F(SunAndEarth, FieldMatchesTheSimulationAndThePotentialItsSlope) {
    world.softeningLength = 1.0e8;
    world.bodies[0].haloMass = 1.0e30;
    world.bodies[0].haloRadius = 0.3 * AU;
    world.ComputeAccelerations();
    EXPECT_LT(glm::length(FieldAt(world, earth().position, earth().id).acceleration - earth().acceleration) / glm::length(earth().acceleration), 1e-12);
    const glm::dvec3 p(0.3 * AU, 0.4 * AU, 0.2 * AU);
    const double h = 1.0e5;
    glm::dvec3 slope;
    for (int i = 0; i < 3; ++i) {
        glm::dvec3 step(0.0);
        step[i] = h;
        slope[i] = -(FieldAt(world, p + step).potential - FieldAt(world, p - step).potential) / (2.0 * h);
    }
    const glm::dvec3 a = FieldAt(world, p).acceleration;
    EXPECT_LT(glm::length(slope - a) / glm::length(a), 1e-5);
    EXPECT_EQ(FieldAt(world, std::vector<glm::dvec3>(50, p))[49].potential, FieldAt(world, p).potential);
}

TEST_F(SunAndEarth, InsideABodyThePullFallsToZeroAtItsCentre) {
    const double r = sun().radius;
    EXPECT_NEAR(glm::length(FieldAt(world, {0.0, 0.5 * r, 0.0}, earth().id).acceleration) / (G * sun().mass / (r * r)), 0.5, 1e-9);
    EXPECT_NEAR(FieldAt(world, {0.0, 0.999999 * r, 0.0}).potential / FieldAt(world, {0.0, 1.000001 * r, 0.0}).potential, 1.0, 1e-5);
}

TEST_F(SunAndEarth, HillAndRocheMatchKnownValues) {
    EXPECT_NEAR(HillRadius(earth(), sun()), 1.496e9, 0.005e9);
    const Body moon = ObjectCatalog::MakeBody(*ObjectCatalog::Find("Moon"));
    EXPECT_NEAR(RocheLimit(earth(), moon.density), 1.838e7, 0.02e7);  // 18,381 km for a fluid Moon
}

TEST_F(SunAndEarth, LagrangePointsAreAtRestInTheTurningFrame) {
    for (const double mass : {5.97219e24, 1.898e27, 5.0e29}) {
        earth().mass = mass;
        earth().velocity = {0.0, std::sqrt(G * (sun().mass + mass) / AU), 0.0};
        const LagrangePoints l = ComputeLagrangePoints(sun(), earth());
        const double rate2 = G * (sun().mass + mass) / (AU * AU * AU);
        const glm::dvec3 centre = world.ComputeCenterOfMass();
        for (const glm::dvec3& p : l.points) {
            const glm::dvec3 net = FieldAt(world, p).acceleration + rate2 * (p - centre);
            EXPECT_LT(glm::length(net) / (rate2 * AU), 1e-7);
        }
        EXPECT_GT(l.points[3].y, 0.0);  // L4 leads
        EXPECT_EQ(l.triangularStable, mass < 1.0e29);
    }
    earth().mass = EARTH_MASS;
    const LagrangePoints l = ComputeLagrangePoints(sun(), earth());
    EXPECT_NEAR(AU - l.points[0].x, 1.4915e9, 0.005e9);
    EXPECT_NEAR(l.points[1].x - AU, 1.5015e9, 0.005e9);
}

TEST_F(SunAndEarth, OverlaysShowWhatIsSwitchedOnAndChangeNothing) {
    const std::vector<Body> before = world.bodies;
    for (const bool perspective : {false, true}) {
        for (const double elevation : {0.5 * PI, 0.5, 0.0}) {
            camera.perspective = perspective;
            camera.elevation = elevation;
            EXPECT_TRUE(BuildScienceOverlay(world, visuals, camera, {}, 0).labels.empty());
            for (int i = 0; i < static_cast<int>(Science::Count); ++i) {
                SCOPED_TRACE(i);
                ScienceOptions options;
                options[static_cast<Science>(i)] = true;
                Camera3D view = camera;
                if (static_cast<Science>(i) == Science::HillSpheres) view.position = earth().position, view.zoom = 1.0e-7;
                if (static_cast<Science>(i) == Science::RocheLimits) view.zoom = 1.0e-7;
                const ScienceOverlay o = BuildScienceOverlay(world, visuals, view, options, 0);
                EXPECT_FALSE(o.labels.empty());
                EXPECT_FALSE(o.lines.empty() && o.rings.empty() && static_cast<Science>(i) != Science::EscapeVelocity);
                for (const auto& l : o.lines) ASSERT_TRUE(std::isfinite(l.from.x + l.from.y + l.to.x + l.to.y));
            }
        }
    }
    for (std::size_t i = 0; i < before.size(); ++i) EXPECT_EQ(world.bodies[i].position, before[i].position);
}

TEST_F(SunAndEarth, ArrowsPointAtTheSun) {
    ScienceOptions options;
    options[Science::Acceleration] = true;
    const ScienceOverlay o = BuildScienceOverlay(world, visuals, camera, options, earth().id);
    ASSERT_EQ(o.lines.size(), 2u);
    EXPECT_LT(o.lines[0].to.x, o.lines[0].from.x);
    EXPECT_NEAR(o.lines[0].to.y, o.lines[0].from.y, 1e-3);
    EXPECT_EQ(o.labels[0].text, "a 0.00593 m/s\u00b2");
}

TEST_F(SunAndEarth, OrbitPathIsTheEllipseThatTheBodyFollows) {
    earth().velocity *= 1.1;
    earth().velocity.z = 5000.0;
    camera.zoom = 300.0 / AU;
    const MapOverlay o = BuildMapOverlay(world, visuals, camera, false, true, 0, 17.0f);
    ASSERT_FALSE(o.paths.empty());
    EXPECT_TRUE(o.labels.empty());
    // Move along the real orbit: every place must lie on the drawn line.
    const double mu = G * (sun().mass + earth().mass);
    glm::dvec3 r = earth().position, v = earth().velocity;
    const double dt = 3600.0;
    for (int i = 0; i < 9000; ++i) {
        v += -0.5 * dt * mu / std::pow(glm::length(r), 3.0) * r;
        r += dt * v;
        v += -0.5 * dt * mu / std::pow(glm::length(r), 3.0) * r;
        const glm::vec2 at = camera.WorldToScreen(r);
        if (i % 500 != 0 || glm::length(at - camera.WorldToScreen(earth().position)) < 12.0f) continue;
        float nearest = 1.0e9f;
        for (const auto& path : o.paths) {
            for (std::size_t k = 1; k < path.points.size(); ++k) {
                const glm::vec2 a = path.points[k - 1], b = path.points[k] - a;
                const float t = std::clamp(glm::dot(at - a, b) / std::max(glm::dot(b, b), 1e-6f), 0.0f, 1.0f);
                nearest = std::min(nearest, glm::length(at - a - t * b));
            }
        }
        EXPECT_LT(nearest, 1.0f) << i;
    }
    earth().velocity *= 3.0;  // escapes
    EXPECT_TRUE(BuildMapOverlay(world, visuals, camera, false, true, 0, 17.0f).paths.empty());
}

TEST_F(SunAndEarth, OrbitAroundTwoStarsIsAroundTheirCentre) {
    // The Sun split into two halves, 0.1 AU apart and circling each other.
    Body other = sun();
    const double speed = std::sqrt(G * sun().mass / (0.1 * AU));
    sun().mass = other.mass = 0.5 * other.mass;
    const glm::dvec3 middle = other.position, drift = other.velocity;
    sun().position = middle + glm::dvec3(0.05 * AU, 0.0, 0.0);
    sun().velocity = drift + glm::dvec3(0.0, 0.5 * speed, 0.0);
    other.position = middle - glm::dvec3(0.05 * AU, 0.0, 0.0);
    other.velocity = drift - glm::dvec3(0.0, 0.5 * speed, 0.0);
    const uint64_t id = world.AddBody(other);
    visuals[id] = visuals.at(sun().id);
    visuals[id].bodyId = id;
    camera.zoom = 300.0 / AU;
    const MapOverlay o = BuildMapOverlay(world, visuals, camera, false, true, 0, 17.0f);
    ASSERT_FALSE(o.paths.empty());
    for (const auto& path : o.paths) {
        EXPECT_EQ(path.bodyId, earth().id);
        for (const glm::vec2 at : path.points) EXPECT_NEAR(glm::length(at - camera.WorldToScreen(middle)), 300.0f, 6.0f);
    }
}

TEST_F(SunAndEarth, NamesStayApartAndLeaveOutTheSelection) {
    camera.zoom = 300.0 / AU;
    EXPECT_EQ(BuildMapOverlay(world, visuals, camera, true, false, 0, 17.0f).labels.size(), 2u);
    const MapOverlay selected = BuildMapOverlay(world, visuals, camera, true, false, earth().id, 17.0f);
    ASSERT_EQ(selected.labels.size(), 1u);
    EXPECT_EQ(selected.labels[0].text, "Sun");
    for (int i = 0; i < 300; ++i) {  // a heap in one place
        const uint64_t id = world.AddBody(earth());
        visuals[id] = visuals[earth().id];
        visuals[id].bodyId = id;
    }
    EXPECT_LT(BuildMapOverlay(world, visuals, camera, true, true, 0, 17.0f).labels.size(), 10u);
    visuals.clear();
    EXPECT_TRUE(BuildMapOverlay(world, visuals, camera, true, true, 0, 17.0f).labels.empty());
}

TEST(ShortName, CutsLongNamesBetweenCharacters) {
    EXPECT_EQ(ShortName("Earth"), "Earth");
    EXPECT_EQ(ShortName("two\nlines"), "two");
    EXPECT_EQ(ShortName(std::string(40, 'a')), std::string(28, 'a') + "...");
    std::string wide;
    for (int i = 0; i < 20; ++i) wide += "\xE5\x9C\x9F";  // three bytes each
    EXPECT_EQ(ShortName(wide), wide.substr(0, 27) + "...");
}
