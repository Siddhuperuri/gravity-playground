#include <gtest/gtest.h>

#include <cmath>
#include <glm/geometric.hpp>

#include "astronomy/ObjectCatalog.hpp"
#include "physics/Constants.hpp"
#include "physics/Integrator.hpp"
#include "physics/Orbits.hpp"

using namespace gravity;

namespace {

Body make(const char* name, glm::dvec3 position = {0.0, 0.0, 0.0}, glm::dvec3 velocity = {0.0, 0.0, 0.0}) {
    return ObjectCatalog::MakeBody(*ObjectCatalog::Find(name), position, velocity);
}

struct SunEarth : testing::Test {
    PhysicsWorld world;
    uint64_t sun = world.AddBody(make("Sun"));
    uint64_t earth = world.AddBody(make("Earth", {AU, 0.0, 0.0}, {0.0, 29784.0, 0.0}));
};

}

TEST_F(SunEarth, DominantAttractorIsTheBodyBeingOrbited) {
    const glm::dvec3 moonPosition(AU + 3.844e8, 0.0, 0.0);  // where the Sun's pull is the stronger one
    const uint64_t moon = world.AddBody(make("Moon", moonPosition));
    EXPECT_EQ(Orbits::DominantAttractor(world, moonPosition, LUNAR_MASS, moon)->id, earth);
    EXPECT_EQ(Orbits::DominantAttractor(world, {AU, 0.0, 0.0}, EARTH_MASS, earth)->id, sun);
    EXPECT_EQ(Orbits::DominantAttractor(world, {0.0, 0.5 * AU, 0.0})->id, sun);
    EXPECT_EQ(Orbits::DominantAttractor(world, {0.0, 0.0, 0.0}, 1.0e40), nullptr);
    EXPECT_EQ(Orbits::DominantAttractor(PhysicsWorld{}, {0.0, 0.0, 0.0}), nullptr);
}

TEST_F(SunEarth, PredictionMatchesTheSimulationAndLeavesTheWorldAlone) {
    Body probe = make("Mars", {0.0, 1.5 * AU, 0.0});
    probe.velocity = {-Orbits::CircularSpeed(world, world.bodies[0], probe), 0.0, 0.0};
    const std::vector<Body> before = world.bodies;
    const bool stale = world.accelerationsStale;
    const auto path = Orbits::Predict(world, probe, 3600.0);
    ASSERT_EQ(world.bodies.size(), before.size());
    for (std::size_t i = 0; i < before.size(); ++i) {
        EXPECT_EQ(world.bodies[i].position, before[i].position);
        EXPECT_EQ(world.bodies[i].velocity, before[i].velocity);
        EXPECT_EQ(world.bodies[i].acceleration, before[i].acceleration);
        EXPECT_EQ(world.bodies[i].id, before[i].id);
    }
    EXPECT_EQ(world.nextId, 3u);
    EXPECT_EQ(world.accelerationsStale, stale);

    ASSERT_EQ(path.points.size(), 121u);
    EXPECT_FALSE(path.impact);
    EXPECT_LT(glm::length(path.points.back() - probe.position), 0.01 * AU);  // one closed orbit

    const uint64_t id = world.AddBody(probe);
    const double year = 2.0 * PI * 1.5 * AU / glm::length(probe.velocity);
    const int half = static_cast<int>(std::round(0.5 * year / 3600.0));
    for (int i = 0; i < half; ++i) Integrator::Step(world, 3600.0);
    const glm::dvec3 real = world.FindBody(id)->position - world.FindBody(sun)->position;
    EXPECT_LT(glm::length(path.points[60] - real), 0.001 * AU);
}

TEST_F(SunEarth, PathNearAPlanetIsShownRelativeToIt) {
    const Body& planet = world.bodies[1];
    Body moon = make("Moon", planet.position + glm::dvec3(3.844e8, 0.0, 0.0));
    moon.velocity = planet.velocity + glm::dvec3(0.0, Orbits::CircularSpeed(world, planet, moon), 0.0);
    const auto path = Orbits::Predict(world, moon, 3600.0);
    for (const glm::dvec3& p : path.points) EXPECT_NEAR(glm::length(p - planet.position) / 3.844e8, 1.0, 0.05);
}

TEST_F(SunEarth, FallingBodyEndsInAnImpact) {
    const auto path = Orbits::Predict(world, make("Mars", {0.0, 0.02 * AU, 0.0}), 600.0);
    EXPECT_TRUE(path.impact);
    EXPECT_LT(path.points.size(), 121u);
}

TEST(Orbits, EmptyWorldGivesAStraightLine) {
    const auto path = Orbits::Predict(PhysicsWorld{}, make("Earth", {5.0, 0.0, 0.0}, {10.0, 0.0, 0.0}), 1.0);
    ASSERT_EQ(path.points.size(), 121u);
    EXPECT_NEAR(path.points.back().x, 5.0 + 10.0 * 120.0 * 8.0, 1e-6);
    EXPECT_FALSE(path.impact);
}

TEST_F(SunEarth, StableStepOnlyShrinksWhenSomethingIsClose) {
    EXPECT_EQ(Integrator::StableStep(world, 3600.0), 3600.0);
    EXPECT_EQ(Integrator::StableStep(PhysicsWorld{}, 3600.0), 3600.0);
    const uint64_t satellite = world.AddBody(make("Bennu", {AU + 7.0e6, 0.0, 0.0}, {0.0, 29784.0 + 7546.0, 0.0}));
    const double dt = Integrator::StableStep(world, 3600.0);
    EXPECT_EQ(dt, 3600.0 / 128.0);  // a 97 minute orbit
    EXPECT_EQ(Integrator::StableStep(world, 3600.0, sun), 3600.0);
    EXPECT_EQ(Integrator::StableStep(world, 3600.0, satellite), dt);
}

TEST_F(SunEarth, LowOrbitStaysInOrbit) {
    const uint64_t id = world.AddBody(make("Bennu", {AU + 7.0e6, 0.0, 0.0}));
    world.bodies[2].velocity =
        world.bodies[1].velocity + glm::dvec3(0.0, Orbits::CircularSpeed(world, world.bodies[1], world.bodies[2]), 0.0);
    const auto altitude = [&] { return glm::length(world.FindBody(id)->position - world.FindBody(earth)->position); };
    PhysicsWorld coarse = world;
    for (double t = 0.0; t < 60.0 * 86400.0;) {  // about 890 orbits
        const double dt = Integrator::StableStep(world, 3600.0);
        Integrator::Step(world, dt);
        t += dt;
        ASSERT_NEAR(altitude() / 7.0e6, 1.0, 0.01);
    }
    for (int i = 0; i < 24; ++i) Integrator::Step(coarse, 3600.0);  // what used to happen
    EXPECT_GT(glm::length(coarse.bodies[2].position - coarse.bodies[1].position), 1.0e8);
}

TEST_F(SunEarth, LowOrbitPreviewClosesAndEccentricOrbitKeepsItsEnergy) {
    Body satellite = make("Bennu", {AU + 7.0e6, 0.0, 0.0});
    const double circular = Orbits::CircularSpeed(world, world.bodies[1], satellite);
    satellite.velocity = world.bodies[1].velocity + glm::dvec3(0.0, circular, 0.0);
    const auto path = Orbits::Predict(world, satellite, 3600.0);
    ASSERT_EQ(path.points.size(), 121u);
    EXPECT_FALSE(path.impact);
    for (const glm::dvec3& p : path.points) EXPECT_NEAR(glm::length(p - glm::dvec3(AU, 0.0, 0.0)) / 7.0e6, 1.0, 0.01);

    PhysicsWorld pair;  // eccentricity 0.9: the step size changes twice per orbit
    pair.AddBody(make("Earth"));
    pair.AddBody(make("Bennu", {7.0e6, 0.0, 0.0}, {0.0, circular * std::sqrt(1.9), 0.0}));
    const auto energy = [&] {
        const Body &e = pair.bodies[0], &b = pair.bodies[1];
        const glm::dvec3 v = b.velocity - e.velocity;
        const double r = glm::length(b.position - e.position);
        return 0.5 * glm::dot(v, v) - G * e.mass / std::sqrt(r * r + pair.softeningLength * pair.softeningLength);
    };
    const double before = energy();
    for (double t = 0.0; t < 200.0 * 184000.0;) {  // about 200 orbits
        const double dt = Integrator::StableStep(pair, 3600.0);
        Integrator::Step(pair, dt);
        t += dt;
    }
    EXPECT_NEAR(energy() / before, 1.0, 0.05);
}
