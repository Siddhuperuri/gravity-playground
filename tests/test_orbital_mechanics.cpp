#include <gtest/gtest.h>

#include <cmath>
#include <glm/geometric.hpp>

#include "astronomy/ObjectCatalog.hpp"
#include "astronomy/OrbitalMechanics.hpp"
#include "physics/Constants.hpp"

using namespace gravity;

namespace {

Body make(double mass, glm::dvec3 position = {0.0, 0.0, 0.0}, glm::dvec3 velocity = {0.0, 0.0, 0.0}) {
    Body b;
    b.mass = mass;
    b.position = position;
    b.velocity = velocity;
    return b;
}

const double kSunMu = G * SOLAR_MASS;

}

TEST(OrbitalElements, SunEarth) {
    Body sun = make(SOLAR_MASS, {3.0e11, -2.0e11, 0.0}, {500.0, -700.0, 0.0});  // the frame must not matter
    sun.id = 7;
    const Body earth = make(EARTH_MASS, sun.position + glm::dvec3(0.0, AU, 0.0), sun.velocity + glm::dvec3(-29784.7, 0.0, 0.0));
    const OrbitalElements e = ComputeOrbitalElements(earth, sun);
    EXPECT_EQ(e.primaryBodyId, 7u);
    EXPECT_TRUE(e.isBound);
    EXPECT_NEAR(e.distanceM / AU, 1.0, 1e-12);
    EXPECT_NEAR(e.speedMs, 29784.7, 1e-6);
    EXPECT_NEAR(e.semiMajorAxisM / AU, 1.0, 1e-4);
    EXPECT_NEAR(e.eccentricity, 0.0, 1e-4);
    EXPECT_NEAR(e.circularVelocityMs, 29785.0, 2.0);
    EXPECT_NEAR(e.escapeVelocityMs, 42122.0, 2.0);
    EXPECT_NEAR(e.orbitalPeriodS / 86400.0, 365.25, 0.05);
}

TEST(OrbitalElements, EllipseAtBothEnds) {
    const double periapsis = 0.5 * AU, ecc = 0.6, axis = periapsis / (1.0 - ecc);
    const Body sun = make(SOLAR_MASS);
    Body probe = make(1.0, {periapsis, 0.0, 0.0}, {0.0, -std::sqrt(kSunMu / periapsis * (1.0 + ecc)), 0.0});  // clockwise
    for (int end = 0; end < 2; ++end) {
        const OrbitalElements e = ComputeOrbitalElements(probe, sun);
        EXPECT_TRUE(e.isBound);
        EXPECT_NEAR(e.eccentricity, ecc, 1e-9);
        EXPECT_NEAR(e.semiMajorAxisM / axis, 1.0, 1e-9);
        EXPECT_NEAR(e.periapsisM / periapsis, 1.0, 1e-9);
        EXPECT_NEAR(e.apoapsisM / (axis * (1.0 + ecc)), 1.0, 1e-9);
        probe = make(1.0, {-axis * (1.0 + ecc), 0.0, 0.0}, {0.0, std::sqrt(kSunMu / axis * (1.0 - ecc) / (1.0 + ecc)), 0.0});
    }
}

TEST(OrbitalElements, UnboundOrbitsStayDefined) {
    const Body sun = make(SOLAR_MASS);
    const double escape = std::sqrt(2.0 * kSunMu / AU);
    const OrbitalElements parabola = ComputeOrbitalElements(make(1.0, {AU, 0.0, 0.0}, {0.0, escape, 0.0}), sun);
    EXPECT_FALSE(parabola.isBound);
    EXPECT_NEAR(parabola.eccentricity, 1.0, 1e-9);
    EXPECT_TRUE(std::isinf(parabola.semiMajorAxisM) && std::isinf(parabola.apoapsisM) && std::isinf(parabola.orbitalPeriodS));
    EXPECT_NEAR(parabola.periapsisM / AU, 1.0, 1e-9);

    const OrbitalElements hyperbola = ComputeOrbitalElements(make(1.0, {AU, 0.0, 0.0}, {0.0, 1.5 * escape, 0.0}), sun);
    EXPECT_FALSE(hyperbola.isBound);
    EXPECT_GT(hyperbola.eccentricity, 1.0);
    EXPECT_LT(hyperbola.semiMajorAxisM, 0.0);
    EXPECT_TRUE(std::isinf(hyperbola.orbitalPeriodS));
    EXPECT_NEAR(hyperbola.periapsisM / AU, 1.0, 1e-9);
}

TEST(OrbitalElements, DegenerateInputGivesFiniteValues) {
    const Body sun = make(SOLAR_MASS), weightless = make(0.0);
    for (const OrbitalElements& e : {ComputeOrbitalElements(make(1.0, {0.0, 0.0, 0.0}, {5.0, 0.0, 0.0}), sun),  // same place
                                     ComputeOrbitalElements(make(0.0, {AU, 0.0, 0.0}, {5.0, 0.0, 0.0}), weightless),
                                     ComputeOrbitalElements(make(1.0, {AU, 0.0, 0.0}, {0.0, 0.0, 0.0}), sun)}) {  // free fall
        for (const double value : {e.distanceM, e.speedMs, e.specificEnergy, e.eccentricity, e.semiMajorAxisM,
                                   e.periapsisM, e.apoapsisM, e.orbitalPeriodS, e.circularVelocityMs, e.escapeVelocityMs}) {
            EXPECT_TRUE(std::isfinite(value));
        }
    }
}

TEST(OrbitalMechanics, AttractorIsHeavierAndNearby) {
    PhysicsWorld world;
    const uint64_t sun = world.AddBody(make(SOLAR_MASS));
    const uint64_t earth = world.AddBody(make(EARTH_MASS, {AU, 0.0, 0.0}));
    const uint64_t moon = world.AddBody(make(LUNAR_MASS, {AU + 3.844e8, 0.0, 0.0}));
    EXPECT_EQ(FindDominantAttractor(*world.FindBody(moon), world)->id, earth);
    EXPECT_EQ(FindDominantAttractor(*world.FindBody(earth), world)->id, sun);
    EXPECT_EQ(FindDominantAttractor(*world.FindBody(sun), world), nullptr);
}

TEST(OrbitalMechanics, ZeroMomentumStopsTheDriftButKeepsRelativeMotion) {
    PhysicsWorld world;
    ZeroSystemMomentum(world);  // empty
    world.AddBody(make(SOLAR_MASS, {0.0, 0.0, 0.0}, {120.0, 40.0, 0.0}));
    world.AddBody(make(EARTH_MASS, {AU, 0.0, 0.0}, {120.0, 29824.0, 0.0}));
    Body cloud = make(1.0e34, {5.0 * AU, 0.0, 0.0}, {9.0e4, 0.0, 0.0});
    cloud.affectsGravity = false;
    world.AddBody(cloud);
    const glm::dvec3 relative = world.bodies[1].velocity - world.bodies[0].velocity;
    ZeroSystemMomentum(world);
    const glm::dvec3 momentum = world.bodies[0].mass * world.bodies[0].velocity + world.bodies[1].mass * world.bodies[1].velocity;
    EXPECT_LT(glm::length(momentum) / (EARTH_MASS * 29784.0), 1e-9);
    EXPECT_LT(glm::length(world.bodies[1].velocity - world.bodies[0].velocity - relative), 1e-9);

    world.bodies[0].isStatic = true;
    const glm::dvec3 before = world.bodies[1].velocity += glm::dvec3(10.0, 0.0, 0.0);
    ZeroSystemMomentum(world);
    EXPECT_EQ(world.bodies[1].velocity, before);
}

TEST(OrbitalMechanics, InclinedOrbitsRiseAtTheirNodeAndReadBack) {
    const double mu = kSunMu, node = 0.7, periapsis = 2.0;
    for (const double inclination : {0.0, 0.3, 1.2, 2.5}) {
        const OrbitState s = StateOnOrbit(mu, AU, 0.2, periapsis, 0.0, inclination, node);
        const OrbitalElements e = ComputeOrbitalElements(make(1.0, s.position, s.velocity), make(SOLAR_MASS));
        EXPECT_NEAR(e.inclinationDeg, inclination * 180.0 / PI, 1e-6);
        EXPECT_NEAR(e.semiMajorAxisM / AU, 1.0, 1e-9);
        EXPECT_NEAR(e.eccentricity, 0.2, 1e-9);
        // The orbit's normal is square to the line of nodes, and the planet rises there.
        const glm::dvec3 line(std::cos(node), std::sin(node), 0.0), normal = glm::cross(s.position, s.velocity);
        EXPECT_LT(std::abs(glm::dot(normal, line)) / glm::length(normal), 1e-12);
        const OrbitState atNode = StateOnOrbit(mu, AU, 0.0, node, 0.0, inclination, node);
        EXPECT_LT(glm::length(atNode.position / AU - line), 1e-12);
        EXPECT_GE(atNode.velocity.z, 0.0);
    }
}
