#include "astronomy/StructureGenerator.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <glm/geometric.hpp>
#include <limits>
#include <numeric>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "astronomy/ObjectCatalog.hpp"
#include "astronomy/OrbitalMechanics.hpp"
#include "astronomy/Random.hpp"
#include "physics/Constants.hpp"
#include "physics/Vectors.hpp"

namespace gravity {
namespace {

constexpr double kParsec = 3.0857e16;  // m

// Bodies being prepared around their own centre, with one entry in `visuals` for each.
struct Cloud {
    std::vector<Body> bodies;
    std::vector<CelestialVisuals> visuals;
};

// A dot that stands for many stars or galaxies, so it passes through everything.
void addParticle(Cloud& cloud, glm::dvec3 position, double solarMasses, double temperatureK, float glow, const char* name) {
    Body b;
    b.position = position;
    b.mass = solarMasses * SOLAR_MASS;
    b.density = 1408.0;
    b.radius = ComputeRadiusFromMassDensity(b.mass, b.density);
    b.collides = false;
    CelestialVisuals v;
    v.name = name;
    v.modelingKind = ModelingKind::Approximate;
    v.temperatureK = temperatureK;
    v.color = BlackbodyColor(temperatureK);
    v.glowIntensity = glow;
    v.isParticle = true;
    cloud.bodies.push_back(b);
    cloud.visuals.push_back(v);
}

void addCentralHole(Cloud& cloud, double solarMasses, bool prominent) {
    ObjectPreset hole = *ObjectCatalog::Find("Sagittarius A*");
    hole.name = "Central black hole";
    hole.modelPath.clear();  // its disc would hide the galaxy's core
    hole.densityKgM3 *= std::pow(hole.massKg / (solarMasses * SOLAR_MASS), 2);  // keeps it the size of its horizon
    hole.massKg = solarMasses * SOLAR_MASS;
    cloud.bodies.push_back(ObjectCatalog::MakeBody(hole));
    cloud.visuals.push_back(ObjectCatalog::MakeVisuals(hole, 0));
    cloud.visuals.back().isParticle = !prominent;
}

PhysicsWorld alone(const Cloud& cloud, double softening) {
    PhysicsWorld world;
    world.bodies = cloud.bodies;
    world.softeningLength = softening;
    return world;
}

// Random velocities, faster where the pull is deeper, scaled so that 2K + U = 0.
void virialize(Cloud& cloud, double softening, double coreRadius, Random& random) {
    for (Body& b : cloud.bodies) {
        const double depth = std::pow(1.0 + glm::dot(b.position, b.position) / (coreRadius * coreRadius), -0.25);
        glm::dvec3 v = random.Gaussian3();
        if (glm::length(v) > 2.4) v *= 2.4 / glm::length(v);  // nobody starts above escape speed
        b.velocity = depth * v;
    }
    PhysicsWorld world = alone(cloud, softening);
    ZeroSystemMomentum(world);
    const double scale = std::sqrt(-0.5 * world.ComputeTotalPotentialEnergy() / world.ComputeTotalKineticEnergy());
    for (std::size_t i = 0; i < cloud.bodies.size(); ++i) cloud.bodies[i].velocity = scale * world.bodies[i].velocity;
}

// In a Plummer sphere a share r^3 / (r^2 + a^2)^1.5 of the mass lies within r. The outermost few percent are left out.
glm::dvec3 inPlummerSphere(double coreRadius, double mostOfMass, Random& random) {
    const double r = coreRadius / std::sqrt(std::pow(random.Uniform(1.0e-6, mostOfMass), -2.0 / 3.0) - 1.0);
    return r * random.Direction();
}

glm::dvec3 inBall(double radius, Random& random) { return radius * std::cbrt(random.Uniform()) * random.Direction(); }

Cloud starCluster(int count, double coreRadius, double maxStarMass, double softening, Random& random) {
    Cloud cloud;
    for (int i = 0; i < count; ++i) {
        const double mass = std::min(0.25 * std::pow(1.0 - random.Uniform(), -1.0 / 1.35), maxStarMass);  // Salpeter
        const ObjectPreset star = ObjectCatalog::MainSequenceStar(mass);
        cloud.bodies.push_back(ObjectCatalog::MakeBody(star, inPlummerSphere(coreRadius, 0.9, random)));
        cloud.visuals.push_back(ObjectCatalog::MakeVisuals(star, 0));
        cloud.visuals.back().isParticle = true;
        cloud.visuals.back().glowIntensity = static_cast<float>(0.9 + 0.6 * std::min(mass, 4.0));
    }
    virialize(cloud, softening, coreRadius, random);
    return cloud;
}

Cloud ellipticalGalaxy(int count, double radius, double solarMasses, double softening, bool prominentHole, Random& random) {
    Cloud cloud;
    addCentralHole(cloud, 1.0e-3 * solarMasses, prominentHole);
    for (int i = 0; i < count; ++i) {
        const double root = std::sqrt(random.Uniform(0.0, 0.7));  // Hernquist profile, cut off at 5 radii
        const glm::dvec3 p = radius * root / (1.0 - root) * random.Direction();
        addParticle(cloud, {p.x, 0.85 * p.y, 0.7 * p.z}, solarMasses / count, random.Uniform(3400.0, 5200.0), 1.0f, "Old stars");
    }
    virialize(cloud, softening, radius, random);
    return cloud;
}

// Bulge, disc and logarithmic arms. Orbital speeds come from the pull each radius really feels, halo included.
Cloud spiralGalaxy(int count, double scaleLength, double solarMasses, double softening, int arms, bool halo,
                   bool prominentHole, Random& random) {
    Cloud cloud;
    addCentralHole(cloud, 1.0e-4 * solarMasses, prominentHole);
    if (halo) {
        // Heavy enough to stop the disc from breaking into clumps, and wide enough that most of the disc turns
        // at nearly the same rate, so the arms wind up slowly.
        cloud.bodies[0].haloMass = 30.0 * solarMasses * SOLAR_MASS;
        cloud.bodies[0].haloRadius = 4.0 * scaleLength;
    }
    const int bulge = count / 5;
    const double winding = 1.0 / std::tan(18.0 * PI / 180.0);  // pitch angle of the arms
    for (int i = 0; i < count; ++i) {
        if (i < bulge) {
            addParticle(cloud, inPlummerSphere(0.2 * scaleLength, 0.9, random),
                        solarMasses / count, random.Uniform(3400.0, 5000.0), 1.1f, "Bulge stars");
            continue;
        }
        double r = 0.0;
        do {  // exponential disc
            r = -scaleLength * std::log((1.0 - random.Uniform()) * (1.0 - random.Uniform()));
        } while (r < 0.3 * scaleLength || r > 5.0 * scaleLength);
        const bool inArm = random.Uniform() < 0.8;
        double angle = random.Angle();
        if (inArm) {  // trailing arms: the disc turns counterclockwise
            angle = 2.0 * PI * (i % arms) / arms - winding * std::log(r / scaleLength) + 0.22 * random.Gaussian2().x;
        }
        addParticle(cloud, {r * std::cos(angle), r * std::sin(angle), 0.05 * scaleLength * random.Gaussian2().x}, solarMasses / count,
                    inArm ? random.Uniform(7000.0, 20000.0) : random.Uniform(4000.0, 6500.0), inArm ? 1.5f : 0.8f,
                    inArm ? "Spiral arm stars" : "Disc stars");
    }

    PhysicsWorld world = alone(cloud, softening);
    world.solver = SolverType::BarnesHut;
    world.ComputeAccelerations();
    std::vector<std::size_t> order(cloud.bodies.size() - 1);
    std::iota(order.begin(), order.end(), std::size_t{1});
    std::sort(order.begin(), order.end(), [&](std::size_t a, std::size_t b) {
        return glm::length(cloud.bodies[a].position) < glm::length(cloud.bodies[b].position);
    });
    // Averaged over neighbours in radius, so clumps do not disturb the rotation.
    std::vector<double> inward(order.size() + 1, 0.0);
    for (std::size_t k = 0; k < order.size(); ++k) {
        const Body& b = world.bodies[order[k]];
        inward[k + 1] = inward[k] - glm::dot(b.acceleration, b.position) / std::max(glm::length(b.position), 1.0);
    }
    const std::size_t window = std::max<std::size_t>(order.size() / 40, 5);
    for (std::size_t k = 0; k < order.size(); ++k) {
        const std::size_t low = k > window ? k - window : 0, high = std::min(k + window, order.size());
        Body& b = cloud.bodies[order[k]];
        const double r = glm::length(b.position);
        const double speed = std::sqrt(std::max((inward[high] - inward[low]) / static_cast<double>(high - low), 0.0) * r);
        const glm::dvec3 tangent = glm::dvec3(-b.position.y, b.position.x, 0.0) / std::max(r, 1.0);
        const bool inBulge = order[k] <= static_cast<std::size_t>(bulge);
        b.velocity = inBulge ? speed * std::sqrt(1.0 / 3.0) * random.Gaussian3()
                             : speed * (tangent + 0.07 * random.Gaussian3());
    }
    return cloud;
}

void append(Cloud& to, const Cloud& from, glm::dvec3 position, glm::dvec3 velocity) {
    for (Body b : from.bodies) {
        b.position += position;
        b.velocity += velocity;
        to.bodies.push_back(b);
    }
    to.visuals.insert(to.visuals.end(), from.visuals.begin(), from.visuals.end());
}

// Leans a galaxy in a random direction.
void tumble(Cloud& cloud, Random& random) {
    const glm::dvec3 up = random.Direction(), right = Sideways(up), ahead = glm::cross(up, right);
    for (Body& b : cloud.bodies) {
        b.position = b.position.x * right + b.position.y * ahead + b.position.z * up;
        b.velocity = b.velocity.x * right + b.velocity.y * ahead + b.velocity.z * up;
    }
}

// Small galaxies that circle their shared centre too slowly to stay apart, so they fall together and merge.
Cloud galaxyGathering(int galaxies, int count, double radius, double softening, Random& random) {
    static constexpr double kGalaxySolarMasses = 2.0e10;
    struct Site { glm::dvec3 position; bool spiral; };
    std::vector<Site> sites;
    const double spacing = 1.1 * radius / std::cbrt(static_cast<double>(galaxies));
    while (sites.size() < static_cast<std::size_t>(galaxies)) {
        glm::dvec3 best(0.0);
        double bestGap = -1.0;
        for (int attempt = 0; attempt < 30 && bestGap < spacing; ++attempt) {
            const glm::dvec3 p = inBall(radius, random);
            double gap = std::numeric_limits<double>::infinity();
            for (const Site& s : sites) gap = std::min(gap, glm::length(p - s.position));
            if (gap > bestGap) {
                best = p;
                bestGap = gap;
            }
        }
        sites.push_back({best, random.Uniform() < 0.65});
    }
    const auto massOf = [](const Site& s) { return kGalaxySolarMasses * SOLAR_MASS * (s.spiral ? 7.75 : 3.0); };
    Cloud all;
    for (const Site& site : sites) {
        const double size = radius * random.Uniform(0.03, 0.045) * (galaxies > 5 ? 0.7 : 1.0);
        const int share = count / galaxies;
        Cloud galaxy = site.spiral
            ? spiralGalaxy(share, size, 0.25 * kGalaxySolarMasses, softening, 2, true, false, random)
            : ellipticalGalaxy(share, size, 3.0 * kGalaxySolarMasses, softening, false, random);
        tumble(galaxy, random);
        double inside = massOf(site);
        for (const Site& other : sites) {
            if (glm::length(other.position) < glm::length(site.position)) inside += massOf(other);
        }
        const double r = std::max(glm::length(site.position), 0.1 * radius);
        const double speed = 0.6 * std::sqrt(G * inside / r);
        append(all, galaxy, site.position,
               speed * (glm::dvec3(-site.position.y, site.position.x, 0.0) / r + 0.3 * random.Gaussian3()));
    }
    return all;
}

// Galaxies between the cells of a Voronoi diagram, whose centres are the middles of the voids: few on the walls between
// two of them, most on the threads where three meet.
Cloud cosmicWeb(int count, int voids, double radius, double clumping, Random& random) {
    std::vector<glm::dvec3> centres;
    for (int i = 0; i < voids; ++i) {  // the best of several tries keeps voids from bunching up
        glm::dvec3 best(0.0);
        double bestGap = -1.0;
        for (int attempt = 0; attempt < 12; ++attempt) {
            const glm::dvec3 p = 1.4 * radius * glm::dvec3(random.Uniform(-1.0, 1.0), random.Uniform(-1.0, 1.0), random.Uniform(-1.0, 1.0));
            double gap = std::numeric_limits<double>::infinity();
            for (const glm::dvec3& c : centres) gap = std::min(gap, glm::length(p - c));
            if (gap > bestGap) {
                best = p;
                bestGap = gap;
            }
        }
        centres.push_back(best);
    }
    const double cell = 1.5 * radius / std::cbrt(static_cast<double>(voids));
    // The two nearest centres, then how much further away the third is.
    struct Nearest { std::array<glm::dvec3, 2> centre; std::array<double, 3> distance; };
    const auto nearest = [&](const glm::dvec3& p) {
        static constexpr double kFar = std::numeric_limits<double>::infinity();
        Nearest n{{}, {kFar, kFar, kFar}};
        for (const glm::dvec3& c : centres) {
            const double d = glm::length(p - c);
            if (d < n.distance[0]) n = {{c, n.centre[0]}, {d, n.distance[0], n.distance[1]}};
            else if (d < n.distance[1]) n = {{n.centre[0], c}, {n.distance[0], d, n.distance[1]}};
            else if (d < n.distance[2]) n.distance[2] = d;
        }
        return n;
    };
    const auto onRidge = [&] {
        for (;;) {
            glm::dvec3 p = inBall(radius, random);
            Nearest n = nearest(p);
            for (int i = 0; i < 6; ++i) {  // step away from the void until two centres are equally far
                p += 0.5 * (n.distance[1] - n.distance[0]) * (p - n.centre[0]) / std::max(n.distance[0], 1.0);
                n = nearest(p);
            }
            // On a thread three voids are equally far.
            const double toThread = (n.distance[2] - n.distance[0]) / cell;
            if (glm::length(p) < 1.05 * radius && random.Uniform() < 0.03 + std::exp(-clumping * toThread)) return p;
        }
    };

    Cloud cloud;
    for (int i = 0; i < count; ++i) {
        const bool inVoid = random.Uniform() < 0.03;
        const glm::dvec3 p = inVoid ? inBall(radius, random)
                                    : onRidge() + 0.04 * cell * random.Gaussian3();
        const double mass = 5.0e12 * std::pow(10.0, random.Uniform(0.0, 0.9));
        addParticle(cloud, p, mass, random.Uniform(3800.0, 11000.0), inVoid ? 0.7f : 1.2f, "Galaxies");
    }
    const ObjectPreset nebula = *ObjectCatalog::Find("Orion-style Nebula");
    for (int i = 0; i < std::min(3 * voids, 90); ++i) {
        Body gas = ObjectCatalog::MakeBody(nebula, onRidge());
        gas.radius = 0.45 * cell;
        gas.density = 3.0 * gas.mass / (4.0 * PI * gas.radius * gas.radius * gas.radius);
        cloud.bodies.push_back(gas);
        cloud.visuals.push_back(ObjectCatalog::MakeVisuals(nebula, 0));
        cloud.visuals.back().name = "Filament gas";
        cloud.visuals.back().color = {0.45f, 0.3f, 0.9f, 0.16f};
    }
    return cloud;
}

}

void GenerateStructure(StructurePresetType type, const StructureGenParams& params, PhysicsWorld& world,
                       VisualsMap& visuals) {
    if (!(params.scaleMultiplier > 0.0)) throw std::invalid_argument("scaleMultiplier must be positive");
    Random random(params.seed);
    const int count = std::clamp(params.bodyCount, 50, 20000), arms = std::clamp(params.spiralArms, 1, 8);
    const double pc = kParsec * params.scaleMultiplier, kpc = 1.0e3 * pc, mpc = 1.0e6 * pc;
    const int seed = static_cast<int>(params.seed % 1000);
    Cloud cloud;
    double softening = 0.0;
    switch (type) {
        case StructurePresetType::OpenCluster:
            cloud = starCluster(count, 2.0 * pc, 8.0, softening = 0.05 * pc, random);
            break;
        case StructurePresetType::GlobularCluster:  // old, so its heavy stars are gone
            cloud = starCluster(count, 1.5 * pc, 0.9, softening = 0.05 * pc, random);
            break;
        case StructurePresetType::SpiralGalaxy:
            cloud = spiralGalaxy(count, 3.0 * kpc, 1.0e10, softening = 0.4 * kpc, arms, params.includeDarkMatterHalo, true, random);
            break;
        case StructurePresetType::EllipticalGalaxy:
            cloud = ellipticalGalaxy(count, 3.0 * kpc, 1.0e11, softening = 0.3 * kpc, true, random);
            break;
        case StructurePresetType::GalaxyGroup:
            cloud = galaxyGathering(3 + seed % 3, count, 60.0 * kpc, softening = 0.4 * kpc, random);
            break;
        case StructurePresetType::GalaxyCluster:
            cloud = galaxyGathering(6 + seed % 7, count, 120.0 * kpc, softening = 0.5 * kpc, random);
            break;
        case StructurePresetType::Supercluster:
            cloud = cosmicWeb(count, 24, 30.0 * mpc, 12.0, random);
            softening = 0.3 * mpc;
            break;
        case StructurePresetType::CosmicWeb:
            cloud = cosmicWeb(count, 110, 80.0 * mpc, 12.0, random);
            softening = 0.5 * mpc;
            break;
    }

    world.softeningLength = softening;
    for (std::size_t i = 0; i < cloud.bodies.size(); ++i) {
        cloud.bodies[i].position += params.origin;
        const uint64_t id = world.AddBody(cloud.bodies[i]);
        cloud.visuals[i].bodyId = id;
        visuals[id] = cloud.visuals[i];
    }
    ZeroSystemMomentum(world);
}

}
