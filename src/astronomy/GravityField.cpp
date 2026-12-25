#include "astronomy/GravityField.hpp"

#include <algorithm>
#include <cmath>
#include <glm/geometric.hpp>

#include "astronomy/OrbitalMechanics.hpp"
#include "physics/ParallelFor.hpp"
#include "physics/Vectors.hpp"

namespace gravity {

FieldSample FieldAt(const PhysicsWorld& world, const glm::dvec3& position, uint64_t ignoreId) {
    const double g = G * world.gravityScale, softeningSq = world.softeningLength * world.softeningLength;
    FieldSample sum;
    for (const Body& b : world.bodies) {
        if (!b.affectsGravity || b.id == ignoreId) continue;
        const glm::dvec3 delta = b.position - position;
        const double r2 = glm::dot(delta, delta);
        const auto add = [&](double mass, double distSq) {
            if (!(distSq > 0.0)) return;
            const double inverse = 1.0 / std::sqrt(distSq);
            sum.acceleration += g * mass * inverse * inverse * inverse * delta;
            sum.potential -= g * mass * inverse;
        };
        if (r2 < b.radius * b.radius) {
            const double cube = b.radius * b.radius * b.radius;
            sum.acceleration += g * b.mass / cube * delta;
            sum.potential -= g * b.mass * (3.0 * b.radius * b.radius - r2) / (2.0 * cube);
        } else {
            add(b.mass, r2 + softeningSq);
        }
        if (b.haloMass > 0.0) add(b.haloMass, r2 + softeningSq + b.haloRadius * b.haloRadius);
    }
    return sum;
}

std::vector<FieldSample> FieldAt(const PhysicsWorld& world, const std::vector<glm::dvec3>& positions) {
    std::vector<FieldSample> samples(positions.size());
    const bool parallel = positions.size() * world.bodies.size() > 40000;
    ParallelFor(static_cast<int>(positions.size()), 32, parallel ? world.maxThreads : 1, [&](int first, int last) {
        for (int i = first; i < last; ++i) samples[static_cast<std::size_t>(i)] = FieldAt(world, positions[static_cast<std::size_t>(i)]);
    });
    return samples;
}

double HillRadius(const Body& body, const Body& primary, double gravityScale) {
    if (!(primary.mass > 0.0) || !(body.mass > 0.0)) return 0.0;
    const OrbitalElements e = ComputeOrbitalElements(body, primary, gravityScale);
    return (e.isBound ? e.periapsisM : e.distanceM) * std::cbrt(body.mass / (3.0 * primary.mass));
}

double RocheLimit(const Body& primary, double satelliteDensity) {
    return 2.44 * ComputeRadiusFromMassDensity(primary.mass, satelliteDensity);  // 2.44 R (density ratio)^(1/3), for a fluid
}

LagrangePoints ComputeLagrangePoints(const Body& primary, const Body& secondary) {
    // Units in which the distance, the total mass and the rate of turning are 1, with the centre of mass at 0.
    const double mu = secondary.mass / (primary.mass + secondary.mass);
    const auto net = [mu](double x) {  // pull and centrifugal force along the line
        const double a = x + mu, b = x - 1.0 + mu;
        return x - (1.0 - mu) * a / std::abs(a * a * a) - mu * b / std::abs(b * b * b);
    };
    const auto solve = [&](double low, double high) {  // net rises from one body to the next, and beyond them
        for (int i = 0; i < 100; ++i) {
            const double middle = 0.5 * (low + high);
            (net(middle) < 0.0 ? low : high) = middle;
        }
        return 0.5 * (low + high);
    };
    static constexpr double kNear = 1.0e-9;
    const glm::dvec3 apart = secondary.position - primary.position;
    const glm::dvec3 centre = primary.position + mu * apart;
    const glm::dvec3 across = glm::length(apart) * Sideways(apart, secondary.velocity - primary.velocity);
    LagrangePoints l;
    l.points = {centre + solve(-mu + kNear, 1.0 - mu - kNear) * apart, centre + solve(1.0 - mu + kNear, 3.0) * apart,
                centre + solve(-3.0, -mu - kNear) * apart, primary.position + 0.5 * apart + std::sqrt(0.75) * across,
                primary.position + 0.5 * apart - std::sqrt(0.75) * across};
    l.triangularStable = std::min(mu, 1.0 - mu) < 0.0385209;  // Routh's limit
    return l;
}

}
