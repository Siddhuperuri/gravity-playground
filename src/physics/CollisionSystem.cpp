#include "physics/CollisionSystem.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <glm/geometric.hpp>
#include <utility>

#include "physics/Constants.hpp"
#include "physics/Vectors.hpp"

namespace gravity::CollisionSystem {
namespace {

// In every helper a dominates b, so b is static only when a black hole swallows it in mergeInto.
// n is the unit normal from a to b.

bool dominates(const Body& a, const Body& b) {
    return a.isStatic != b.isStatic ? a.isStatic : a.mass >= b.mass;
}

// b's share of the pair's inverse mass. Written with masses so that a zero mass cannot divide by zero.
double inverseMassShareOfB(const Body& a, const Body& b) {
    if (a.isStatic) return 1.0;
    const double total = a.mass + b.mass;
    return total > 0.0 ? a.mass / total : 0.5;
}

void separate(Body& a, Body& b, glm::dvec3 n, double dist, double minDist) {
    // The tiny extra gap keeps rounding from leaving the pair overlapping.
    const double push = minDist * (1.0 + 1e-9) - dist;
    const double shareB = inverseMassShareOfB(a, b);
    a.position -= (1.0 - shareB) * push * n;
    b.position += shareB * push * n;
}

// j = -(1 + e) vn / (1/ma + 1/mb), applied as j/ma and j/mb.
void applyImpulse(Body& a, Body& b, glm::dvec3 n, double restitution) {
    const double vn = glm::dot(b.velocity - a.velocity, n);
    if (vn >= 0.0) return;
    const double deltaV = -(1.0 + restitution) * vn;
    const double shareB = inverseMassShareOfB(a, b);
    a.velocity -= (1.0 - shareB) * deltaV * n;
    b.velocity += shareB * deltaV * n;
}

void mergeInto(Body& a, const Body& b) {
    const double total = a.mass + b.mass;
    if (b.isStatic && !a.isStatic) {  // swallowing a pinned body pins the black hole in its place
        a.position = b.position;
        a.velocity = b.velocity;
        a.isStatic = true;
    } else if (!a.isStatic && total > 0.0) {  // a static body stays pinned and absorbs the momentum
        const double inertia = InertialMass(a) + InertialMass(b);
        a.position = (InertialMass(a) * a.position + InertialMass(b) * b.position) / inertia;
        a.velocity = (InertialMass(a) * a.velocity + InertialMass(b) * b.velocity) / inertia;
    }
    a.haloMass += b.haloMass;
    a.haloRadius = std::max(a.haloRadius, b.haloRadius);
    const double volume = a.mass / a.density + b.mass / b.density;
    a.mass = total;
    a.affectsGravity = a.affectsGravity || b.affectsGravity;
    double density = total / volume;
    double radius = ComputeRadiusFromMassDensity(total, density);
    if (a.isBlackHole) {  // the horizon grows with mass, not with volume
        radius = SchwarzschildRadius(total);
        density = 3.0 * total / (4.0 * PI * radius * radius * radius);
    }
    if (radius > 0.0) {  // otherwise mass or density was unusable, so keep a's size
        a.density = density;
        a.radius = radius;
    }
}

// Bounces b off a, then replaces b with a ring of equal debris flying outward from b's centre.
// The ring is symmetric, so mass, momentum and centre of mass are unchanged. It lies in the plane of the impact.
void shatter(Body& a, Body& b, glm::dvec3 n, double dist, double restitution, int count,
             std::vector<Body>& debris) {
    const double fragmentRadius = b.radius / std::cbrt(static_cast<double>(count));
    const double ringRadius = 1.01 * std::max(b.radius, fragmentRadius / std::sin(PI / count));

    // Half of the energy lost in the bounce drives the debris, so kinetic energy never increases.
    const double vn = glm::dot(b.velocity - a.velocity, n);
    const double ejectSpeed =
        -vn * std::sqrt(0.5 * inverseMassShareOfB(a, b) * (1.0 - restitution * restitution));

    const glm::dvec3 across = Sideways(n, b.velocity - a.velocity);
    applyImpulse(a, b, n, restitution);
    separate(a, b, n, dist, a.radius + ringRadius + fragmentRadius);

    Body fragment = b;
    fragment.mass = b.mass / count;
    fragment.radius = fragmentRadius;
    for (int k = 0; k < count; ++k) {
        const double angle = 2.0 * PI * k / count;
        const glm::dvec3 direction = std::cos(angle) * n + std::sin(angle) * across;
        fragment.position = b.position + ringRadius * direction;
        fragment.velocity = b.velocity + ejectSpeed * direction;
        debris.push_back(fragment);
    }
}

// Index pairs whose bounding boxes overlap, in index order. Sorting by left edge avoids testing every pair.
std::vector<std::pair<std::size_t, std::size_t>> candidatePairs(const std::vector<Body>& bodies) {
    std::vector<std::pair<double, std::size_t>> byLeftEdge;
    byLeftEdge.reserve(bodies.size());
    for (std::size_t i = 0; i < bodies.size(); ++i) {
        const double left = bodies[i].position.x - bodies[i].radius;
        if (bodies[i].collides && std::isfinite(left)) byLeftEdge.emplace_back(left, i);
    }
    std::sort(byLeftEdge.begin(), byLeftEdge.end());

    std::vector<std::pair<std::size_t, std::size_t>> pairs;
    for (std::size_t s = 0; s < byLeftEdge.size(); ++s) {
        const Body& a = bodies[byLeftEdge[s].second];
        const double right = a.position.x + a.radius;
        for (std::size_t t = s + 1; t < byLeftEdge.size() && byLeftEdge[t].first <= right; ++t) {
            const Body& b = bodies[byLeftEdge[t].second];
            if (std::abs(a.position.y - b.position.y) > a.radius + b.radius || std::abs(a.position.z - b.position.z) > a.radius + b.radius) continue;
            if ((a.isStatic && b.isStatic) || (!a.affectsGravity && !b.affectsGravity)) continue;
            pairs.push_back(std::minmax({byLeftEdge[s].second, byLeftEdge[t].second}));
        }
    }
    std::sort(pairs.begin(), pairs.end());
    return pairs;
}

}

std::vector<CollisionEvent> ResolveCollisions(PhysicsWorld& world, const CollisionConfig& config) {
    std::vector<CollisionEvent> events;
    if (config.mode == CollisionMode::None) return events;

    std::vector<Body>& bodies = world.bodies;
    // Removals and debris are applied after the loops, so indices stay valid throughout.
    std::vector<char> removed(bodies.size(), 0);
    std::vector<Body> debris;
    const double restitution = std::clamp(config.restitution, 0.0, 1.0);

    for (const auto& pair : candidatePairs(bodies)) {
        const std::size_t i = pair.first, j = pair.second;
        if (removed[i] || removed[j]) continue;

        const bool bouncing =
            config.mode == CollisionMode::ElasticBounce || config.mode == CollisionMode::InelasticBounce;
        const bool holeSwallows = !bouncing && bodies[i].isBlackHole != bodies[j].isBlackHole;
        const bool iDominates = holeSwallows ? bodies[i].isBlackHole : dominates(bodies[i], bodies[j]);
        Body& a = bodies[iDominates ? i : j];
        Body& b = bodies[iDominates ? j : i];

        const glm::dvec3 delta = b.position - a.position;
        const double dist = glm::length(delta);
        const double minDist = a.radius + b.radius;
        if (!(dist < minDist)) continue;

        const glm::dvec3 n = dist > 0.0 ? delta / dist : glm::dvec3(1.0, 0.0, 0.0);
        const glm::dvec3 relativeVelocity = b.velocity - a.velocity;
        const double relativeSpeed = glm::length(relativeVelocity);
        // Contact is the middle of the overlap, measured along the normal.
        events.push_back({a.id, b.id, a.position + 0.5 * (a.radius + dist - b.radius) * n,
                          relativeSpeed, a.mass + b.mass});

        if (bouncing) {
            applyImpulse(a, b, n, config.mode == CollisionMode::ElasticBounce ? 1.0 : restitution);
            separate(a, b, n, dist, minDist);
            continue;
        }

        const bool shatters = config.mode == CollisionMode::Fragment && !a.isBlackHole && config.fragmentCount >= 2 &&
                              relativeSpeed >= config.fragmentSpeedThreshold &&
                              glm::dot(relativeVelocity, n) < 0.0 && b.mass >= config.minFragmentMass;
        if (shatters) {
            shatter(a, b, n, dist, restitution, config.fragmentCount, debris);
        } else {
            mergeInto(a, b);
        }
        removed[iDominates ? j : i] = 1;
    }

    if (events.empty()) return events;
    std::size_t kept = 0;
    for (std::size_t i = 0; i < bodies.size(); ++i) {
        if (!removed[i]) bodies[kept++] = bodies[i];
    }
    bodies.resize(kept);
    for (const Body& fragment : debris) world.AddBody(fragment);
    world.accelerationsStale = true;
    return events;
}

}
