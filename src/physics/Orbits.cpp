#include "physics/Orbits.hpp"

#include <algorithm>
#include <cmath>
#include <glm/geometric.hpp>

#include "physics/Constants.hpp"
#include "physics/Integrator.hpp"

namespace gravity::Orbits {
namespace {

constexpr std::size_t kMaxSources = 16;  // keeps the prediction cheap in crowded scenes
constexpr int kMaxSubsteps = 4000;  // for the whole path; a path that needs more is cut short

// Time to cover one radian of a circular orbit, squared and divided by G.
double periodScore(const Body& attractor, glm::dvec3 position) {
    const double r = std::max(glm::length(position - attractor.position), attractor.radius);
    return r * r * r / attractor.mass;
}

}

const Body* DominantAttractor(const PhysicsWorld& world, glm::dvec3 position, double heavierThan, uint64_t ignoreId) {
    const Body* best = nullptr;
    for (const Body& b : world.bodies) {
        if (!b.affectsGravity || b.id == ignoreId || !(b.mass > heavierThan)) continue;
        if (!best || periodScore(b, position) < periodScore(*best, position)) best = &b;
    }
    return best;
}

double CircularSpeed(const PhysicsWorld& world, const Body& attractor, const Body& body) {
    const glm::dvec3 offset = body.position - attractor.position;
    const double rSq = glm::dot(offset, offset);
    const double distSq = rSq + world.softeningLength * world.softeningLength;
    if (!(rSq > 0.0)) return 0.0;
    // The attractor falls towards the body too, unless it is pinned.
    const double mass = attractor.mass + (body.affectsGravity && !attractor.isStatic ? body.mass : 0.0);
    return std::sqrt(std::max(G * world.gravityScale * mass, 0.0) * rSq / (distSq * std::sqrt(distSq)));
}

Prediction Predict(const PhysicsWorld& world, const Body& body, double fixedDt, int steps) {
    Prediction result;
    result.points.push_back(body.position);
    if (!(fixedDt > 0.0) || steps <= 0) return result;

    // The dominant attractor first, then the strongest pulls.
    const Body* attractor = DominantAttractor(world, body.position, 0.0, body.id);
    std::vector<const Body*> sources;
    for (const Body& b : world.bodies) {
        if (b.affectsGravity && b.id != body.id && &b != attractor) sources.push_back(&b);
    }
    const auto pull = [&body](const Body* b) {
        const glm::dvec3 d = b->position - body.position;
        return b->mass / std::max(glm::dot(d, d), 1.0);
    };
    const std::size_t kept = std::min(sources.size(), kMaxSources - 1);
    std::partial_sort(sources.begin(), sources.begin() + static_cast<std::ptrdiff_t>(kept), sources.end(),
                      [&pull](const Body* a, const Body* b) { return pull(a) > pull(b); });
    sources.resize(kept);

    PhysicsWorld copy;
    copy.softeningLength = world.softeningLength;
    copy.gravityScale = world.gravityScale;
    copy.AddBody(body);
    if (attractor) copy.AddBody(*attractor);
    for (const Body* b : sources) copy.AddBody(*b);

    double span = steps * fixedDt * 8.0;  // nothing to orbit
    if (attractor) {
        const double mu = G * world.gravityScale * (attractor->mass + (body.affectsGravity ? body.mass : 0.0));
        const double r = std::max(glm::length(body.position - attractor->position), attractor->radius);
        const glm::dvec3 v = body.velocity - attractor->velocity;
        const double inverseAxis = 2.0 / r - glm::dot(v, v) / mu;  // of the ellipse; not positive if it escapes
        const double axis = inverseAxis > 0.0 ? std::min(1.0 / inverseAxis, 10.0 * r) : r;
        if (mu > 0.0) span = 2.0 * PI * std::sqrt(axis * axis * axis / mu);
    }
    const double pointDt = span / steps;
    const uint64_t movedId = copy.bodies[0].id;

    int substeps = 0;
    for (int i = 0; i < steps && !result.impact; ++i) {
        for (double left = pointDt; left > 1.0e-9 * pointDt && !result.impact;) {
            if (++substeps > kMaxSubsteps) return result;
            const double dt = std::min(left, Integrator::StableStep(copy, 0.25 * pointDt, movedId));
            Integrator::Step(copy, dt);
            left -= dt;
            const Body& moved = copy.bodies[0];
            for (std::size_t k = 1; k < copy.bodies.size() && moved.collides; ++k) {
                const Body& other = copy.bodies[k];
                if (other.collides && glm::length(other.position - moved.position) < other.radius + moved.radius) {
                    result.impact = true;
                }
            }
        }
        const glm::dvec3 frame = attractor ? copy.bodies[1].position - attractor->position : glm::dvec3(0.0);
        result.points.push_back(copy.bodies[0].position - frame);
    }
    return result;
}

}
