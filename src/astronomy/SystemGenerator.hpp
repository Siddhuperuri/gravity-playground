#pragma once

#include <cstdint>
#include <glm/vec3.hpp>
#include <string>
#include <vector>

#include "astronomy/CelestialTypes.hpp"
#include "physics/PhysicsWorld.hpp"

namespace gravity {

enum class SystemPresetType {
    SolarSystem, ExoplanetSystem, BinaryStar, TripleStarHierarchical, FigureEightThreeBody, GasGiantMoonSystem,
    LagrangeTrojans, LegacyThreeBody, LegacyEarthMoon,
    CompactBinary,  // two black holes about 20 seconds from merging
    JupiterSystem, SaturnSystem, AsteroidBelt, KuiperBelt,
    OortCloud,
    ThreeBody,            // Burrau's masses 3, 4 and 5 at the corners of a 3-4-5 triangle, but turning slowly
    RestrictedThreeBody,  // probes on Arenstorf's closed orbit around the Earth and the Moon, and at L4 and L5
    Slingshot,            // a probe that Jupiter throws out of the Solar System
    AsteroidApproach,     // as close as Apophis in 2029
    PlanetaryCollision,   // a Mars-sized planet hits the young Earth
    OrbitalInstability,   // five giants too close together
    Custom      // see CustomSystemParams
};

// A system to order. Random choices follow the seed.
struct CustomSystemParams {
    int stars = 1;    // 1 to 3. Two are a close pair; a third circles everything from far outside.
    int planets = 6;  // 0 to 20
    int moonsPerPlanet = 0;  // 0 to 5
    double minDistanceAu = 0.4, maxDistanceAu = 12.0;  // of the planets
    double minMassEarths = 0.5, maxMassEarths = 100.0;
    double minEccentricity = 0.0, maxEccentricity = 0.05;  // 0 to 0.8
    double maxInclinationDeg = 3.0;  // of the planets' orbits; moons share the plane of their planet
    double speedScale = 1.0;         // 1 keeps the orbits above
    double speedVariation = 0.0;     // 0 to 0.5, random change of each planet's speed
};
CustomSystemParams Sanitized(CustomSystemParams params);  // inside the limits above, with ordered ranges

// What will not last about such a system, as sentences. Empty if it should be stable.
std::vector<std::string> CustomSystemWarnings(const CustomSystemParams& params, uint32_t seed);

struct SystemGenParams {
    glm::dvec3 origin{0.0, 0.0, 0.0};      // m, where the centre of mass goes
    double scaleMultiplier = 1.0;     // stretches orbits, not bodies; speeds follow from the new distances
    uint32_t seed = 42;               // GasGiantMoonSystem: even gives Jupiter, odd gives Saturn
    int bodyCount = 8;                // planets, moons (up to the 4 or 5 known ones), or trojans / 10
    bool includeAsteroidBelt = true;  // with Bennu, Vesta and Comet 67P
    double massRatio = 0.6;           // BinaryStar: second star / first star
    bool includeCircumbinaryPlanet = true;
    CustomSystemParams custom;        // Custom
    double daysSinceJ2000 = 0.0;      // SolarSystem: where the planets were on that day. Good from 1800 to 2050.
};

// Adds a system to the world, then brings the whole world's net momentum to zero.
// CompactBinary also lowers world.softeningLength, because its orbit is smaller than the default allows.
void GenerateSystem(SystemPresetType type, const SystemGenParams& params, PhysicsWorld& world, VisualsMap& visuals);

}
