#include <gtest/gtest.h>

#include <cmath>
#include <glm/geometric.hpp>

#include "physics/CollisionSystem.hpp"
#include "physics/Integrator.hpp"

using namespace gravity;
using CollisionSystem::ResolveCollisions;

namespace {

Body sphere(double mass, glm::dvec3 position, glm::dvec3 velocity) {
    Body b;
    b.mass = mass;
    b.position = position;
    b.velocity = velocity;
    b.radius = ComputeRadiusFromMassDensity(mass, b.density);
    return b;
}

// Overlapping, off-centre and approaching, far from the origin so that rounding matters.
PhysicsWorld approachingPair(double speed = 8000.0) {
    PhysicsWorld world;
    world.AddBody(sphere(LUNAR_MASS, {AU, AU, 0.0}, {speed, 300.0, 0.0}));
    world.AddBody(sphere(EARTH_MASS, {AU + 6.0e6, AU + 2.0e6, 0.0}, {-100.0, 50.0, 0.0}));
    return world;
}

CollisionConfig withMode(CollisionMode mode) {
    CollisionConfig config;
    config.mode = mode;
    return config;
}

double totalMass(const PhysicsWorld& world) {
    double total = 0.0;
    for (const Body& b : world.bodies) total += b.mass;
    return total;
}

void expectSameMomentum(glm::dvec3 actual, glm::dvec3 expected) {
    EXPECT_LT(glm::length(actual - expected) / glm::length(expected), 1e-12);
}

void expectNoOverlaps(const PhysicsWorld& world) {
    for (std::size_t i = 0; i < world.bodies.size(); ++i) {
        for (std::size_t j = i + 1; j < world.bodies.size(); ++j) {
            const Body &a = world.bodies[i], &b = world.bodies[j];
            EXPECT_GE(glm::length(b.position - a.position), a.radius + b.radius) << i << "," << j;
        }
    }
}

}

TEST(Collisions, ElasticBounceConservesMomentumAndEnergyAndSeparates) {
    PhysicsWorld world = approachingPair();
    const glm::dvec3 momentum = world.ComputeTotalMomentum();
    const glm::dvec3 center = world.ComputeCenterOfMass();
    const double energy = world.ComputeTotalKineticEnergy();
    const glm::dvec3 before = world.bodies[0].velocity;

    const auto events = ResolveCollisions(world, withMode(CollisionMode::ElasticBounce));
    ASSERT_EQ(events.size(), 1u);
    EXPECT_NEAR(events[0].relativeSpeed, glm::length(glm::dvec3(8100.0, 250.0, 0.0)), 1e-6);
    EXPECT_NE(world.bodies[0].velocity, before);
    expectSameMomentum(world.ComputeTotalMomentum(), momentum);
    EXPECT_NEAR(world.ComputeTotalKineticEnergy() / energy, 1.0, 1e-12);
    EXPECT_LT(glm::length(world.ComputeCenterOfMass() - center), 1e-2);
    expectNoOverlaps(world);
    EXPECT_TRUE(ResolveCollisions(world, withMode(CollisionMode::ElasticBounce)).empty());
}

TEST(Collisions, InelasticBounceAppliesRestitution) {
    PhysicsWorld world;
    world.AddBody(sphere(EARTH_MASS, {0.0, 0.0, 0.0}, {1000.0, 0.0, 0.0}));
    world.AddBody(sphere(EARTH_MASS, {1.0e7, 0.0, 0.0}, {-1000.0, 0.0, 0.0}));
    ResolveCollisions(world, withMode(CollisionMode::InelasticBounce));
    EXPECT_NEAR(world.bodies[0].velocity.x, -800.0, 1e-9);
    EXPECT_NEAR(world.bodies[1].velocity.x, 800.0, 1e-9);
}

TEST(Collisions, SeparatingBodiesGetNoImpulse) {
    PhysicsWorld world;
    world.AddBody(sphere(EARTH_MASS, {0.0, 0.0, 0.0}, {-10.0, 0.0, 0.0}));
    world.AddBody(sphere(EARTH_MASS, {1.0e7, 0.0, 0.0}, {10.0, 0.0, 0.0}));
    ResolveCollisions(world, withMode(CollisionMode::ElasticBounce));
    EXPECT_EQ(world.bodies[0].velocity.x, -10.0);
    EXPECT_EQ(world.bodies[1].velocity.x, 10.0);
    expectNoOverlaps(world);
}

TEST(Collisions, StaticBodyIsImmovable) {
    for (const auto mode : {CollisionMode::ElasticBounce, CollisionMode::Merge}) {
        PhysicsWorld world;
        Body anchor = sphere(LUNAR_MASS, {0.0, 0.0, 0.0}, {0.0, 0.0, 0.0});
        anchor.isStatic = true;
        const uint64_t id = world.AddBody(anchor);
        world.AddBody(sphere(EARTH_MASS, {5.0e6, 0.0, 0.0}, {-1000.0, 0.0, 0.0}));  // heavier, but not pinned
        ResolveCollisions(world, withMode(mode));
        ASSERT_NE(world.FindBody(id), nullptr);
        EXPECT_EQ(world.FindBody(id)->position, glm::dvec3(0.0));
        EXPECT_EQ(world.FindBody(id)->velocity, glm::dvec3(0.0));
        if (mode == CollisionMode::ElasticBounce) {
            EXPECT_NEAR(world.bodies[1].velocity.x, 1000.0, 1e-9);
        } else {
            EXPECT_EQ(world.bodies.size(), 1u);
        }
    }
}

TEST(Collisions, MergeConservesMassMomentumCenterAndVolume) {
    PhysicsWorld world = approachingPair();
    world.bodies[0].density = 3344.0;
    world.bodies[0].radius = ComputeRadiusFromMassDensity(LUNAR_MASS, 3344.0);
    const uint64_t earthId = world.bodies[1].id;
    const glm::dvec3 momentum = world.ComputeTotalMomentum();
    const glm::dvec3 center = world.ComputeCenterOfMass();
    const double mass = totalMass(world);
    const double volume = std::pow(world.bodies[0].radius, 3) + std::pow(world.bodies[1].radius, 3);

    ASSERT_EQ(ResolveCollisions(world, withMode(CollisionMode::Merge)).size(), 1u);
    ASSERT_EQ(world.bodies.size(), 1u);
    EXPECT_EQ(world.bodies[0].id, earthId);
    EXPECT_DOUBLE_EQ(totalMass(world), mass);
    expectSameMomentum(world.ComputeTotalMomentum(), momentum);
    EXPECT_LT(glm::length(world.bodies[0].position - center), 1e-3);
    EXPECT_NEAR(std::pow(world.bodies[0].radius, 3) / volume, 1.0, 1e-12);
}

TEST(Collisions, ManyBodiesMergeInOnePass) {
    PhysicsWorld world;
    for (int i = 0; i < 20; ++i) {  // rising mass, so the lower index is the one removed
        world.AddBody(sphere(EARTH_MASS * (1 + i), {1.0e4 * i, 0.0, 0.0}, {10.0 * i, 5.0, 0.0}));
    }
    const uint64_t far = world.AddBody(sphere(EARTH_MASS, {AU, 0.0, 0.0}, {0.0, 0.0, 0.0}));
    const glm::dvec3 momentum = world.ComputeTotalMomentum();
    const double mass = totalMass(world);
    EXPECT_EQ(ResolveCollisions(world, withMode(CollisionMode::Merge)).size(), 19u);
    EXPECT_EQ(world.bodies.size(), 2u);
    EXPECT_NE(world.FindBody(far), nullptr);
    EXPECT_NEAR(totalMass(world) / mass, 1.0, 1e-14);
    expectSameMomentum(world.ComputeTotalMomentum(), momentum);
}

TEST(Collisions, FragmentConservesMassAndMomentumWithoutAddingEnergy) {
    for (const int count : {2, 3, 6, 25}) {
        PhysicsWorld world = approachingPair();
        const glm::dvec3 momentum = world.ComputeTotalMomentum();
        const glm::dvec3 center = world.ComputeCenterOfMass();
        const double mass = totalMass(world);
        const double energy = world.ComputeTotalKineticEnergy();
        CollisionConfig config = withMode(CollisionMode::Fragment);
        config.fragmentCount = count;

        ResolveCollisions(world, config);
        EXPECT_EQ(world.bodies.size(), static_cast<std::size_t>(count + 1));
        EXPECT_NEAR(totalMass(world) / mass, 1.0, 1e-14);
        expectSameMomentum(world.ComputeTotalMomentum(), momentum);
        EXPECT_LT(glm::length(world.ComputeCenterOfMass() - center), 1e-2);
        EXPECT_LT(world.ComputeTotalKineticEnergy(), energy);
        expectNoOverlaps(world);
    }
}

TEST(Collisions, FragmentFallsBackToMerge) {
    PhysicsWorld slow = approachingPair(1000.0);
    ResolveCollisions(slow, withMode(CollisionMode::Fragment));
    EXPECT_EQ(slow.bodies.size(), 1u);

    PhysicsWorld light = approachingPair();
    CollisionConfig config = withMode(CollisionMode::Fragment);
    config.minFragmentMass = EARTH_MASS;
    ResolveCollisions(light, config);
    EXPECT_EQ(light.bodies.size(), 1u);
}

TEST(Collisions, DegenerateBodiesStayFinite) {
    for (const auto mode : {CollisionMode::ElasticBounce, CollisionMode::Merge, CollisionMode::Fragment}) {
        PhysicsWorld world;
        Body massless;
        massless.mass = 0.0;
        world.AddBody(massless);
        world.AddBody(massless);  // same position, no mass
        ResolveCollisions(world, withMode(mode));
        for (const Body& b : world.bodies) {
            EXPECT_TRUE(std::isfinite(b.position.x) && std::isfinite(b.velocity.x));
            EXPECT_TRUE(std::isfinite(b.density) && b.radius > 0.0);
        }
    }
}

TEST(Collisions, NoneLeavesWorldAlone) {
    PhysicsWorld world = approachingPair();
    EXPECT_TRUE(ResolveCollisions(world, withMode(CollisionMode::None)).empty());
    EXPECT_EQ(world.bodies[0].position, glm::dvec3(AU, AU, 0.0));
    EXPECT_EQ(world.bodies.size(), 2u);
}

TEST(Collisions, FallingBodiesMergeDuringSimulation) {
    PhysicsWorld world;
    world.AddBody(sphere(EARTH_MASS, {0.0, 0.0, 0.0}, {0.0, 0.0, 0.0}));
    world.AddBody(sphere(LUNAR_MASS, {2.0e7, 0.0, 0.0}, {0.0, 0.0, 0.0}));
    for (int i = 0; i < 2000 && world.bodies.size() > 1; ++i) {
        Integrator::Step(world, 10.0);
        ResolveCollisions(world, {});
    }
    ASSERT_EQ(world.bodies.size(), 1u);
    EXPECT_LT(glm::length(world.ComputeTotalMomentum()) / (EARTH_MASS * 1000.0), 1e-9);
}

TEST(Collisions, BodiesOnOneLineOfSightDoNotTouchAndVerticalImpactsConserve) {
    PhysicsWorld world;
    world.AddBody(sphere(EARTH_MASS, {0.0, 0.0, 0.0}, {0.0, 0.0, 9000.0}));
    world.AddBody(sphere(EARTH_MASS, {0.0, 0.0, 1.0e8}, {0.0, 0.0, -9000.0}));  // far above, not inside
    EXPECT_TRUE(CollisionSystem::ResolveCollisions(world, {CollisionMode::Merge}).empty());
    world.bodies[1].position.z = 1.0e7;
    CollisionConfig config;
    config.mode = CollisionMode::Fragment;
    config.fragmentSpeedThreshold = 1000.0;
    const glm::dvec3 momentum = world.ComputeTotalMomentum(), centre = world.ComputeCenterOfMass();
    const double energy = world.ComputeTotalKineticEnergy();
    EXPECT_EQ(CollisionSystem::ResolveCollisions(world, config).size(), 1u);
    EXPECT_GT(world.bodies.size(), 2u);
    EXPECT_LT(glm::length(world.ComputeTotalMomentum() - momentum), 1e-9 * EARTH_MASS * 9000.0);
    EXPECT_LT(glm::length(world.ComputeCenterOfMass() - centre), 1.0);
    EXPECT_LE(world.ComputeTotalKineticEnergy(), energy * (1.0 + 1e-12));
}
