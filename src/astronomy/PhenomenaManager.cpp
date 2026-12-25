#include "astronomy/PhenomenaManager.hpp"

#include <algorithm>
#include <cmath>
#include <glm/geometric.hpp>

#include "physics/Constants.hpp"

namespace gravity {
namespace {

bool isNeutronStar(CelestialType type) { return IsCompactObject(type) && type != CelestialType::BlackHole; }

}

const char* PhenomenonName(PhenomenonType type) {
    switch (type) {
        case PhenomenonType::Supernova: return "Supernova";
        case PhenomenonType::Hypernova: return "Hypernova";
        case PhenomenonType::GammaRayBurst: return "Gamma-ray burst";
        case PhenomenonType::GravitationalWave: return "Gravitational wave";
    }
    return "";
}

uint64_t PhenomenaManager::TriggerPhenomenon(PhenomenonType type, glm::dvec3 originM, double durationS,
                                             double maxRadiusM, double jetAngleRad) {
    if (!(durationS > 0.0) || !(maxRadiusM > 0.0) || !std::isfinite(durationS) || !std::isfinite(maxRadiusM)) return 0;
    PhenomenonInstance p;
    p.id = nextId_++;
    p.type = type;
    p.originM = originM;
    p.durationS = durationS;
    p.maxRadiusM = maxRadiusM;
    p.jetAngleRad = jetAngleRad;
    switch (type) {
        case PhenomenonType::Supernova: p.color = {1.0f, 0.62f, 0.35f, 1.0f}; p.intensity = 2.5f; break;
        case PhenomenonType::Hypernova: p.color = {0.65f, 0.7f, 1.0f, 1.0f}; p.intensity = 3.2f; break;
        case PhenomenonType::GammaRayBurst: p.color = {0.7f, 0.6f, 1.0f, 1.0f}; p.intensity = 6.0f; break;
        case PhenomenonType::GravitationalWave: p.color = {0.4f, 0.8f, 1.0f, 1.0f}; p.intensity = 1.1f; break;
    }
    if (active_.size() >= kMaxActive) active_.erase(active_.begin());
    active_.push_back(p);
    return p.id;
}

void PhenomenaManager::OnMerger(const CollisionEvent& event, CelestialType a, CelestialType b, double durationS,
                                double maxRadiusM) {
    if (!IsCompactObject(a) || !IsCompactObject(b)) return;
    TriggerPhenomenon(PhenomenonType::GravitationalWave, event.contactPoint, durationS, maxRadiusM);
    if (isNeutronStar(a) && isNeutronStar(b)) {
        TriggerPhenomenon(PhenomenonType::GammaRayBurst, event.contactPoint, durationS, maxRadiusM, 0.5 * PI);
    }
}

void PhenomenaManager::Restore(const PhenomenonInstance& saved) {
    if (TriggerPhenomenon(saved.type, saved.originM, saved.durationS, saved.maxRadiusM, saved.jetAngleRad) != 0) {
        active_.back().elapsedS = saved.elapsedS;
    }
}

void PhenomenaManager::Update(double dtSim) {
    if (dtSim > 0.0) {
        for (PhenomenonInstance& p : active_) p.elapsedS += dtSim;
    }
    active_.erase(std::remove_if(active_.begin(), active_.end(),
                                 [](const PhenomenonInstance& p) { return p.elapsedS >= p.durationS; }),
                  active_.end());
}

void ApplyBlast(PhysicsWorld& world, PhenomenonType type, glm::dvec3 originM, double radiusM) {
    if (type != PhenomenonType::Supernova && type != PhenomenonType::Hypernova) return;
    const double ejectaMass = 10.0 * SOLAR_MASS, ejectaSpeed = type == PhenomenonType::Hypernova ? 3.0e7 : 1.0e7;
    for (Body& b : world.bodies) {
        const glm::dvec3 offset = b.position - originM;
        const double distance = glm::length(offset);
        if (b.isStatic || distance > radiusM || !(distance > b.radius) || !(b.mass > 0.0)) continue;
        const double caught = ejectaMass * b.radius * b.radius / (4.0 * distance * distance);  // share of the sphere it covers
        b.velocity += ejectaSpeed * caught / (caught + InertialMass(b)) / distance * offset;
    }
}

}
