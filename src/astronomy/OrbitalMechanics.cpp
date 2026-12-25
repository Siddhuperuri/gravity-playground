#include "astronomy/OrbitalMechanics.hpp"

#include <algorithm>
#include <cmath>
#include <glm/geometric.hpp>
#include <limits>

#include "physics/Constants.hpp"
#include "physics/Orbits.hpp"

namespace gravity {

OrbitalElements ComputeOrbitalElements(const Body& body, const Body& primary, double gravityScale) {
    static constexpr double kInfinity = std::numeric_limits<double>::infinity();
    const glm::dvec3 r = body.position - primary.position, v = body.velocity - primary.velocity;

    OrbitalElements e;
    e.primaryBodyId = primary.id;
    e.distanceM = glm::length(r);
    e.speedMs = glm::length(v);
    const double mu = G * gravityScale *
                      ((primary.affectsGravity ? primary.mass : 0.0) + (body.affectsGravity ? body.mass : 0.0));
    if (!(mu > 0.0) || !(e.distanceM > 0.0)) return e;

    const glm::dvec3 spin = glm::cross(r, v);
    const double h = glm::length(spin);
    if (h > 0.0) e.inclinationDeg = std::acos(std::clamp(spin.z / h, -1.0, 1.0)) * 180.0 / PI;
    const glm::dvec3 eccentricity = glm::cross(v, spin) / mu - r / e.distanceM;
    e.eccentricity = glm::length(eccentricity);
    e.specificEnergy = 0.5 * e.speedMs * e.speedMs - mu / e.distanceM;
    e.circularVelocityMs = std::sqrt(mu / e.distanceM);
    e.escapeVelocityMs = std::sqrt(2.0) * e.circularVelocityMs;
    e.periapsisM = h * h / (mu * (1.0 + e.eccentricity));  // holds for every conic

    // Within rounding of zero the orbit is parabolic, and dividing by the energy would give noise.
    const bool parabolic = std::abs(e.specificEnergy) <= 1.0e-12 * mu / e.distanceM;
    e.isBound = !parabolic && e.specificEnergy < 0.0;
    e.semiMajorAxisM = parabolic ? kInfinity : -mu / (2.0 * e.specificEnergy);
    e.apoapsisM = e.isBound ? e.semiMajorAxisM * (1.0 + e.eccentricity) : kInfinity;
    e.orbitalPeriodS =
        e.isBound ? 2.0 * PI * e.semiMajorAxisM * std::sqrt(e.semiMajorAxisM / mu) : kInfinity;
    return e;
}

OrbitState StateOnOrbit(double mu, double semiMajorAxisM, double eccentricity, double periapsisAngle, double meanAnomaly,
                        double inclination, double ascendingNode) {
    double E = eccentricity < 0.8 ? meanAnomaly : PI;
    for (int i = 0; i < 50; ++i) {  // Newton's method on Kepler's equation
        const double step = (E - eccentricity * std::sin(E) - meanAnomaly) / (1.0 - eccentricity * std::cos(E));
        E -= step;
        if (std::abs(step) < 1.0e-14) break;
    }
    const double b = std::sqrt(1.0 - eccentricity * eccentricity);
    const double speed = std::sqrt(mu / semiMajorAxisM) / (1.0 - eccentricity * std::cos(E));
    const double fromNode = periapsisAngle - ascendingNode;
    const glm::dvec3 node(std::cos(ascendingNode), std::sin(ascendingNode), 0.0);
    const glm::dvec3 rising(-std::cos(inclination) * node.y, std::cos(inclination) * node.x, std::sin(inclination));
    const auto turned = [&](double x, double y) {
        const double cosine = std::cos(fromNode), sine = std::sin(fromNode);
        return (cosine * x - sine * y) * node + (sine * x + cosine * y) * rising;
    };
    return {semiMajorAxisM * turned(std::cos(E) - eccentricity, b * std::sin(E)),
            speed * turned(-std::sin(E), b * std::cos(E))};
}

const Body* FindDominantAttractor(const Body& body, const PhysicsWorld& world) {
    return Orbits::DominantAttractor(world, body.position, body.mass, body.id);
}

void ZeroSystemMomentum(PhysicsWorld& world) {
    glm::dvec3 momentum{0.0, 0.0, 0.0};
    double mass = 0.0;
    for (const Body& b : world.bodies) {
        if (b.isStatic) return;
        if (!b.affectsGravity) continue;  // pulls on nothing, so it does not move the centre of mass
        momentum += InertialMass(b) * b.velocity;
        mass += InertialMass(b);
    }
    if (!(mass > 0.0)) return;
    const glm::dvec3 drift = momentum / mass;
    for (Body& b : world.bodies) b.velocity -= drift;
}

}
