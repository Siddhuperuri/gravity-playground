#pragma once

#include <array>
#include <cstdint>
#include <glm/vec3.hpp>
#include <vector>

#include "physics/PhysicsWorld.hpp"

namespace gravity {

struct FieldSample {
    glm::dvec3 acceleration{0.0, 0.0, 0.0};  // m/s^2
    double potential = 0.0;                  // J/kg, 0 far away from everything
};

// Pull of all bodies at a place, exactly summed. Inside a body it is that of a uniform sphere, for drawing: the
// simulation itself treats bodies as points.
FieldSample FieldAt(const PhysicsWorld& world, const glm::dvec3& position, uint64_t ignoreId = 0);
std::vector<FieldSample> FieldAt(const PhysicsWorld& world, const std::vector<glm::dvec3>& positions);

// Where the body's own pull on its moons wins against the primary's, at the closest point of its orbit, m.
double HillRadius(const Body& body, const Body& primary, double gravityScale = 1.0);

// Distance from the primary's centre at which tides tear apart a body that only its own gravity holds together, m.
double RocheLimit(const Body& primary, double satelliteDensity);

struct LagrangePoints {
    std::array<glm::dvec3, 5> points;  // L1 to L5, as if both were on circular orbits at their present distance
    bool triangularStable = false;     // whether things stay near L4 and L5
};
LagrangePoints ComputeLagrangePoints(const Body& primary, const Body& secondary);

}
