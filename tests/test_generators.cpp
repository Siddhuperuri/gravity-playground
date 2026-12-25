#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <functional>
#include <glm/geometric.hpp>
#include <glm/vec2.hpp>

#include "astronomy/Calendar.hpp"
#include "astronomy/WhatIf.hpp"
#include "astronomy/OrbitalMechanics.hpp"
#include "astronomy/SceneCatalog.hpp"
#include "astronomy/Simulation.hpp"
#include "astronomy/StructureGenerator.hpp"
#include "astronomy/SystemGenerator.hpp"
#include "physics/CollisionSystem.hpp"
#include "physics/Constants.hpp"
#include "physics/Integrator.hpp"

using namespace gravity;

namespace {

struct Generated {
    PhysicsWorld world;
    VisualsMap visuals;
};

Generated make(SystemPresetType type, SystemGenParams params = {}) {
    Generated g;
    GenerateSystem(type, params, g.world, g.visuals);
    return g;
}

double momentumResidual(const PhysicsWorld& world) {
    double scale = 0.0;
    for (const Body& b : world.bodies) scale += InertialMass(b) * glm::length(b.velocity);
    return scale > 0.0 ? glm::length(world.ComputeTotalMomentum()) / scale : 0.0;
}

void expectSane(const Generated& g) {
    ASSERT_GT(g.world.bodies.size(), 0u);
    EXPECT_EQ(g.visuals.size(), g.world.bodies.size());
    for (const Body& b : g.world.bodies) {
        for (const double value : {b.position.x, b.position.y, b.velocity.x, b.velocity.y}) ASSERT_TRUE(std::isfinite(value));
        for (const double value : {b.mass, b.radius, b.density}) ASSERT_TRUE(std::isfinite(value) && value > 0.0);
        ASSERT_EQ(g.visuals.at(b.id).bodyId, b.id);
    }
}

// Every body stays bound: never further out than `spread` times its own starting distance. Nothing may collide.
void expectStable(Generated& g, double duration, double dt, double spread) {
    std::vector<double> start;
    for (const Body& b : g.world.bodies) start.push_back(glm::length(b.position));
    const std::size_t count = g.world.bodies.size();
    for (double t = 0.0; t < duration; t += dt) {
        Integrator::Step(g.world, dt);
        ASSERT_TRUE(CollisionSystem::ResolveCollisions(g.world, {}).empty()) << "at " << t / 3.156e7 << " years";
    }
    ASSERT_EQ(g.world.bodies.size(), count);
    for (std::size_t i = 0; i < count; ++i) {
        if (start[i] < 0.1 * AU) continue;  // the star only wobbles
        EXPECT_LT(glm::length(g.world.bodies[i].position), spread * start[i]) << g.visuals.at(g.world.bodies[i].id).name;
    }
}

}

TEST(SystemGenerator, EveryTypeIsFiniteAndHasNoNetMomentum) {
    for (int type = 0; type <= static_cast<int>(SystemPresetType::Custom); ++type) {
        for (const uint32_t seed : {42u, 7u}) {
            SCOPED_TRACE(type);
            SystemGenParams params;
            params.seed = seed;
            params.origin = {2.0 * AU, -AU, 0.0};
            const Generated g = make(static_cast<SystemPresetType>(type), params);
            expectSane(g);
            EXPECT_LT(momentumResidual(g.world), 1e-12);
        }
    }
}

TEST(CustomSystem, HasWhatWasOrderedAndNoNetMomentum) {
    for (int stars = 1; stars <= 3; ++stars) {
        for (const int planets : {0, 1, 20}) {
            SCOPED_TRACE(testing::Message() << stars << " stars, " << planets << " planets");
            SystemGenParams params;
            params.custom.stars = stars;
            params.custom.planets = planets;
            params.custom.moonsPerPlanet = 2;
            params.custom.maxEccentricity = 0.8;
            params.custom.speedVariation = 0.3;
            params.custom.maxInclinationDeg = 30.0;
            const Generated g = make(SystemPresetType::Custom, params);
            expectSane(g);
            EXPECT_EQ(g.world.bodies.size(), static_cast<std::size_t>(stars + 3 * planets));
            EXPECT_LT(momentumResidual(g.world), 1e-12);
            if (stars == 1) {
                double steepest = 0.0;
                for (std::size_t i = 1; i < g.world.bodies.size(); i += 3) {
                    steepest = std::max(steepest, ComputeOrbitalElements(g.world.bodies[i], g.world.bodies[0]).inclinationDeg);
                }
                EXPECT_LE(steepest, 30.001);
                if (planets == 20) EXPECT_GT(steepest, 10.0);
            }
        }
    }
}

TEST(CustomSystem, OrbitsAreInsideTheOrderedRanges) {
    SystemGenParams params;
    params.custom.planets = 8;
    params.custom.minEccentricity = 0.1;
    params.custom.maxEccentricity = 0.3;
    const Generated g = make(SystemPresetType::Custom, params);
    const Body& star = g.world.bodies[0];
    for (std::size_t i = 1; i < g.world.bodies.size(); ++i) {
        const OrbitalElements e = ComputeOrbitalElements(g.world.bodies[i], star);
        EXPECT_GT(e.semiMajorAxisM / AU, 0.4 * 0.999);
        EXPECT_LT(e.semiMajorAxisM / AU, 12.0 * 1.001);
        EXPECT_GT(e.eccentricity, 0.0999);
        EXPECT_LT(e.eccentricity, 0.3001);
    }
}

TEST(CustomSystem, WithoutWarningsItIsStable) {
    for (int stars = 1; stars <= 3; ++stars) {
        SCOPED_TRACE(stars);
        SystemGenParams params;
        params.custom.stars = stars;
        params.custom.planets = 4;
        params.custom.moonsPerPlanet = stars == 1 ? 1 : 0;
        params.custom.minDistanceAu = 1.0;
        ASSERT_TRUE(CustomSystemWarnings(params.custom, params.seed).empty());
        Generated g = make(SystemPresetType::Custom, params);
        expectStable(g, 40.0 * 365.25 * 86400.0, 1800.0, 1.4);
    }
}

TEST(CustomSystem, WarnsAboutWhatWillNotLastAndSurvivesNonsense) {
    CustomSystemParams crowded;
    crowded.planets = 20;
    crowded.minMassEarths = crowded.maxMassEarths = 300.0;
    EXPECT_EQ(CustomSystemWarnings(crowded, 1).size(), 1u);
    CustomSystemParams fast;
    fast.speedScale = 1.5;
    EXPECT_EQ(CustomSystemWarnings(fast, 1).size(), 1u);
    SystemGenParams params;
    params.custom = {99, -3, 77, NAN, -1.0, 1.0e9, 0.0, 5.0, -2.0, INFINITY, 0.0, NAN};
    expectSane(make(SystemPresetType::Custom, params));
}

TEST(SystemGenerator, SolarSystemMatchesRealOrbitsAndBelt) {
    const Generated g = make(SystemPresetType::SolarSystem);
    int asteroids = 0;
    for (const Body& b : g.world.bodies) asteroids += g.visuals.at(b.id).type == CelestialType::Asteroid;
    EXPECT_GE(asteroids, 150);
    EXPECT_LE(asteroids, 300);
    const Body& sun = g.world.bodies[0];
    for (const Body& b : g.world.bodies) {
        const std::string& name = g.visuals.at(b.id).name;
        const double axis = name == "Mercury" ? 0.3871 : name == "Mars" ? 1.5237 : name == "Neptune" ? 30.07 : 0.0;
        if (axis > 0.0) EXPECT_NEAR(ComputeOrbitalElements(b, sun).semiMajorAxisM / AU / axis, 1.0, 1e-3) << name;
        const double tilt = name == "Mercury" ? 7.005 : name == "Earth" ? 0.0 : name == "Saturn" ? 2.486 : -1.0;
        if (tilt >= 0.0) EXPECT_NEAR(ComputeOrbitalElements(b, sun).inclinationDeg, tilt, 0.05) << name;
    }
}

TEST(SystemGenerator, SolarSystemIsStableForFiveNeptuneOrbits) {
    SystemGenParams params;
    params.includeAsteroidBelt = false;
    Generated g = make(SystemPresetType::SolarSystem, params);
    expectStable(g, 5.0 * 164.8 * 365.25 * 86400.0, 6.0 * 3600.0, 1.7);
}

TEST(SystemGenerator, BinaryStarIsStableForFivePlanetOrbits) {
    Generated g = make(SystemPresetType::BinaryStar);
    const double separation = glm::length(g.world.bodies[1].position - g.world.bodies[0].position);
    EXPECT_NEAR(separation / (0.5 * AU), 1.0, 1e-9);
    const double stars = g.world.bodies[0].mass + g.world.bodies[1].mass, axis = 2.5 * AU;
    expectStable(g, 5.0 * 2.0 * PI * std::sqrt(axis * axis * axis / (G * stars)), 1800.0, 1.2);
    EXPECT_NEAR(glm::length(g.world.bodies[1].position - g.world.bodies[0].position) / separation, 1.0, 0.02);
}

TEST(SystemGenerator, OtherSystemsStayTogether) {
    const double year = 365.25 * 86400.0;
    Generated triple = make(SystemPresetType::TripleStarHierarchical), planets = make(SystemPresetType::ExoplanetSystem),
              moons = make(SystemPresetType::GasGiantMoonSystem), legacy = make(SystemPresetType::LegacyThreeBody);
    // The inner pair circles its own centre, which itself circles far out, so its distance varies more.
    expectStable(triple, 35.0 * year, 1800.0, 1.6);
    EXPECT_NEAR(glm::length(triple.world.bodies[1].position - triple.world.bodies[0].position) / (0.4 * AU), 1.0, 0.05);
    expectStable(planets, 50.0 * year, 7200.0, 1.3);
    expectStable(moons, 0.5 * year, 600.0, 1.0);
    expectStable(legacy, 0.5 * year, 600.0, 1.0);
}

TEST(SystemGenerator, FigureEightRepeats) {
    Generated g = make(SystemPresetType::FigureEightThreeBody);
    const std::vector<Body> start = g.world.bodies;
    const double period = 6.32591398 * std::sqrt(AU * AU * AU / (G * start[0].mass));
    for (int i = 0; i < 20000; ++i) Integrator::Step(g.world, period / 20000.0);
    for (int i = 0; i < 3; ++i) EXPECT_LT(glm::length(g.world.bodies[i].position - start[i].position) / AU, 1e-3);
}

TEST(SystemGenerator, TrojansStayNearTheirLagrangePoints) {
    Generated g = make(SystemPresetType::LagrangeTrojans);
    const double period = 2.0 * PI * std::sqrt(std::pow(5.2 * AU, 3) / (G * g.world.bodies[0].mass));
    for (int i = 0; i < 20 * 400; ++i) Integrator::Step(g.world, period / 400.0);
    const glm::dvec3 sun = g.world.bodies[0].position, planet = g.world.bodies[1].position - sun;
    for (std::size_t i = 2; i < g.world.bodies.size(); ++i) {
        const glm::dvec3 r = g.world.bodies[i].position - sun;
        const double angle = std::atan2(planet.x * r.y - planet.y * r.x, glm::dot(planet, r)) * 180.0 / PI;
        const double expected = g.visuals.at(g.world.bodies[i].id).name == "Trojan (L4)" ? 60.0 : -60.0;
        EXPECT_NEAR(angle, expected, 45.0);
    }
}

// The scene as the program runs it. `watch` sees every step and returns true to stop.
Generated play(const char* name, double seconds, const std::function<bool(const PhysicsWorld&, double)>& watch) {
    const Scene& scene = *SceneCatalog::Find(name);
    Generated g = make(static_cast<SystemPresetType>(scene.type));
    PhenomenaManager phenomena;
    const PhysicsOptions options;
    for (double t = 0.0; t < seconds;) {
        const double dt = Simulation::NextStep(g.world, options, scene.timeScale);
        Simulation::Step(g.world, g.visuals, phenomena, options, dt, 1.0, 1.0);
        t += dt;
        if (watch(g.world, t)) break;
    }
    return g;
}
constexpr double kYear = 365.25 * 86400.0;

TEST(Experiments, ThreeBodiesMeetCloselyAndKeepTheirEnergy) {
    const double before = make(SystemPresetType::ThreeBody).world.ComputeTotalEnergy();
    double closest = AU;
    const Generated g = play("Three-body problem", 4000.0 * 86400.0, [&](const PhysicsWorld& w, double) {
        for (int i = 0; i < 3; ++i) closest = std::min(closest, glm::length(w.bodies[i].position - w.bodies[(i + 1) % 3].position));
        return false;
    });
    ASSERT_EQ(g.world.bodies.size(), 3u);
    EXPECT_LT(closest, 0.02 * AU);
    EXPECT_NEAR(g.world.ComputeTotalEnergy() / before, 1.0, 5e-3);
    double farthest = 0.0;  // one of them has been thrown out
    for (const Body& b : g.world.bodies) farthest = std::max(farthest, glm::length(b.position));
    EXPECT_GT(farthest, 12.0 * AU);
}

TEST(Experiments, TheProbeReturnsToItsStart) {
    const Generated start = make(SystemPresetType::RestrictedThreeBody);
    const auto seen = [](const PhysicsWorld& w) {  // in the frame that turns with the Moon, in units of its distance
        const glm::dvec3 x = w.bodies[1].position - w.bodies[0].position, p = w.bodies[2].position - w.bodies[0].position;
        return glm::dvec2(glm::dot(p, x), x.x * p.y - x.y * p.x) / glm::dot(x, x);
    };
    const Body &earth = start.world.bodies[0], &moon = start.world.bodies[1];
    const double period = 17.0652165601579625588917206249 * std::sqrt(std::pow(3.844e8, 3) / (G * (earth.mass + moon.mass)));
    double nearest = 1.0, farthest = 0.0;
    const Generated g = play("Restricted three-body problem", 1.02 * period, [&](const PhysicsWorld& w, double t) {
        const double away = glm::length(seen(w) - seen(start.world));
        farthest = std::max(farthest, away);
        if (t > 0.98 * period) nearest = std::min(nearest, away);
        return false;
    });
    EXPECT_GT(farthest, 1.0);
    EXPECT_LT(nearest, 0.05);
    ASSERT_EQ(g.world.bodies.size(), 5u);
    const glm::dvec3 moonAt = g.world.bodies[1].position - g.world.bodies[0].position;
    for (int i = 3; i < 5; ++i) {
        const glm::dvec3 p = g.world.bodies[i].position - g.world.bodies[0].position;
        EXPECT_NEAR(glm::dot(p, moonAt) / glm::dot(moonAt, moonAt), 0.5, 0.02);
    }
}

TEST(Experiments, JupiterThrowsTheProbeOut) {
    const PhysicsWorld start = make(SystemPresetType::Slingshot).world;
    EXPECT_TRUE(ComputeOrbitalElements(start.bodies[2], start.bodies[0]).isBound);
    EXPECT_NEAR(glm::length(start.bodies[2].position - start.bodies[0].position) / AU, 1.5, 1.0);
    double closest = AU;
    const Generated g = play("Gravitational slingshot", 4.0 * kYear, [&](const PhysicsWorld& w, double) {
        closest = std::min(closest, glm::length(w.bodies[2].position - w.bodies[1].position));
        return false;
    });
    EXPECT_NEAR(closest / 4.0e8, 1.0, 0.1);
    EXPECT_FALSE(ComputeOrbitalElements(g.world.bodies[2], g.world.bodies[0]).isBound);
}

TEST(Experiments, TheAsteroidMissesTheEarthAsPlanned) {
    double closest = AU, when = 0.0;
    const Generated g = play("Asteroid approach", 2.0 * 86400.0, [&](const PhysicsWorld& w, double t) {
        const double r = glm::length(w.bodies[2].position - w.bodies[0].position);
        if (r < closest) closest = r, when = t;
        return false;
    });
    EXPECT_EQ(g.world.bodies.size(), 3u);
    EXPECT_NEAR(closest / 3.8e7, 1.0, 0.01);
    EXPECT_NEAR(when / 86400.0, 0.85, 0.01);
}

TEST(Experiments, ThePlanetsCollide) {
    double when = 0.0;
    const Generated g = play("Planetary collision", 86400.0, [&](const PhysicsWorld& w, double t) { when = t; return w.bodies.size() != 2; });
    EXPECT_NE(g.world.bodies.size(), 2u);
    EXPECT_NEAR(when / 3600.0, 12.0, 0.2);
}

TEST(Experiments, CrowdedGiantsLoseTheirOrbits) {
    double when = 0.0;
    play("Orbital instability", 60.0 * kYear, [&](const PhysicsWorld& w, double t) {
        when = t;
        if (w.bodies.size() < 6) return true;
        for (std::size_t i = 1; i < 6; ++i) if (ComputeOrbitalElements(w.bodies[i], w.bodies[0]).eccentricity > 0.3) return true;
        return false;
    });
    EXPECT_GT(when, 1.0 * kYear);  // not at once
    EXPECT_LT(when, 40.0 * kYear);
}

TEST(StructureGenerator, EveryTypeIsFiniteBoundAndHasNoNetMomentum) {
    for (int type = 0; type <= static_cast<int>(StructurePresetType::CosmicWeb); ++type) {
        SCOPED_TRACE(type);
        Generated g;
        StructureGenParams params;
        params.bodyCount = 1000;
        GenerateStructure(static_cast<StructurePresetType>(type), params, g.world, g.visuals);
        expectSane(g);
        EXPECT_GE(g.world.bodies.size(), 900u);
        EXPECT_LT(g.world.ComputeTotalEnergy(), 0.0);
        PhysicsWorld pulling = g.world;  // decorative gas is left out of the balance
        pulling.bodies.erase(std::remove_if(pulling.bodies.begin(), pulling.bodies.end(),
                                            [](const Body& b) { return !b.affectsGravity; }), pulling.bodies.end());
        if (type < static_cast<int>(StructurePresetType::Supercluster)) EXPECT_LT(momentumResidual(pulling), 1e-12);
        if (type < static_cast<int>(StructurePresetType::SpiralGalaxy)) {
            EXPECT_NEAR(2.0 * g.world.ComputeTotalKineticEnergy() / -g.world.ComputeTotalPotentialEnergy(), 1.0, 0.01);
        }
        for (const auto& entry : g.visuals) {
            EXPECT_NE(entry.second.modelingKind, ModelingKind::Physical);
            if (entry.second.type == CelestialType::Nebula) EXPECT_EQ(entry.second.modelingKind, ModelingKind::ProceduralVisual);
        }
    }
}

TEST(StructureGenerator, SpiralGalaxyKeepsRotatingAtItsSize) {
    Generated g;
    StructureGenParams params;
    params.bodyCount = 1000;
    GenerateStructure(StructurePresetType::SpiralGalaxy, params, g.world, g.visuals);
    const auto medianRadius = [&g] {
        std::vector<double> r;
        for (const Body& b : g.world.bodies) r.push_back(glm::length(b.position - g.world.bodies[0].position));
        std::nth_element(r.begin(), r.begin() + r.size() / 2, r.end());
        return r[r.size() / 2];
    };
    g.world.solver = SolverType::BarnesHut;
    const double before = medianRadius(), spin = g.world.ComputeTotalAngularMomentum().z;
    const double myr = 3.156e13;
    for (int i = 0; i < 1000; ++i) Integrator::Step(g.world, 0.3 * myr);  // more than one turn at the median radius
    EXPECT_NEAR(medianRadius() / before, 1.0, 0.25);
    EXPECT_NEAR(g.world.ComputeTotalAngularMomentum().z / spin, 1.0, 0.02);
}

TEST(Calendar, CountsDaysBothWays) {
    EXPECT_EQ(DaysAtNoon({2000, 1, 1}), 0.0);
    EXPECT_EQ(DaysAtNoon({1970, 1, 1}), -10957.0);
    EXPECT_EQ(DaysAtNoon({2026, 12, 24}), 9854.0);
    for (double days = -80000.0; days < 40000.0; days += 1.0) ASSERT_EQ(DaysAtNoon(DateOf(days)), days);
    EXPECT_TRUE(DateOf(0.6) == (CalendarDate{2000, 1, 2}));  // midnight has passed
    EXPECT_EQ(DaysInMonth(1900, 2), 28);
    EXPECT_EQ(DaysInMonth(2000, 2), 29);
    EXPECT_EQ(DateText(DaysAtNoon({1969, 7, 20})), "20 Jul 1969");
    EXPECT_EQ(DateText(1.0e12), "");
}

namespace {
struct Sky {
    PhysicsWorld world;
    VisualsMap visuals;
    explicit Sky(double days) {
        SystemGenParams params;
        params.daysSinceJ2000 = days;
        params.includeAsteroidBelt = false;
        GenerateSystem(SystemPresetType::SolarSystem, params, world, visuals);
    }
    glm::dvec3 at(const char* name) const {
        for (const Body& b : world.bodies) if (visuals.at(b.id).name == name) return b.position;
        throw std::runtime_error(name);
    }
    double apart(const char* a, const char* b) const {  // degrees, seen from the Earth
        const glm::dvec3 u = glm::normalize(at(a) - at("Earth")), v = glm::normalize(at(b) - at("Earth"));
        return std::acos(std::clamp(glm::dot(u, v), -1.0, 1.0)) * 180.0 / PI;
    }
};
}

TEST(SolarSystemOnADate, AgreesWithEventsThatHappened) {
    EXPECT_LT(Sky(DaysAtNoon({2020, 12, 21}) + 0.27).apart("Jupiter", "Saturn"), 0.3);  // it was 0.1
    EXPECT_GT(Sky(DaysAtNoon({2020, 7, 1})).apart("Jupiter", "Saturn"), 4.0);
    // Total eclipses of the Sun: 11 Aug 1999 11:03, 21 Aug 2017 18:26 and 8 Apr 2024 18:17 UTC.
    EXPECT_LT(Sky(DaysAtNoon({1999, 8, 11}) - 0.04).apart("Sun", "Moon"), 1.5);
    EXPECT_LT(Sky(DaysAtNoon({2017, 8, 21}) + 0.27).apart("Sun", "Moon"), 1.5);
    EXPECT_LT(Sky(DaysAtNoon({2024, 4, 8}) + 0.26).apart("Sun", "Moon"), 1.5);
    // Total eclipses of the Moon: 21 Jan 2019 5:12 and 14 Mar 2025 6:59.
    EXPECT_GT(Sky(DaysAtNoon({2019, 1, 21}) - 0.28).apart("Sun", "Moon"), 178.5);
    EXPECT_GT(Sky(DaysAtNoon({2025, 3, 14}) - 0.21).apart("Sun", "Moon"), 178.5);
    // Mars opposite the Sun, and close, on 27 Aug 2003: 0.373 AU.
    const Sky mars(DaysAtNoon({2003, 8, 27}));
    EXPECT_NEAR(glm::length(mars.at("Mars") - mars.at("Earth")) / AU, 0.373, 0.002);
    // The transit of Venus on 6 June 2012, 1:30.
    EXPECT_LT(Sky(DaysAtNoon({2012, 6, 6}) - 0.44).apart("Sun", "Venus"), 0.4);
    const Sky january(DaysAtNoon({2024, 1, 3})), july(DaysAtNoon({2024, 7, 5}));  // nearest to and farthest from the Sun
    EXPECT_NEAR(glm::length(january.at("Earth") - january.at("Sun")) / AU, 0.9833, 0.0005);
    EXPECT_NEAR(glm::length(july.at("Earth") - july.at("Sun")) / AU, 1.0167, 0.0005);
}

TEST(WhatIf, ChangesWhatItSays) {
    const Sky before(0.0);
    const auto after = [&](WhatIf what) {
        Sky s(0.0);
        RunWhatIf(what, s.world, s.visuals, 3.0 * AU);
        EXPECT_EQ(s.world.bodies.size(), s.visuals.size());
        for (const Body& b : s.world.bodies) {
            EXPECT_TRUE(s.visuals.count(b.id));
            EXPECT_TRUE(std::isfinite(glm::length(b.position) + glm::length(b.velocity)) && b.radius > 0.0);
        }
        return s;
    };
    const Body sun = before.world.bodies[0], jupiter = before.world.bodies[6];
    EXPECT_EQ(WhatIfText(WhatIf::Vanish, before.world, before.visuals), "the Sun vanished");
    EXPECT_EQ(WhatIfText(WhatIf::SecondStar, before.world, before.visuals), "Jupiter became a star");
    EXPECT_EQ(after(WhatIf::Vanish).world.FindBody(sun.id), nullptr);
    Sky hole = after(WhatIf::BlackHole);
    EXPECT_EQ(hole.world.bodies[0].mass, sun.mass);
    EXPECT_NEAR(hole.world.bodies[0].radius, 2954.0, 5.0);
    EXPECT_TRUE(hole.world.bodies[0].isBlackHole);
    EXPECT_EQ(hole.visuals.at(sun.id).name, "Sun");
    EXPECT_EQ(WhatIfText(WhatIf::BlackHole, hole.world, hole.visuals), "");  // it is one already
    EXPECT_EQ(after(WhatIf::TwiceAsHeavy).world.bodies[0].mass, 2.0 * sun.mass);
    EXPECT_NEAR(after(WhatIf::HalfAsHeavy).world.bodies[0].radius, sun.radius / std::cbrt(2.0), 1.0);
    EXPECT_NEAR(after(WhatIf::SecondStar).world.FindBody(jupiter.id)->mass / SOLAR_MASS, 0.3, 1e-9);
    const Sky passing = after(WhatIf::PassingStar);
    EXPECT_EQ(passing.world.bodies.size(), before.world.bodies.size() + 1);
    EXPECT_FALSE(ComputeOrbitalElements(passing.world.bodies.back(), passing.world.bodies[0]).isBound);
    for (const Body& b : after(WhatIf::Stop).world.bodies) EXPECT_EQ(b.velocity, sun.velocity);
    // There and back again.
    Sky s(0.0);
    for (int i = 0; i < 200; ++i) Integrator::Step(s.world, 3600.0, IntegratorType::VelocityVerlet);
    RunWhatIf(WhatIf::Backwards, s.world, s.visuals, AU);
    for (int i = 0; i < 200; ++i) Integrator::Step(s.world, 3600.0, IntegratorType::VelocityVerlet);
    for (std::size_t i = 0; i < s.world.bodies.size(); ++i) EXPECT_LT(glm::length(s.world.bodies[i].position - before.world.bodies[i].position), 1000.0);
    // Nothing to do in an empty or a lonely world.
    PhysicsWorld empty;
    VisualsMap none;
    for (int i = 0; i < static_cast<int>(WhatIf::Count); ++i) {
        EXPECT_EQ(WhatIfText(static_cast<WhatIf>(i), empty, none), "");
        RunWhatIf(static_cast<WhatIf>(i), empty, none, AU);
    }
}
