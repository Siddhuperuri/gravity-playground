#include "physics/PhysicsWorld.hpp"

#include <algorithm>
#include <cmath>
#include <glm/geometric.hpp>

#include "physics/Constants.hpp"
#include "physics/ForceBlock.hpp"
#include "physics/ParallelFor.hpp"
#include "physics/Octree.hpp"

namespace gravity {

uint64_t PhysicsWorld::AddBody(Body body) {
    body.id = nextId++;
    bodies.push_back(body);
    accelerationsStale = true;
    return body.id;
}

bool PhysicsWorld::RemoveBody(uint64_t id) {
    const auto it = std::find_if(bodies.begin(), bodies.end(), [id](const Body& b) { return b.id == id; });
    if (it == bodies.end()) return false;
    bodies.erase(it);
    accelerationsStale = true;
    return true;
}

Body* PhysicsWorld::FindBody(uint64_t id) {
    const auto it = std::find_if(bodies.begin(), bodies.end(), [id](const Body& b) { return b.id == id; });
    return it == bodies.end() ? nullptr : &*it;
}

// Every block is computed from data that nobody changes and written to its own bodies only, so neither the
// number of threads nor their timing can affect the result, not even in the last digit.
void PhysicsWorld::ComputeAccelerations() {
    accelerationsStale = false;
    const double g = G * gravityScale;
    if (solver == SolverType::BarnesHut) {
        const Octree tree(bodies);
        const int blocks = tree.blockCount();
        ParallelFor(blocks, 4, blocks > 16 ? maxThreads : 1, [&](int firstBlock, int lastBlock) {
            thread_local std::vector<PointMass> scratch;
            for (int block = firstBlock; block < lastBlock; ++block) {
                const ForceBlock forces = tree.Accelerations(block, barnesHutTheta, g, softeningLength, scratch);
                const std::uint32_t* index = tree.blockBodies(block);
                for (int k = 0; k < forces.count; ++k) bodies[index[k]].acceleration = {forces.ax[k], forces.ay[k], forces.az[k]};
            }
        });
        addHaloAccelerations();
        return;
    }

    std::vector<PointMass> sources;
    for (const Body& b : bodies) {
        if (b.affectsGravity) sources.push_back({b.position.x, b.position.y, b.position.z, g * b.mass});
    }
    const int count = static_cast<int>(bodies.size());
    // Waking the threads costs more than a small sum does.
    const bool parallel = count > 64 && sources.size() * bodies.size() > 40000;
    const auto sumBlock = [&](int first, int last) {
        ForceBlock forces;
        forces.count = last - first;
        for (int k = 0; k < forces.count; ++k) {
            forces.x[k] = bodies[static_cast<std::size_t>(first + k)].position.x;
            forces.y[k] = bodies[static_cast<std::size_t>(first + k)].position.y;
            forces.z[k] = bodies[static_cast<std::size_t>(first + k)].position.z;
        }
        forces.Add(sources.data(), sources.size(), softeningLength);
        for (int k = 0; k < forces.count; ++k) bodies[static_cast<std::size_t>(first + k)].acceleration = {forces.ax[k], forces.ay[k], forces.az[k]};
    };
    ParallelFor((count + ForceBlock::kSize - 1) / ForceBlock::kSize, 1, parallel ? maxThreads : 1, [&](int firstBlock, int lastBlock) {
        for (int i = firstBlock; i < lastBlock; ++i) sumBlock(i * ForceBlock::kSize, std::min((i + 1) * ForceBlock::kSize, count));
    });
    addHaloAccelerations();
}

// Halos are few, so each is summed directly. A carrier moves with the mass-weighted mean of the pulls on
// its core and on its halo, which keeps total momentum constant.
void PhysicsWorld::addHaloAccelerations() {
    const double g = G * gravityScale;
    const auto pull = [g](const glm::dvec3& delta, double mass, double radiusSq) {
        const double distSq = glm::dot(delta, delta) + radiusSq;
        return distSq > 0.0 ? g * mass / (distSq * std::sqrt(distSq)) * delta : glm::dvec3(0.0);
    };
    std::vector<std::size_t> carriers;
    for (std::size_t i = 0; i < bodies.size(); ++i) {
        if (bodies[i].haloMass > 0.0) carriers.push_back(i);
    }
    if (carriers.empty()) return;

    const double softeningSq = softeningLength * softeningLength;
    std::vector<glm::dvec3> onHalo(carriers.size(), glm::dvec3(0.0));
    for (std::size_t k = 0; k < carriers.size(); ++k) {
        const Body carrier = bodies[carriers[k]];
        const double radiusSq = carrier.haloRadius * carrier.haloRadius + softeningSq;
        for (std::size_t i = 0; i < bodies.size(); ++i) {
            if (i == carriers[k]) continue;
            Body& other = bodies[i];
            const glm::dvec3 delta = carrier.position - other.position;
            if (carrier.affectsGravity) other.acceleration += pull(delta, carrier.haloMass, radiusSq);
            if (!other.affectsGravity) continue;
            onHalo[k] -= pull(delta, other.mass, radiusSq) +
                         pull(delta, other.haloMass, radiusSq + other.haloRadius * other.haloRadius);
        }
    }
    for (std::size_t k = 0; k < carriers.size(); ++k) {
        Body& b = bodies[carriers[k]];
        b.acceleration = (b.mass * b.acceleration + b.haloMass * onHalo[k]) / InertialMass(b);
    }
}

double PhysicsWorld::ComputeTotalKineticEnergy() const {
    double total = 0.0;
    for (const Body& b : bodies) total += 0.5 * InertialMass(b) * glm::dot(b.velocity, b.velocity);
    return total;
}

double PhysicsWorld::ComputeTotalPotentialEnergy() const {
    const double softeningSq = softeningLength * softeningLength;
    double total = 0.0;
    for (std::size_t i = 0; i < bodies.size(); ++i) {
        for (std::size_t j = i + 1; j < bodies.size(); ++j) {
            // Two test particles do not interact, so they share no potential energy.
            if (!bodies[i].affectsGravity && !bodies[j].affectsGravity) continue;
            const glm::dvec3 delta = bodies[j].position - bodies[i].position;
            const double distSq = glm::dot(delta, delta) + softeningSq;
            if (distSq == 0.0) continue;  // matches ComputeAccelerations
            total -= G * gravityScale * bodies[i].mass * bodies[j].mass / std::sqrt(distSq);
            const Body &a = bodies[i], &b = bodies[j];
            if (a.haloMass > 0.0 || b.haloMass > 0.0) {  // core with halo, both ways round, and halo with halo
                const double aSq = a.haloRadius * a.haloRadius, bSq = b.haloRadius * b.haloRadius;
                total -= G * gravityScale * (a.haloMass * b.mass / std::sqrt(distSq + aSq) +
                                             a.mass * b.haloMass / std::sqrt(distSq + bSq) +
                                             a.haloMass * b.haloMass / std::sqrt(distSq + aSq + bSq));
            }
        }
    }
    return total;
}

double PhysicsWorld::ComputeTotalEnergy() const {
    return ComputeTotalKineticEnergy() + ComputeTotalPotentialEnergy();
}

glm::dvec3 PhysicsWorld::ComputeTotalMomentum() const {
    glm::dvec3 total{0.0, 0.0, 0.0};
    for (const Body& b : bodies) total += InertialMass(b) * b.velocity;
    return total;
}

glm::dvec3 PhysicsWorld::ComputeTotalAngularMomentum() const {
    glm::dvec3 total(0.0);
    for (const Body& b : bodies) total += InertialMass(b) * glm::cross(b.position, b.velocity);
    return total;
}

glm::dvec3 PhysicsWorld::ComputeCenterOfMass() const {
    glm::dvec3 weighted{0.0, 0.0, 0.0};
    double totalMass = 0.0;
    for (const Body& b : bodies) {
        weighted += InertialMass(b) * b.position;
        totalMass += InertialMass(b);
    }
    return totalMass > 0.0 ? weighted / totalMass : glm::dvec3{0.0, 0.0, 0.0};
}

}
