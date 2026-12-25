#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <glm/geometric.hpp>

#include "physics/Integrator.hpp"

using namespace gravity;

namespace {

PhysicsWorld sunAndEarth() {
    PhysicsWorld world;
    world.softeningLength = 0.0;
    Body sun;
    sun.mass = SOLAR_MASS;
    world.AddBody(sun);
    Body earth;
    earth.mass = EARTH_MASS;
    earth.position = {AU, 0.0, 0.0};
    earth.velocity = {0.0, std::sqrt(G * SOLAR_MASS / AU), 0.0};
    world.AddBody(earth);
    return world;
}

// Turned about an axis outside the plane, so that all three components take part.
void incline(PhysicsWorld& world) {
    const glm::dvec3 x(0.8, 0.0, 0.6), y(-0.36, 0.8, 0.48);
    for (Body& b : world.bodies) {
        b.position = b.position.x * x + b.position.y * y;
        b.velocity = b.velocity.x * x + b.velocity.y * y;
    }
}

void expectConserved(double dt, long long steps, IntegratorType type = IntegratorType::VelocityVerlet) {
    PhysicsWorld world = sunAndEarth();
    incline(world);
    const double energy = world.ComputeTotalEnergy();
    const glm::dvec3 angular = world.ComputeTotalAngularMomentum();
    double worstEnergy = 0.0;
    for (long long i = 0; i < steps; ++i) {
        Integrator::Step(world, dt, type);
        if (i % 97 == 0) {  // sample at varied phases, not only at the end
            worstEnergy = std::max(worstEnergy, std::abs((world.ComputeTotalEnergy() - energy) / energy));
        }
    }
    EXPECT_LT(worstEnergy, 1e-5);
    EXPECT_LT(std::abs((world.ComputeTotalEnergy() - energy) / energy), 1e-5);
    EXPECT_LT(glm::length(world.ComputeTotalAngularMomentum() - angular) / glm::length(angular), 1e-10);
    EXPECT_NEAR(glm::length(world.bodies[1].position - world.bodies[0].position) / AU, 1.0, 1e-3);
}

// Position error, relative to 1 AU, after a quarter of a circular orbit around a pinned Sun.
double quarterOrbitError(IntegratorType type, int steps) {
    PhysicsWorld world = sunAndEarth();
    world.bodies[0].isStatic = true;
    const double quarter = 0.5 * PI * std::sqrt(AU * AU * AU / (G * SOLAR_MASS));
    for (int i = 0; i < steps; ++i) Integrator::Step(world, quarter / steps, type);
    EXPECT_EQ(world.bodies[0].position, glm::dvec3(0.0));
    return glm::length(world.bodies[1].position - glm::dvec3(0.0, AU, 0.0)) / AU;
}

double errorRatioWhenHalvingDt(IntegratorType type) {
    return quarterOrbitError(type, 50) / quarterOrbitError(type, 100);
}

}

TEST(Kepler, VerletConservesOver100Years) {
    expectConserved(3600.0, 876600);  // 100 Julian years
}

TEST(Kepler, LeapfrogConservesOver100Years) {
    expectConserved(3600.0, 876600, IntegratorType::Leapfrog);
}

TEST(Kepler, VerletConservesOver2000Orbits) {
    expectConserved(86400.0, 730500);
}

TEST(Kepler, IntegratorsConvergeAtTheirExpectedOrder) {
    EXPECT_NEAR(errorRatioWhenHalvingDt(IntegratorType::SymplecticEuler), 2.0, 0.2);
    EXPECT_NEAR(errorRatioWhenHalvingDt(IntegratorType::VelocityVerlet), 4.0, 0.4);
    EXPECT_NEAR(errorRatioWhenHalvingDt(IntegratorType::Leapfrog), 4.0, 0.4);
    EXPECT_NEAR(errorRatioWhenHalvingDt(IntegratorType::RK4), 16.0, 2.0);
}

TEST(Integrator, VerletRefreshesAccelerationsAfterBodyIsAdded) {
    PhysicsWorld world = sunAndEarth();
    Integrator::Step(world, 3600.0, IntegratorType::VelocityVerlet);
    Body probe;
    probe.position = {0.0, AU, 0.0};
    probe.affectsGravity = false;
    const uint64_t id = world.AddBody(probe);
    Integrator::Step(world, 3600.0, IntegratorType::VelocityVerlet);
    const double expected = -G * SOLAR_MASS / (AU * AU) * 3600.0;  // a missed half-kick would halve this
    EXPECT_NEAR(world.FindBody(id)->velocity.y / expected, 1.0, 1e-3);
}
