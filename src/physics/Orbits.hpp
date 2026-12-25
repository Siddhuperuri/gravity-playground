#pragma once

#include <cstdint>
#include <glm/vec3.hpp>
#include <vector>

#include "physics/PhysicsWorld.hpp"

namespace gravity::Orbits {

// The body that something at `position` would orbit: the one giving the shortest orbital period, not the
// strongest pull, because the Sun pulls the Moon harder than Earth does. Only bodies heavier than
// `heavierThan` count. nullptr if there is none.
const Body* DominantAttractor(const PhysicsWorld& world, glm::dvec3 position, double heavierThan = 0.0,
                              uint64_t ignoreId = 0);

// Speed relative to the attractor that gives a circular orbit, including softening.
double CircularSpeed(const PhysicsWorld& world, const Body& attractor, const Body& body);

struct Prediction {
    // Seen from the attractor, as if it stood still where it is now, so a moon's path is a loop around its
    // planet and not a ripple along the planet's own orbit. Starts at the body's position.
    std::vector<glm::dvec3> points;
    bool impact = false;  // the path ends in a collision
};

// Simulates a copy of the most influential bodies, never the world itself. Covers about one orbit.
// With nothing to orbit, the path covers 8 * steps * fixedDt seconds.
Prediction Predict(const PhysicsWorld& world, const Body& body, double fixedDt, int steps = 120);

}
