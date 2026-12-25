#pragma once

#include "physics/CollisionSystem.hpp"
#include "physics/Integrator.hpp"

namespace gravity {

// How the simulation is run, apart from what PhysicsWorld itself holds.
struct PhysicsOptions {
    IntegratorType integrator = IntegratorType::VelocityVerlet;
    CollisionConfig collisions;
    bool autoSolver = true;  // Barnes-Hut above kDirectLimit gravitating bodies
    bool autoStep = true;    // follows the time speed and shrinks for tight orbits; otherwise fixedStep as it is
    double fixedStep = 3600.0;  // s
    bool inspiral = true, tidalDisruption = true, blastPushes = true;
};
inline constexpr int kDirectLimit = 300;

}
