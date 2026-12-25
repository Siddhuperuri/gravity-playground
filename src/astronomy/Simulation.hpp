#pragma once

#include "astronomy/PhenomenaManager.hpp"
#include "physics/PhysicsOptions.hpp"
#include "physics/PhysicsWorld.hpp"

namespace gravity {

// Everything one physics step does, for the live view and for baking alike.
namespace Simulation {

int CountPulling(const PhysicsWorld& world);
void ChooseSolver(PhysicsWorld& world, const PhysicsOptions& options);  // before the first step of a frame
double NextStep(const PhysicsWorld& world, const PhysicsOptions& options, double timeScale);  // s
void Step(PhysicsWorld& world, VisualsMap& visuals, PhenomenaManager& phenomena, const PhysicsOptions& options, double dt,
          double eventDurationS, double eventRadiusM);

}
}
