#include <gtest/gtest.h>

#include <cmath>
#include <glm/geometric.hpp>
#include <random>

#include "physics/PhysicsWorld.hpp"

using namespace gravity;

namespace {

Body makeBody(double mass, glm::dvec3 position, glm::dvec3 velocity = {0.0, 0.0, 0.0}) {
    Body b;
    b.mass = mass;
    b.position = position;
    b.velocity = velocity;
    return b;
}

bool isFinite(glm::dvec3 v) { return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z); }

}

TEST(Body, RadiusFromMassAndDensityMatchesEarth) {
    EXPECT_NEAR(ComputeRadiusFromMassDensity(EARTH_MASS, 5515.0), EARTH_RADIUS, 0.01 * EARTH_RADIUS);
}

TEST(Body, RadiusRejectsNonPositiveInput) {
    EXPECT_EQ(ComputeRadiusFromMassDensity(0.0, 5515.0), 0.0);
    EXPECT_EQ(ComputeRadiusFromMassDensity(EARTH_MASS, 0.0), 0.0);
    EXPECT_EQ(ComputeRadiusFromMassDensity(-1.0, -1.0), 0.0);
}

TEST(PhysicsWorld, IdsAreUniqueAndNeverReused) {
    PhysicsWorld world;
    const uint64_t a = world.AddBody({});
    const uint64_t b = world.AddBody({});
    EXPECT_NE(a, b);
    EXPECT_TRUE(world.RemoveBody(b));
    EXPECT_FALSE(world.RemoveBody(b));
    EXPECT_EQ(world.FindBody(b), nullptr);
    ASSERT_NE(world.FindBody(a), nullptr);
    EXPECT_EQ(world.FindBody(a)->id, a);
    EXPECT_GT(world.AddBody({}), b);
}

TEST(PhysicsWorld, EarthSurfaceGravity) {
    PhysicsWorld world;
    world.softeningLength = 0.0;
    world.AddBody(makeBody(EARTH_MASS, {0.0, 0.0, 0.0}));
    const uint64_t probe = world.AddBody(makeBody(1.0, {EARTH_RADIUS, 0.0, 0.0}));
    world.ComputeAccelerations();
    world.ComputeAccelerations();  // must reset, not accumulate
    EXPECT_NEAR(world.FindBody(probe)->acceleration.x, -9.82, 0.01);
    EXPECT_EQ(world.FindBody(probe)->acceleration.y, 0.0);
}

TEST(PhysicsWorld, NewtonsThirdLaw) {
    std::mt19937_64 rng(42);
    std::uniform_real_distribution<double> position(-AU, AU), logMass(20.0, 30.0);
    PhysicsWorld world;
    for (int i = 0; i < 50; ++i) {
        world.AddBody(makeBody(std::pow(10.0, logMass(rng)), {position(rng), position(rng), position(rng)}));
    }
    world.bodies[3].isStatic = true;  // static bodies still take part in the force sum
    world.ComputeAccelerations();

    glm::dvec3 net{0.0, 0.0, 0.0};
    double scale = 0.0;
    for (const Body& b : world.bodies) {
        net += b.mass * b.acceleration;
        scale += b.mass * glm::length(b.acceleration);
    }
    ASSERT_GT(scale, 0.0);
    EXPECT_LT(glm::length(net) / scale, 1e-12);
}

TEST(PhysicsWorld, CoincidentBodiesStayFinite) {
    for (const double softening : {1.0e5, 0.0}) {
        PhysicsWorld world;
        world.softeningLength = softening;
        world.AddBody(makeBody(SOLAR_MASS, {AU, AU, 0.0}));
        world.AddBody(makeBody(EARTH_MASS, {AU, AU, 0.0}));
        world.ComputeAccelerations();
        for (const Body& b : world.bodies) {
            EXPECT_TRUE(isFinite(b.acceleration));
            EXPECT_EQ(b.acceleration, glm::dvec3(0.0));
        }
        EXPECT_TRUE(std::isfinite(world.ComputeTotalEnergy()));
    }
}

TEST(PhysicsWorld, TestParticleFeelsButDoesNotExertGravity) {
    PhysicsWorld world;
    const uint64_t source = world.AddBody(makeBody(EARTH_MASS, {0.0, 0.0, 0.0}));
    Body particle = makeBody(EARTH_MASS, {1.0e8, 0.0, 0.0});
    particle.affectsGravity = false;
    const uint64_t probe = world.AddBody(particle);
    world.ComputeAccelerations();
    EXPECT_EQ(world.FindBody(source)->acceleration, glm::dvec3(0.0));
    EXPECT_LT(world.FindBody(probe)->acceleration.x, 0.0);
}

TEST(PhysicsWorld, ForceIsGradientOfPotential) {
    PhysicsWorld world;
    world.softeningLength = 1.0e7;  // large enough to matter at this separation
    world.gravityScale = 2.0;
    world.AddBody(makeBody(EARTH_MASS, {0.0, 0.0, 0.0}));
    world.AddBody(makeBody(LUNAR_MASS, {3.0e7, 0.0, 0.0}));
    world.ComputeAccelerations();
    const double force = world.bodies[1].mass * world.bodies[1].acceleration.x;

    const double h = 1.0e3;
    world.bodies[1].position.x += h;
    const double after = world.ComputeTotalPotentialEnergy();
    world.bodies[1].position.x -= 2.0 * h;
    const double before = world.ComputeTotalPotentialEnergy();
    EXPECT_NEAR(-(after - before) / (2.0 * h) / force, 1.0, 1e-6);
}

TEST(PhysicsWorld, DiagnosticsMatchHandComputedValues) {
    PhysicsWorld world;
    world.softeningLength = 0.0;
    world.AddBody(makeBody(2.0, {0.0, 0.0, 0.0}, {3.0, 0.0, 0.0}));
    world.AddBody(makeBody(6.0, {4.0, 0.0, 0.0}, {0.0, 1.0, 0.0}));
    EXPECT_DOUBLE_EQ(world.ComputeTotalKineticEnergy(), 12.0);
    EXPECT_DOUBLE_EQ(world.ComputeTotalPotentialEnergy(), -3.0 * G);
    EXPECT_DOUBLE_EQ(world.ComputeTotalEnergy(), 12.0 - 3.0 * G);
    EXPECT_EQ(world.ComputeTotalMomentum(), glm::dvec3(6.0, 6.0, 0.0));
    EXPECT_EQ(world.ComputeTotalAngularMomentum(), glm::dvec3(0.0, 0.0, 24.0));
    EXPECT_EQ(world.ComputeCenterOfMass(), glm::dvec3(3.0, 0.0, 0.0));
}

TEST(PhysicsWorld, EmptyWorldIsSafe) {
    PhysicsWorld world;
    world.ComputeAccelerations();
    EXPECT_EQ(world.ComputeTotalEnergy(), 0.0);
    EXPECT_EQ(world.ComputeCenterOfMass(), glm::dvec3(0.0));
}
