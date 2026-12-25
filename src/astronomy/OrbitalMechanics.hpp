#pragma once

#include <cstdint>

#include "physics/PhysicsWorld.hpp"

namespace gravity {

// The orbit a body would follow around its primary if nothing else pulled on it.
// Softening is ignored, so values are off within a few softening lengths of the primary.
struct OrbitalElements {
    uint64_t primaryBodyId = 0;
    double distanceM = 0.0;
    double speedMs = 0.0;         // relative to the primary, like everything here
    double specificEnergy = 0.0;  // J/kg
    double eccentricity = 0.0;
    double semiMajorAxisM = 0.0;  // negative if hyperbolic, infinite if parabolic
    double periapsisM = 0.0;
    double apoapsisM = 0.0;       // infinite if not bound
    double orbitalPeriodS = 0.0;  // infinite if not bound
    double circularVelocityMs = 0.0;
    double escapeVelocityMs = 0.0;
    double inclinationDeg = 0.0;  // from the xy plane: 0 is counterclockwise seen from above, 180 clockwise
    bool isBound = false;
};

// Only distance and speed are filled in if there is no gravity or the two bodies coincide.
OrbitalElements ComputeOrbitalElements(const Body& body, const Body& primary, double gravityScale = 1.0);

struct OrbitState {
    glm::dvec3 position, velocity;  // relative to the primary; m and m/s
};

// Elliptical orbit (eccentricity below 1), counterclockwise in the xy plane unless it is inclined. mu is G times both
// masses; angles in radians. periapsisAngle is the longitude of periapsis, as in planetary tables: the angle of the
// ascending node, where the orbit rises through the plane, plus the angle from there to the periapsis.
OrbitState StateOnOrbit(double mu, double semiMajorAxisM, double eccentricity, double periapsisAngle, double meanAnomaly,
                        double inclination = 0.0, double ascendingNode = 0.0);

// The heavier body that this one orbits, or nullptr. See Orbits::DominantAttractor for the rule.
const Body* FindDominantAttractor(const Body& body, const PhysicsWorld& world);

// Shifts all velocities so the system's centre of mass stands still and the scene does not drift away.
// Does nothing if a body is pinned, because the pinned body already fixes the frame.
void ZeroSystemMomentum(PhysicsWorld& world);

}
