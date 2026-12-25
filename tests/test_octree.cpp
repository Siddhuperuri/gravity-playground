#include <gtest/gtest.h>

#include <cmath>
#include <glm/geometric.hpp>
#include <random>
#include <vector>

#include "astronomy/Random.hpp"
#include "physics/CollisionSystem.hpp"
#include "physics/Constants.hpp"
#include "physics/Integrator.hpp"
#include "physics/Octree.hpp"

using namespace gravity;

namespace {

PhysicsWorld cluster(int count) {
    PhysicsWorld world;
    world.softeningLength = 1.0e10;
    Random random(3);
    for (int i = 0; i < count; ++i) {
        Body b;
        b.position = AU * random.Gaussian3();
        b.velocity = 1.0e3 * random.Gaussian3();
        b.mass = SOLAR_MASS * random.Uniform(0.1, 2.0);
        world.AddBody(b);
    }
    return world;
}

}

TEST(Octree, MatchesDirectSumWithinOnePointFivePercent) {
    PhysicsWorld direct = cluster(1000), tree = direct;
    direct.ComputeAccelerations();
    tree.solver = SolverType::BarnesHut;
    tree.barnesHutTheta = 0.5;
    tree.ComputeAccelerations();
    double sum = 0.0;
    for (std::size_t i = 0; i < direct.bodies.size(); ++i) {
        sum += glm::length(tree.bodies[i].acceleration - direct.bodies[i].acceleration) / glm::length(direct.bodies[i].acceleration);
    }
    EXPECT_LT(sum / 1000.0, 0.015);
    EXPECT_GT(sum, 0.0);  // it did approximate

    tree.barnesHutTheta = 0.0;  // opens every cell
    tree.ComputeAccelerations();
    for (std::size_t i = 0; i < direct.bodies.size(); ++i) {
        EXPECT_LT(glm::length(tree.bodies[i].acceleration - direct.bodies[i].acceleration), 1e-9 * glm::length(direct.bodies[i].acceleration));
    }
}

TEST(Octree, CoincidentBodies) {
    for (const double softening : {1.0e5, 0.0}) {
        PhysicsWorld world;
        world.solver = SolverType::BarnesHut;
        world.softeningLength = softening;
        for (int i = 0; i < 100; ++i) world.AddBody(Body{});
        world.ComputeAccelerations();
        for (const Body& b : world.bodies) EXPECT_EQ(glm::length(b.acceleration), 0.0);

        Body far;
        far.position = {AU, 0.0, 0.0};
        world.AddBody(far);
        world.ComputeAccelerations();
        for (const Body& b : world.bodies) EXPECT_TRUE(std::isfinite(b.acceleration.x) && std::isfinite(b.acceleration.y));
        EXPECT_NEAR(world.bodies.back().acceleration.x / (-G * 100.0 * 1.0e24 / (AU * AU)), 1.0, 1e-9);
    }
}

TEST(Octree, EmptyAndTestParticlesOnly) {
    PhysicsWorld world;
    world.solver = SolverType::BarnesHut;
    world.ComputeAccelerations();
    Body tracer;
    tracer.affectsGravity = false;
    world.AddBody(tracer);
    world.ComputeAccelerations();
    EXPECT_EQ(glm::length(world.bodies[0].acceleration), 0.0);
}

TEST(PhysicsWorldHalo, MomentumIsConservedAndForceMatchesEnergy) {
    PhysicsWorld world = cluster(6);
    world.bodies[0].haloMass = 20.0 * SOLAR_MASS;
    world.bodies[0].haloRadius = 0.7 * AU;
    world.bodies[1].haloMass = 5.0 * SOLAR_MASS;
    world.bodies[1].haloRadius = 0.3 * AU;
    world.ComputeAccelerations();
    glm::dvec3 net(0.0);
    double scale = 0.0;
    for (const Body& b : world.bodies) {
        net += InertialMass(b) * b.acceleration;
        scale += InertialMass(b) * glm::length(b.acceleration);
    }
    EXPECT_LT(glm::length(net) / scale, 1e-12);

    for (const std::size_t i : {0u, 1u, 4u}) {
        const double force = InertialMass(world.bodies[i]) * world.bodies[i].acceleration.x, step = 1.0e4;
        PhysicsWorld ahead = world, behind = world;
        ahead.bodies[i].position.x += step;
        behind.bodies[i].position.x -= step;
        const double slope = (ahead.ComputeTotalPotentialEnergy() - behind.ComputeTotalPotentialEnergy()) / (2.0 * step);
        EXPECT_NEAR(-slope / force, 1.0, 1e-3);
    }
}

TEST(CollisionSearch, FindsTheSamePairsAsCheckingAll) {
    PhysicsWorld world;
    Random random(9);
    for (int i = 0; i < 300; ++i) {
        Body b;
        b.position = 30.0 * random.Gaussian3();
        b.radius = random.Uniform(0.5, 6.0);
        world.AddBody(b);
    }
    std::size_t expected = 0;
    for (std::size_t i = 0; i < 300; ++i) {
        for (std::size_t j = i + 1; j < 300; ++j) {
            expected += glm::length(world.bodies[i].position - world.bodies[j].position) < world.bodies[i].radius + world.bodies[j].radius;
        }
    }
    // Bouncing moves bodies as it goes, so make them immovable from each other's view by testing pairs one by one.
    std::size_t found = 0;
    for (std::size_t i = 0; i < 300; ++i) {
        PhysicsWorld copy = world;
        for (std::size_t j = 0; j < 300; ++j) copy.bodies[j].isStatic = j != i;
        for (const CollisionEvent& e : CollisionSystem::ResolveCollisions(copy, {CollisionMode::ElasticBounce})) {
            EXPECT_TRUE(e.bodyA == world.bodies[i].id || e.bodyB == world.bodies[i].id);
            ++found;
            break;  // later ones depend on where the first bounce sent it
        }
    }
    std::size_t touching = 0;
    for (std::size_t i = 0; i < 300; ++i) {
        for (std::size_t j = 0; j < 300; ++j) {
            if (i != j && glm::length(world.bodies[i].position - world.bodies[j].position) < world.bodies[i].radius + world.bodies[j].radius) {
                ++touching;
                break;
            }
        }
    }
    EXPECT_GT(expected, 50u);
    EXPECT_EQ(found, touching);
}

TEST(CollisionSearch, TestParticlesPassThroughEachOtherButNotThroughBodies) {
    PhysicsWorld world;
    Body tracer;
    tracer.affectsGravity = false;
    tracer.radius = 10.0;
    world.AddBody(tracer);
    world.AddBody(tracer);
    EXPECT_TRUE(CollisionSystem::ResolveCollisions(world, {}).empty());
    Body planet;
    planet.radius = 100.0;
    planet.mass = 1.0e26;
    world.AddBody(planet);
    EXPECT_EQ(CollisionSystem::ResolveCollisions(world, {}).size(), 2u);
    EXPECT_EQ(world.bodies.size(), 1u);
}

TEST(Octree, GroupsDistantBodiesOfAFlatDiscToo) {
    std::mt19937 random(5);
    std::uniform_real_distribution<double> wide(-1.0, 1.0), thin(-0.02, 0.02);
    std::vector<Body> bodies(4000);
    for (Body& b : bodies) {
        b.mass = 1.0;
        b.position = {wide(random), wide(random), thin(random)};
    }
    const Octree tree(bodies);
    std::vector<PointMass> sources;
    std::size_t work = 0;
    for (int block = 0; block < tree.blockCount(); ++block) {
        tree.Accelerations(block, 0.55, 1.0, 0.01, sources);
        work += sources.size();
    }
    EXPECT_LT(work / static_cast<std::size_t>(tree.blockCount()), bodies.size() / 4);
}

TEST(Octree, SeparatesBodiesThatDifferOnlyInHeight) {
    PhysicsWorld direct;
    direct.softeningLength = 0.0;
    for (int i = 0; i < 200; ++i) {
        Body b;
        b.position = {0.0, 0.0, 1.0e9 * i};
        direct.AddBody(b);
    }
    PhysicsWorld tree = direct;
    tree.solver = SolverType::BarnesHut;
    tree.barnesHutTheta = 0.3;
    direct.ComputeAccelerations();
    tree.ComputeAccelerations();
    for (const std::size_t i : {0u, 20u, 199u}) {
        EXPECT_NEAR(tree.bodies[i].acceleration.z / direct.bodies[i].acceleration.z, 1.0, 0.01) << i;
    }
}

// A body inside a cell must open it at any setting, or it would be pulled by itself.
TEST(Octree, TheWidestAngleStillOpensTheCellsAroundABody) {
    PhysicsWorld direct = cluster(500), tree = direct;
    tree.solver = SolverType::BarnesHut;
    tree.barnesHutTheta = 100.0;
    direct.ComputeAccelerations();
    tree.ComputeAccelerations();
    double sum = 0.0;
    for (std::size_t i = 0; i < 500; ++i) sum += glm::length(tree.bodies[i].acceleration - direct.bodies[i].acceleration) / glm::length(direct.bodies[i].acceleration);
    EXPECT_LT(sum / 500.0, 0.1);
}
