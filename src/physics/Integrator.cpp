#include "physics/Integrator.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <glm/geometric.hpp>
#include <limits>
#include <vector>

#include "physics/Constants.hpp"

namespace gravity::Integrator {
namespace {

void stepVelocityVerlet(PhysicsWorld& world, double dt) {
    if (world.accelerationsStale) world.ComputeAccelerations();
    for (Body& b : world.bodies) {
        if (b.isStatic) continue;
        b.velocity += 0.5 * dt * b.acceleration;
        b.position += dt * b.velocity;
    }
    world.ComputeAccelerations();
    for (Body& b : world.bodies) {
        if (!b.isStatic) b.velocity += 0.5 * dt * b.acceleration;
    }
}

// Drift, kick, drift: the other half of the leapfrog family. One force sum per step, taken in the middle.
void stepLeapfrog(PhysicsWorld& world, double dt) {
    const auto drift = [&world, dt] {
        for (Body& b : world.bodies) if (!b.isStatic) b.position += 0.5 * dt * b.velocity;
    };
    drift();
    world.ComputeAccelerations();
    for (Body& b : world.bodies) if (!b.isStatic) b.velocity += dt * b.acceleration;
    drift();
    world.accelerationsStale = true;
}

void stepSymplecticEuler(PhysicsWorld& world, double dt) {
    world.ComputeAccelerations();
    for (Body& b : world.bodies) {
        if (b.isStatic) continue;
        b.velocity += dt * b.acceleration;
        b.position += dt * b.velocity;
    }
    world.accelerationsStale = true;
}

void stepRK4(PhysicsWorld& world, double dt) {
    struct State {
        glm::dvec3 position, velocity;        // at the start of the step
        glm::dvec3 positionSum, velocitySum;  // weighted derivative sums
    };
    std::vector<State> states;
    states.reserve(world.bodies.size());
    for (const Body& b : world.bodies) states.push_back({b.position, b.velocity, glm::dvec3(0.0), glm::dvec3(0.0)});

    const double weights[4] = {1.0, 2.0, 2.0, 1.0};
    const double nextOffset[3] = {0.5 * dt, 0.5 * dt, dt};
    for (int stage = 0; stage < 4; ++stage) {
        world.ComputeAccelerations();
        for (std::size_t i = 0; i < states.size(); ++i) {
            Body& b = world.bodies[i];
            State& s = states[i];
            if (b.isStatic) continue;
            const glm::dvec3 dPosition = b.velocity;
            const glm::dvec3 dVelocity = b.acceleration;
            s.positionSum += weights[stage] * dPosition;
            s.velocitySum += weights[stage] * dVelocity;
            if (stage < 3) {
                b.position = s.position + nextOffset[stage] * dPosition;
                b.velocity = s.velocity + nextOffset[stage] * dVelocity;
            } else {
                b.position = s.position + dt / 6.0 * s.positionSum;
                b.velocity = s.velocity + dt / 6.0 * s.velocitySum;
            }
        }
    }
    world.accelerationsStale = true;
}

}

void Step(PhysicsWorld& world, double dt, IntegratorType type) {
    switch (type) {
        case IntegratorType::VelocityVerlet: stepVelocityVerlet(world, dt); break;
        case IntegratorType::SymplecticEuler: stepSymplecticEuler(world, dt); break;
        case IntegratorType::RK4: stepRK4(world, dt); break;
        case IntegratorType::Leapfrog: stepLeapfrog(world, dt); break;
    }
}

bool IsCrowded(const PhysicsWorld& world) {
    return world.solver == SolverType::BarnesHut ||
           std::count_if(world.bodies.begin(), world.bodies.end(), [](const Body& b) { return b.affectsGravity; }) > 1000;
}

double StableStep(const PhysicsWorld& world, double maxDt, uint64_t onlyId) {
    static constexpr double kFraction = 0.05;  // of the time per radian: at least 126 steps per orbit
    static constexpr int kMaxHalvings = 40;

    const double g = G * world.gravityScale;
    double limit = std::numeric_limits<double>::infinity();
    const auto halvedToFit = [&limit, maxDt] {
        double dt = maxDt;
        for (int k = 0; k < kMaxHalvings && dt > limit; ++k) dt *= 0.5;
        return dt;
    };
    if (onlyId == 0 && IsCrowded(world)) {
        double strongest = 0.0;
        for (const Body& b : world.bodies) strongest = std::max(strongest, glm::length(b.acceleration));
        // The usual rule for softened N-body codes: sqrt(2 * 0.025 * softening / acceleration).
        if (strongest > 0.0) limit = std::sqrt(0.05 * world.softeningLength / strongest);
        return halvedToFit();
    }
    // `rate` is how fast the timescale grows. Using its value half a step ahead makes the choice the same for
    // the inbound and outbound halves of an orbit; otherwise elongated orbits steadily lose energy.
    const auto consider = [&limit](double timescale, double rate) {
        const double step = kFraction * timescale;
        limit = std::min(limit, step / (1.0 - std::clamp(0.5 * kFraction * rate, -0.5, 0.5)));
    };
    for (std::size_t i = 0; i < world.bodies.size(); ++i) {
        const Body& a = world.bodies[i];
        if (!a.affectsGravity) continue;  // two test particles neither pull nor touch each other
        for (std::size_t j = 0; j < world.bodies.size(); ++j) {
            const Body& b = world.bodies[j];
            if (j == i || (b.affectsGravity && j < i)) continue;  // each pair once
            if ((onlyId != 0 && a.id != onlyId && b.id != onlyId) || (a.isStatic && b.isStatic)) continue;
            const glm::dvec3 offset = b.position - a.position, velocity = b.velocity - a.velocity;
            // Closer than touching or softened, nothing changes any faster.
            const double contact = a.collides && b.collides ? a.radius + b.radius : 0.0;
            const double rSq = std::max(glm::dot(offset, offset) + world.softeningLength * world.softeningLength,
                                        contact * contact);
            const double mu = g * ((a.affectsGravity ? a.mass : 0.0) + (b.affectsGravity ? b.mass : 0.0));
            const double r = std::sqrt(rSq), growth = glm::dot(offset, velocity) / rSq;
            if (mu > 0.0) {
                const double orbit = std::sqrt(rSq * r / mu);
                consider(orbit, 1.5 * orbit * growth);
            }
            const double speedSq = glm::dot(velocity, velocity);
            if (contact > 0.0 && speedSq > 0.0) {
                const double pass = r / std::sqrt(speedSq);
                consider(pass, pass * growth * (1.0 + mu / (speedSq * r)));
            }
        }
    }
    return halvedToFit();
}

}
