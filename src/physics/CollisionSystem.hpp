#pragma once

#include <cstdint>
#include <glm/vec3.hpp>
#include <vector>

#include "physics/PhysicsWorld.hpp"

namespace gravity {

enum class CollisionMode { None, ElasticBounce, InelasticBounce, Merge, Fragment };

struct CollisionConfig {
    CollisionMode mode = CollisionMode::Merge;
    double restitution = 0.8;                // clamped to [0, 1]
    double fragmentSpeedThreshold = 5000.0;  // m/s
    int fragmentCount = 6;
    double minFragmentMass = 1.0e15;         // kg; lighter bodies merge, which bounds the debris count
};

// Values describe the moment before the collision was resolved.
struct CollisionEvent {
    uint64_t bodyA;  // the survivor of a merge or fragmentation: a black hole, else static, else the heavier
    uint64_t bodyB;
    glm::dvec3 contactPoint;
    double relativeSpeed;
    double totalMass;
};

namespace CollisionSystem {

// Two test particles never collide with each other.
// Resolves overlapping pairs once. An overlap created by the resolution itself waits for the next call.
// shortcut: only overlap at the end of a step is seen, so bodies that move more than their size per
// step can pass through each other; add swept tests if time warp makes that common.
std::vector<CollisionEvent> ResolveCollisions(PhysicsWorld& world, const CollisionConfig& config);

}
}
