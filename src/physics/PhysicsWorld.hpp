#pragma once

#include <cstdint>
#include <glm/vec3.hpp>
#include <vector>

#include "physics/Body.hpp"

namespace gravity {

// Direct sums every pair exactly. BarnesHut is approximate and much faster above a few hundred bodies.
enum class SolverType { Direct, BarnesHut };

class PhysicsWorld {
public:
    std::vector<Body> bodies;
    uint64_t nextId = 1;
    double softeningLength = 1.0e5;  // m
    double gravityScale = 1.0;
    SolverType solver = SolverType::Direct;
    int maxThreads = 0;              // for forces; 0 uses every core. The result is the same either way.
    double barnesHutTheta = 0.55;  // opening angle; smaller is more accurate and slower
    // True when stored accelerations no longer match the bodies. Set this after editing a position,
    // mass or flag directly; AddBody, RemoveBody, integrators and collisions maintain it themselves.
    bool accelerationsStale = true;

    uint64_t AddBody(Body body);    // overwrites body.id and returns the new one
    bool RemoveBody(uint64_t id);   // false if there is no such body
    Body* FindBody(uint64_t id);    // nullptr if absent; invalidated by AddBody and RemoveBody

    void ComputeAccelerations();

    double ComputeTotalKineticEnergy() const;
    double ComputeTotalPotentialEnergy() const;
    double ComputeTotalEnergy() const;
    glm::dvec3 ComputeTotalMomentum() const;
    glm::dvec3 ComputeTotalAngularMomentum() const;  // about the world origin
    glm::dvec3 ComputeCenterOfMass() const;      // the origin if the total mass is zero

private:
    void addHaloAccelerations();
};

}
