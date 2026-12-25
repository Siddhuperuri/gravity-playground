#pragma once

#include "physics/PhysicsWorld.hpp"

namespace gravity {

enum class IntegratorType { VelocityVerlet, SymplecticEuler, RK4, Leapfrog };

namespace Integrator {

// Advances every non-static body by dt seconds. All accelerations are computed before any body moves.
void Step(PhysicsWorld& world, double dt, IntegratorType type = IntegratorType::VelocityVerlet);

// True under BarnesHut, or with more pulling bodies than can be compared pair by pair in every step.
bool IsCrowded(const PhysicsWorld& world);

// The largest of maxDt, maxDt/2, maxDt/4... that resolves the tightest orbit and the fastest close pass.
// Halving keeps the step constant along a steady orbit, which is what keeps its energy from drifting.
// With onlyId, just the pairs that include that body count.
// In a crowded world the strongest stored acceleration sets the step instead.
double StableStep(const PhysicsWorld& world, double maxDt, uint64_t onlyId = 0);

}
}
