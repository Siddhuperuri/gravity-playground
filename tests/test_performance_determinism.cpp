// The number of threads must never change a result. Exact equality is stricter than the 1e-12 that is required.
#include <gtest/gtest.h>

#include <atomic>
#include <cmath>
#include <glm/geometric.hpp>
#include <thread>
#include <vector>

#include "astronomy/Random.hpp"
#include "physics/Constants.hpp"
#include "physics/Integrator.hpp"
#include "physics/ParallelFor.hpp"
#include "physics/PhysicsWorld.hpp"

using namespace gravity;

namespace {

PhysicsWorld cluster(SolverType solver, double softening = 1.0e10) {
    PhysicsWorld world;
    world.solver = solver;
    world.softeningLength = softening;
    Random random(7);
    for (int i = 0; i < 1000; ++i) {
        Body b;
        b.position = AU * random.Gaussian3();
        b.velocity = 1.0e3 * random.Gaussian3();
        b.mass = SOLAR_MASS * random.Uniform(0.1, 2.0);
        b.affectsGravity = i % 5 != 0;
        if (i == 1) b.haloMass = 100.0 * SOLAR_MASS, b.haloRadius = AU;
        world.AddBody(b);
    }
    return world;
}

class Threads : public testing::TestWithParam<SolverType> {};

}

TEST_P(Threads, ForcesMatchOneThread) {
    PhysicsWorld one = cluster(GetParam());
    one.maxThreads = 1;
    one.ComputeAccelerations();
    for (const int threads : {2, 3, 8, 0}) {
        PhysicsWorld many = cluster(GetParam());
        many.maxThreads = threads;
        for (int repeat = 0; repeat < 20; ++repeat) {  // timing differs every time; the result must not
            many.ComputeAccelerations();
            for (std::size_t i = 0; i < one.bodies.size(); ++i) {
                const glm::dvec3 expected = one.bodies[i].acceleration;
                ASSERT_LT(glm::length(many.bodies[i].acceleration - expected), 1e-12 * glm::length(expected));
                ASSERT_EQ(many.bodies[i].acceleration, expected) << threads << " threads, body " << i;
            }
        }
    }
}

TEST_P(Threads, WholeRunsMatchOneThread) {
    PhysicsWorld one = cluster(GetParam()), many = one;
    one.maxThreads = 1;
    for (int step = 0; step < 100; ++step) {
        Integrator::Step(one, 3600.0);
        Integrator::Step(many, 3600.0);
    }
    for (std::size_t i = 0; i < one.bodies.size(); ++i) ASSERT_EQ(many.bodies[i].position, one.bodies[i].position) << i;
}

INSTANTIATE_TEST_SUITE_P(Solvers, Threads, testing::Values(SolverType::Direct, SolverType::BarnesHut),
                         [](const auto& info) { return info.param == SolverType::Direct ? "Direct" : "BarnesHut"; });

// The block loop adds the same terms in the same order as this plain sum.
TEST(ForceBlocks, DirectSumMatchesAPlainLoop) {
    for (const double softening : {1.0e10, 0.0}) {
        PhysicsWorld world = cluster(SolverType::Direct, softening);
        world.bodies[1].haloMass = 0.0;
        world.bodies[3].position = world.bodies[2].position;  // no pull between these when softening is off
        world.ComputeAccelerations();
        for (std::size_t i = 0; i < world.bodies.size(); ++i) {
            glm::dvec3 sum(0.0);
            for (std::size_t j = 0; j < world.bodies.size(); ++j) {
                if (j == i || !world.bodies[j].affectsGravity) continue;
                const glm::dvec3 delta = world.bodies[j].position - world.bodies[i].position;
                const double distSq = glm::dot(delta, delta) + softening * softening;
                if (distSq > 0.0) sum += G * world.bodies[j].mass / (distSq * std::sqrt(distSq)) * delta;
            }
            ASSERT_LT(glm::length(world.bodies[i].acceleration - sum), 1e-12 * glm::length(sum)) << i;
        }
    }
}

TEST(StableStep, BigDirectWorldsUseTheQuickRule) {
    PhysicsWorld world = cluster(SolverType::Direct);
    EXPECT_FALSE(Integrator::IsCrowded(world));  // 800 of the 1000 bodies pull
    for (Body& b : world.bodies) b.affectsGravity = true;
    world.AddBody(Body{});
    ASSERT_TRUE(Integrator::IsCrowded(world));
    world.ComputeAccelerations();
    const double direct = Integrator::StableStep(world, 1.0e9);
    world.solver = SolverType::BarnesHut;
    EXPECT_EQ(Integrator::StableStep(world, 1.0e9), direct);
    EXPECT_LT(direct, 1.0e9);
}

TEST(ParallelFor, CoversEveryIndexOnceEvenWithSeveralCallers) {
    std::vector<std::thread> callers;
    std::atomic<int> wrong{0};
    for (int caller = 0; caller < 4; ++caller) {
        callers.emplace_back([&wrong] {
            for (int repeat = 0; repeat < 2000; ++repeat) {
                std::vector<std::atomic<int>> visits(static_cast<std::size_t>(repeat % 70));
                ParallelFor(static_cast<int>(visits.size()), 3, repeat % 5, [&](int first, int last) {
                    for (int i = first; i < last; ++i) ++visits[static_cast<std::size_t>(i)];
                });
                for (const auto& v : visits) wrong += v != 1;
            }
        });
    }
    for (std::thread& t : callers) t.join();
    EXPECT_EQ(wrong, 0);
}
