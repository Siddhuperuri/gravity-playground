#pragma once

#include <cmath>
#include <cstdint>

#include "astronomy/CelestialTypes.hpp"
#include "physics/PhysicsWorld.hpp"

namespace gravity {

// APPROXIMATE relativistic models added on top of Newtonian gravity. Nothing here solves Einstein's equations.
inline constexpr ModelingKind kRelativisticModelingKind = ModelingKind::Approximate;

inline double ComputeSchwarzschildRadius(double massKg) { return SchwarzschildRadius(massKg); }

// Innermost stable circular orbit of a non-rotating black hole.
inline double ComputeISCO(double massKg) { return 3.0 * ComputeSchwarzschildRadius(massKg); }

// Inside this distance tides pull a fluid body apart. 0 if an input is not positive.
inline double ComputeRocheLimit(double primaryRadiusM, double primaryDensity, double secondaryDensity) {
    if (!(primaryRadiusM > 0.0) || !(primaryDensity > 0.0) || !(secondaryDensity > 0.0)) return 0.0;
    return 2.44 * primaryRadiusM * std::cbrt(primaryDensity / secondaryDensity);
}

// Slows close pairs of black holes and neutron stars by the energy that gravitational waves carry away
// (Peters' quadrupole formula for circular orbits), so that they spiral together. Call once per physics step.
void ApplyCompactBinaryInspiral(PhysicsWorld& world, const VisualsMap& visuals, double dt, bool enabled);

// Turns bodies inside the Roche limit of a black hole or neutron star into a stream of hot gas with the same
// total mass, momentum and centre of mass. The gas feels gravity but exerts none.
void CheckTidalDisruption(PhysicsWorld& world, VisualsMap& visuals, bool enabled);

// Puts glowing gas on circular orbits around a body, from blue-white inside to orange-red outside.
// Does nothing if there is no such body or the radii are not 0 < inner < outer.
void SpawnAccretionDisk(uint64_t hostBodyId, int particleCount, double innerRadiusM, double outerRadiusM,
                        PhysicsWorld& world, VisualsMap& visuals);

}
