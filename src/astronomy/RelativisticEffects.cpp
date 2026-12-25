#include "astronomy/RelativisticEffects.hpp"

#include <algorithm>
#include <cstddef>
#include <glm/geometric.hpp>
#include <vector>

#include "astronomy/Random.hpp"
#include "physics/Constants.hpp"
#include "physics/Orbits.hpp"
#include "physics/Vectors.hpp"

namespace gravity {
namespace {

std::vector<std::size_t> compactObjects(const PhysicsWorld& world, const VisualsMap& visuals) {
    std::vector<std::size_t> found;
    for (std::size_t i = 0; i < world.bodies.size(); ++i) {
        if (!world.bodies[i].affectsGravity || !world.bodies[i].collides) continue;  // gas and galaxy particles
        const auto it = visuals.find(world.bodies[i].id);
        if (it != visuals.end() && IsCompactObject(it->second.type)) found.push_back(i);
    }
    return found;
}

// Gas is drawn as dots, and is small enough that only what it falls into can touch it.
void addGas(PhysicsWorld& world, VisualsMap& visuals, const char* name, double mass, double radius, glm::dvec3 position,
            glm::dvec3 velocity, double temperatureK, float glow) {
    Body gas;
    gas.position = position;
    gas.velocity = velocity;
    gas.mass = mass;
    gas.radius = radius;
    gas.density = 3.0 * mass / (4.0 * PI * radius * radius * radius);
    gas.affectsGravity = false;
    CelestialVisuals v;
    v.bodyId = world.AddBody(gas);
    v.name = name;
    v.modelingKind = kRelativisticModelingKind;
    v.color = BlackbodyColor(temperatureK);
    v.glowIntensity = glow;
    v.temperatureK = temperatureK;
    v.isParticle = true;
    visuals[v.bodyId] = v;
}

}

void ApplyCompactBinaryInspiral(PhysicsWorld& world, const VisualsMap& visuals, double dt, bool enabled) {
    if (!enabled || !(dt > 0.0)) return;
    const std::vector<std::size_t> compact = compactObjects(world, visuals);
    const double g = G * world.gravityScale;
    for (std::size_t p = 0; p < compact.size(); ++p) {
        for (std::size_t q = p + 1; q < compact.size(); ++q) {
            Body &a = world.bodies[compact[p]], &b = world.bodies[compact[q]];
            if (a.isStatic && b.isStatic) continue;
            const double r = glm::length(b.position - a.position), total = a.mass + b.mass;
            if (!(r > 0.0) || r >= 50.0 * ComputeSchwarzschildRadius(total)) continue;
            const glm::dvec3 velocity = b.velocity - a.velocity;
            const double speedSq = glm::dot(velocity, velocity);
            if (!(speedSq > 0.0)) continue;

            // Radiated power divided by the energy of relative motion gives the rate at which speed is lost.
            const double rate = 32.0 / 5.0 * std::pow(g, 4) * a.mass * b.mass * total * total /
                                (std::pow(c, 5) * std::pow(r, 5) * speedSq);
            const glm::dvec3 change = -std::min(rate * dt, 0.1) * velocity;  // the formula fails at contact
            const double shareB = a.isStatic ? 1.0 : b.isStatic ? 0.0 : a.mass / total;
            a.velocity -= (1.0 - shareB) * change;
            b.velocity += shareB * change;
        }
    }
}

void CheckTidalDisruption(PhysicsWorld& world, VisualsMap& visuals, bool enabled) {
    static constexpr int kPieces = 32;
    static constexpr double kMinMass = 1.0e15;  // kg; smaller rocks are held together by strength, not gravity
    if (!enabled) return;
    std::vector<Body> doomed;
    for (const std::size_t index : compactObjects(world, visuals)) {
        const Body& hole = world.bodies[index];
        for (const Body& b : world.bodies) {
            if (b.isStatic || !b.collides || !b.affectsGravity || !(b.mass >= kMinMass)) continue;
            const double distance = glm::length(b.position - hole.position);
            if (b.id == hole.id || distance >= ComputeRocheLimit(hole.radius, hole.density, b.density)) continue;
            if (distance <= hole.radius + b.radius * 0.01) continue;  // already swallowed whole
            const auto it = visuals.find(b.id);
            if (it == visuals.end() || IsCompactObject(it->second.type) || it->second.type == CelestialType::Custom) continue;
            if (std::any_of(doomed.begin(), doomed.end(), [&b](const Body& d) { return d.id == b.id; })) continue;
            doomed.push_back(b);
            // Stretch along the line to the hole; stored here because the hole's index may change below.
            doomed.back().acceleration = (hole.position - b.position) / distance;
        }
    }
    for (const Body& b : doomed) {
        const glm::dvec3 along = b.acceleration, across = Sideways(along, b.velocity);
        world.RemoveBody(b.id);
        visuals.erase(b.id);
        for (int k = 0; k < kPieces; ++k) {
            // Every offset has an exact opposite, so the centre of mass stays put. All pieces keep the body's
            // velocity: at different depths that means different orbits, which draws out the stream.
            const double s = (2.0 * k + 1.0) / kPieces - 1.0;
            const glm::dvec3 offset = b.radius * (s * along + 0.35 * std::sin(7.0 * s) * across);
            addGas(world, visuals, "Tidal debris", b.mass / kPieces, 1.0e-3 * b.radius, b.position + offset, b.velocity,
                   9000.0 + 9000.0 * (s + 1.0), 3.0f);
        }
    }
}

void SpawnAccretionDisk(uint64_t hostBodyId, int particleCount, double innerRadiusM, double outerRadiusM,
                        PhysicsWorld& world, VisualsMap& visuals) {
    const Body* found = world.FindBody(hostBodyId);
    if (!found || particleCount <= 0 || !(innerRadiusM > 0.0) || !(outerRadiusM > innerRadiusM)) return;
    const Body host = *found;  // AddBody would invalidate the pointer
    Random random(static_cast<uint32_t>(hostBodyId));
    for (int i = 0; i < particleCount; ++i) {
        // Denser towards the middle.
        const double r = innerRadiusM * std::pow(outerRadiusM / innerRadiusM, (i + random.Uniform()) / particleCount);
        const double angle = random.Angle();
        const glm::dvec3 outward(std::cos(angle), std::sin(angle), 0.0);
        Body probe;
        probe.position = host.position + r * outward;
        probe.affectsGravity = false;
        const double speed = Orbits::CircularSpeed(world, host, probe);
        // A power law like that of a real thin disc, fitted to run from blue-white to orange-red over any width.
        const double temperature = 20000.0 * std::pow(2000.0 / 20000.0, std::log(r / innerRadiusM) / std::log(outerRadiusM / innerRadiusM));
        addGas(world, visuals, "Accretion disk", 1.0e-9 * host.mass / particleCount, 1.0e-3 * innerRadiusM, probe.position,
               host.velocity + speed * glm::dvec3(-outward.y, outward.x, 0.0), temperature,
               static_cast<float>(1.2 + 2.5 * innerRadiusM / r));
    }
}

}
