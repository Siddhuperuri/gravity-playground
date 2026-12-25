#include "astronomy/Simulation.hpp"

#include <algorithm>

#include "astronomy/RelativisticEffects.hpp"

namespace gravity::Simulation {

int CountPulling(const PhysicsWorld& world) {
    return static_cast<int>(std::count_if(world.bodies.begin(), world.bodies.end(), [](const Body& b) { return b.affectsGravity; }));
}

void ChooseSolver(PhysicsWorld& world, const PhysicsOptions& options) {
    // Test particles are cheap for the direct sum, so only bodies that pull count.
    const SolverType solver = CountPulling(world) > kDirectLimit ? SolverType::BarnesHut : SolverType::Direct;
    if (options.autoSolver && solver != world.solver) {
        world.solver = solver;
        world.accelerationsStale = true;
    }
    // StableStep reads the accelerations of a crowded world; the integrator reuses them.
    if (world.accelerationsStale && Integrator::IsCrowded(world)) world.ComputeAccelerations();
}

double NextStep(const PhysicsWorld& world, const PhysicsOptions& options, double timeScale) {
    if (!options.autoStep) return options.fixedStep;
    // Structures change slowly, and each of their steps is expensive.
    return Integrator::StableStep(world, timeScale / (Integrator::IsCrowded(world) ? 60.0 : 120.0));
}

void Step(PhysicsWorld& world, VisualsMap& visuals, PhenomenaManager& phenomena, const PhysicsOptions& options, double dt,
          double eventDurationS, double eventRadiusM) {
    Integrator::Step(world, dt, options.integrator);
    ApplyCompactBinaryInspiral(world, visuals, dt, options.inspiral);
    CheckTidalDisruption(world, visuals, options.tidalDisruption);
    for (const CollisionEvent& event : CollisionSystem::ResolveCollisions(world, options.collisions)) {
        const auto a = visuals.find(event.bodyA), b = visuals.find(event.bodyB);
        if (a != visuals.end() && b != visuals.end()) phenomena.OnMerger(event, a->second.type, b->second.type, eventDurationS, eventRadiusM);
        if (!world.FindBody(event.bodyB)) visuals.erase(event.bodyB);  // absorbed or shattered
    }
}

}
