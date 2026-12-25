#include <gtest/gtest.h>

#include <cmath>
#include <glm/geometric.hpp>

#include "astronomy/ObjectCatalog.hpp"
#include "astronomy/RelativisticEffects.hpp"
#include "astronomy/SystemGenerator.hpp"
#include "physics/CollisionSystem.hpp"
#include "physics/Constants.hpp"
#include "physics/Integrator.hpp"

using namespace gravity;

namespace {

uint64_t place(PhysicsWorld& world, VisualsMap& visuals, const char* name, glm::dvec3 position = {0.0, 0.0, 0.0}, glm::dvec3 velocity = {0.0, 0.0, 0.0}) {
    const ObjectPreset& preset = *ObjectCatalog::Find(name);
    const uint64_t id = world.AddBody(ObjectCatalog::MakeBody(preset, position, velocity));
    visuals[id] = ObjectCatalog::MakeVisuals(preset, id);
    return id;
}

double totalMass(const PhysicsWorld& world) {
    double mass = 0.0;
    for (const Body& b : world.bodies) mass += b.mass;
    return mass;
}

}

TEST(Relativistic, Radii) {
    EXPECT_NEAR(ComputeSchwarzschildRadius(SOLAR_MASS) / 2953.25, 1.0, 1e-3);
    EXPECT_DOUBLE_EQ(ComputeISCO(SOLAR_MASS), 3.0 * ComputeSchwarzschildRadius(SOLAR_MASS));
    // A fluid Moon would break up about 18,400 km from Earth's centre.
    EXPECT_NEAR(ComputeRocheLimit(EARTH_RADIUS, 5515.0, 3344.0) / 1.837e7, 1.0, 0.01);
    for (const double bad : {0.0, -1.0, std::nan("")}) {
        EXPECT_EQ(ComputeRocheLimit(bad, 5515.0, 3344.0), 0.0);
        EXPECT_EQ(ComputeRocheLimit(EARTH_RADIUS, bad, 3344.0), 0.0);
        EXPECT_EQ(ComputeRocheLimit(EARTH_RADIUS, 5515.0, bad), 0.0);
    }
}

TEST(Relativistic, InspiralFollowsPetersFormulaAndKeepsMomentum) {
    PhysicsWorld world;
    VisualsMap visuals;
    GenerateSystem(SystemPresetType::CompactBinary, {}, world, visuals);
    const auto separation = [&world] { return glm::length(world.bodies[1].position - world.bodies[0].position); };
    const double m = world.bodies[0].mass, start = separation();
    const double mergerTime = 5.0 / 256.0 * std::pow(c, 5) * std::pow(start, 4) / (std::pow(G, 3) * 2.0 * m * m * m);

    PhysicsWorld newtonian = world;
    double t = 0.0;
    while (t < 0.5 * mergerTime) {
        const double dt = Integrator::StableStep(world, 0.01);
        Integrator::Step(world, dt);
        ApplyCompactBinaryInspiral(world, visuals, dt, true);
        t += dt;
    }
    EXPECT_NEAR(separation() / (start * std::pow(0.5, 0.25)), 1.0, 0.02);
    EXPECT_LT(glm::length(world.ComputeTotalMomentum()) / (m * glm::length(world.bodies[0].velocity)), 1e-9);

    const std::vector<Body> before = newtonian.bodies;
    ApplyCompactBinaryInspiral(newtonian, visuals, 0.01, false);
    EXPECT_EQ(newtonian.bodies[0].velocity, before[0].velocity);

    while (world.bodies.size() == 2 && t < 1.2 * mergerTime) {
        const double dt = Integrator::StableStep(world, 0.01);
        Integrator::Step(world, dt);
        ApplyCompactBinaryInspiral(world, visuals, dt, true);
        CollisionSystem::ResolveCollisions(world, {});
        t += dt;
    }
    EXPECT_EQ(world.bodies.size(), 1u);
    EXPECT_NEAR(t / mergerTime, 1.0, 0.1);
}

TEST(Relativistic, InspiralIgnoresDistantAndOrdinaryPairs) {
    PhysicsWorld world;
    VisualsMap visuals;
    place(world, visuals, "Sun", {0.0, 0.0, 0.0}, {0.0, 10.0, 0.0});
    place(world, visuals, "Stellar Black Hole", {1.0e5, 0.0, 0.0}, {0.0, -10.0, 0.0});
    place(world, visuals, "Stellar Black Hole", {1.0e10, 0.0, 0.0}, {0.0, 20.0, 0.0});
    ApplyCompactBinaryInspiral(world, visuals, 1.0, true);
    EXPECT_EQ(world.bodies[0].velocity.y, 10.0);
    EXPECT_EQ(world.bodies[1].velocity.y, -10.0);
    EXPECT_EQ(world.bodies[2].velocity.y, 20.0);
}

TEST(Relativistic, TidalDisruptionConservesMassMomentumAndCentre) {
    PhysicsWorld world;
    VisualsMap visuals;
    const uint64_t hole = place(world, visuals, "Stellar Black Hole");
    const uint64_t star = place(world, visuals, "Sun", {3.0e9, 0.0, 0.0}, {-1.0e5, 6.0e5, 0.0});
    const uint64_t safe = place(world, visuals, "Sun", {0.0, 9.0e9, 0.0});  // the limit is about 3.6e9 m
    const double mass = totalMass(world);
    const glm::dvec3 momentum = world.ComputeTotalMomentum(), centre = world.ComputeCenterOfMass();

    CheckTidalDisruption(world, visuals, false);
    EXPECT_NE(world.FindBody(star), nullptr);
    CheckTidalDisruption(world, visuals, true);
    EXPECT_EQ(world.FindBody(star), nullptr);
    EXPECT_EQ(visuals.count(star), 0u);
    EXPECT_NE(world.FindBody(hole), nullptr);
    EXPECT_NE(world.FindBody(safe), nullptr);
    const std::size_t pieces = world.bodies.size() - 2;
    EXPECT_GE(pieces, 24u);
    EXPECT_LE(pieces, 48u);
    EXPECT_EQ(visuals.size(), world.bodies.size());
    EXPECT_NEAR(totalMass(world) / mass, 1.0, 1e-12);
    EXPECT_LT(glm::length(world.ComputeTotalMomentum() - momentum) / glm::length(momentum), 1e-12);
    EXPECT_LT(glm::length(world.ComputeCenterOfMass() - centre), 1.0);

    CheckTidalDisruption(world, visuals, true);  // debris is not torn up again
    EXPECT_EQ(world.bodies.size(), pieces + 2);
    EXPECT_TRUE(CollisionSystem::ResolveCollisions(world, {}).empty());
}

TEST(Relativistic, AccretionDiskOrbitsItsHost) {
    PhysicsWorld world;
    VisualsMap visuals;
    const uint64_t hole = place(world, visuals, "Stellar Black Hole", {5.0e9, 0.0, 0.0}, {3.0e4, 0.0, 0.0});
    SpawnAccretionDisk(hole, 100, 1.0e8, 6.0e8, world, visuals);
    ASSERT_EQ(world.bodies.size(), 101u);
    const auto radius = [&world](std::size_t i) { return glm::length(world.bodies[i].position - world.bodies[0].position); };
    std::vector<double> before;
    for (std::size_t i = 1; i <= 100; ++i) {
        before.push_back(radius(i));
        EXPECT_GE(radius(i), 0.999e8);
        EXPECT_LE(radius(i), 6.001e8);
    }
    for (int i = 0; i < 2000; ++i) Integrator::Step(world, 1.0);
    for (std::size_t i = 1; i <= 100; ++i) EXPECT_NEAR(radius(i) / before[i - 1], 1.0, 0.01);
    const glm::vec4 inner = visuals.at(world.bodies[1].id).color, outer = visuals.at(world.bodies[100].id).color;
    EXPECT_GT(inner.b, inner.r);
    EXPECT_GT(outer.r, 1.5f * outer.b);

    SpawnAccretionDisk(999, 100, 1.0e8, 6.0e8, world, visuals);
    SpawnAccretionDisk(hole, 100, 6.0e8, 1.0e8, world, visuals);
    EXPECT_EQ(world.bodies.size(), 101u);
}
