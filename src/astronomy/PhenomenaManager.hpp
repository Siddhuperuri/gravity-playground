#pragma once

#include <cstddef>
#include <cstdint>
#include <glm/vec3.hpp>
#include <glm/vec4.hpp>
#include <vector>

#include "astronomy/CelestialTypes.hpp"
#include "physics/CollisionSystem.hpp"
#include "physics/PhysicsWorld.hpp"

namespace gravity {

enum class PhenomenonType { Supernova, Hypernova, GammaRayBurst, GravitationalWave };

const char* PhenomenonName(PhenomenonType type);
inline constexpr const char* kPhenomenaLabel = "Procedural Visual Approximation";  // show this wherever they are offered

struct PhenomenonInstance {
    uint64_t id = 0;
    PhenomenonType type = PhenomenonType::Supernova;
    glm::dvec3 originM{0.0, 0.0, 0.0};
    double elapsedS = 0.0;
    double durationS = 1.0;
    double maxRadiusM = 1.0;
    double jetAngleRad = 0.0;
    glm::vec4 color{1.0f};
    float intensity = 1.0f;
    ModelingKind modelingKind = ModelingKind::ProceduralVisual;
};

// Short-lived events in simulated time. They are pictures: only ApplyBlast touches the bodies.
class PhenomenaManager {
public:
    static constexpr std::size_t kMaxActive = 64;  // the oldest makes room

    // Returns the new id, or 0 if the duration or radius is not a positive number.
    uint64_t TriggerPhenomenon(PhenomenonType type, glm::dvec3 originM, double durationS, double maxRadiusM,
                               double jetAngleRad = 0.0);

    // Call for each merge with the types the two bodies had before it. Two compact objects give a
    // gravitational wave, and two neutron stars also a gamma-ray burst.
    void OnMerger(const CollisionEvent& event, CelestialType a, CelestialType b, double durationS, double maxRadiusM);

    void Restore(const PhenomenonInstance& saved);  // carries on with an event from a saved scene

    void Update(double dtSim);  // ages events and drops expired ones
    void Clear() { active_.clear(); }

    std::size_t GetActiveCount() const { return active_.size(); }
    const std::vector<PhenomenonInstance>& active() const { return active_; }

private:
    std::vector<PhenomenonInstance> active_;  // oldest first
    uint64_t nextId_ = 1;
};

// Pushes bodies within radiusM outward by the momentum of the ejecta that hit them, all at once. Heavy bodies
// barely move; small ones reach at most the ejecta's speed. Only supernovae and hypernovae have a blast.
void ApplyBlast(PhysicsWorld& world, PhenomenonType type, glm::dvec3 originM, double radiusM);

}
