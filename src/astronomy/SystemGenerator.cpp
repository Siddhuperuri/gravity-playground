#include "astronomy/SystemGenerator.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <glm/common.hpp>
#include <glm/geometric.hpp>
#include <glm/vec4.hpp>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "astronomy/ObjectCatalog.hpp"
#include "astronomy/OrbitalMechanics.hpp"
#include "astronomy/Random.hpp"
#include "physics/Constants.hpp"
#include "physics/Integrator.hpp"

namespace gravity {
namespace {

constexpr double kDegrees = PI / 180.0;
const OrbitState kAtRest{glm::dvec3(0.0), glm::dvec3(0.0)};

// How an orbit is tilted against the xy plane, in degrees. The node is where it rises through the plane.
struct Tilt { double inclination = 0.0, node = 0.0; };

struct Builder {
    const SystemGenParams& params;
    PhysicsWorld& world;
    VisualsMap& visuals;
    Random random;

    // Returned by value, because the next AddBody would invalidate a reference.
    Body add(const ObjectPreset& preset, const OrbitState& state) {
        const uint64_t id = world.AddBody(ObjectCatalog::MakeBody(preset, state.position, state.velocity));
        visuals[id] = ObjectCatalog::MakeVisuals(preset, id);
        return world.bodies.back();
    }
    // An elliptical orbit around a body that is already there. The axis is scaled here.
    Body orbit(const ObjectPreset& preset, const Body& primary, double axis, double eccentricity = 0.0,
               double periapsisAngle = 0.0, double meanAnomaly = 0.0, Tilt tilt = {}) {
        const double mu = G * world.gravityScale * (primary.mass + (preset.affectsGravity ? preset.massKg : 0.0));
        OrbitState s = StateOnOrbit(mu, axis * params.scaleMultiplier, eccentricity, periapsisAngle, meanAnomaly,
                                    tilt.inclination * kDegrees, tilt.node * kDegrees);
        s.position += primary.position;
        s.velocity += primary.velocity;
        const Body body = add(preset, s);
        visuals[body.id].parentId = primary.id;  // 0 for a stand-in
        return body;
    }
    // Two bodies on circular orbits around their shared centre of mass at `centre`.
    void pair(const ObjectPreset& first, const ObjectPreset& second, double distance, const OrbitState& centre = kAtRest, Tilt tilt = {}, double longitude = 0.0) {
        const double d = distance * params.scaleMultiplier, total = first.massKg + second.massKg;
        const OrbitState apart = StateOnOrbit(G * world.gravityScale * total, d, 0.0, 0.0, longitude, tilt.inclination * kDegrees, tilt.node * kDegrees);
        const double share1 = second.massKg / total, share2 = first.massKg / total;
        add(first, {centre.position - share1 * apart.position, centre.velocity - share1 * apart.velocity});
        add(second, {centre.position + share2 * apart.position, centre.velocity + share2 * apart.velocity});
    }
};

ObjectPreset catalog(const char* name) {
    const ObjectPreset* preset = ObjectCatalog::Find(name);
    if (!preset) throw std::runtime_error(std::string("Unknown preset ") + name);
    return *preset;
}

ObjectPreset named(ObjectPreset preset, std::string name) {
    preset.name = std::move(name);
    return preset;
}

// Planes of small bodies scatter around that of the planets, most of them only a little.
Tilt scattered(Random& random, double typicalDeg) { return {typicalDeg * glm::length(random.Gaussian2()), 360.0 * random.Uniform()}; }

// A small rock that feels gravity but exerts none, so hundreds of them stay cheap.
ObjectPreset tracerAsteroid(Random& random, const char* name) {
    ObjectPreset rock = catalog("Bennu");
    rock.name = name;
    rock.modelingKind = ModelingKind::Approximate;
    rock.massKg = std::pow(10.0, random.Uniform(11.0, 13.0));
    rock.densityKgM3 = random.Uniform(1500.0, 3500.0);
    const float shade = static_cast<float>(random.Uniform(0.45, 0.75));
    rock.color = {shade, 0.93f * shade, 0.85f * shade, 1.0f};
    rock.modelPath.clear();
    rock.affectsGravity = false;
    return rock;
}

// Ecliptic longitude of the Moon in degrees, to about half a degree: its mean motion and the largest corrections.
double moonLongitude(double days) {
    const double fromPerigee = (134.963 + 13.064993 * days) * kDegrees, fromSun = (297.850 + 12.190749 * days) * kDegrees;
    const double earthAnomaly = (357.529 + 0.985600 * days) * kDegrees;
    return 218.316 + 13.176358 * days + 6.289 * std::sin(fromPerigee) + 1.274 * std::sin(2.0 * fromSun - fromPerigee) +
           0.658 * std::sin(2.0 * fromSun) + 0.214 * std::sin(2.0 * fromPerigee) - 0.186 * std::sin(earthAnomaly);
}

void solarSystem(Builder& b) {
    const double days = b.params.daysSinceJ2000, centuries = days / 36525.0;
    const Body sun = b.add(catalog("Sun"), kAtRest);
    // JPL mean elements for J2000: axis in AU, eccentricity, mean longitude and longitude of perihelion in degrees.
    // Then the tilt against the Earth's orbit, and how much the first four change per century.
    const struct { const char* name; double axisAu, eccentricity, longitude, perihelion; Tilt tilt; double axisRate, eccentricityRate, longitudeRate, perihelionRate; } planets[] = {
        {"Mercury", 0.38709927, 0.20563593, 252.25032350, 77.45779628, {7.005, 48.331}, 3.7e-7, 1.906e-5, 149472.67411175, 0.16047689},
        {"Venus", 0.72333566, 0.00677672, 181.97909950, 131.60246718, {3.395, 76.680}, 3.90e-6, -4.107e-5, 58517.81538729, 0.00268329},
        {"Earth", 1.00000261, 0.01671123, 100.46457166, 102.93768193, {}, 5.62e-6, -4.392e-5, 35999.37244981, 0.32327364},
        {"Mars", 1.52371034, 0.09339410, -4.55343205, -23.94362959, {1.850, 49.560}, 1.847e-5, 7.882e-5, 19140.30268499, 0.44441088},
        {"Jupiter", 5.20288700, 0.04838624, 34.39644051, 14.72847983, {1.304, 100.474}, -1.1607e-4, -1.3253e-4, 3034.74612775, 0.21252668},
        {"Saturn", 9.53667594, 0.05386179, 49.95424423, 92.59887831, {2.486, 113.662}, -1.25060e-3, -5.0991e-4, 1222.49362201, -0.41897216},
        {"Uranus", 19.18916464, 0.04725744, 313.23810451, 170.95427630, {0.773, 74.017}, -1.96176e-3, -4.397e-5, 428.48202785, 0.40805281},
        {"Neptune", 30.06992276, 0.00859048, -55.12002969, 44.96476227, {1.770, 131.784}, 2.6291e-4, 5.105e-5, 218.45945325, -0.32241464}};
    for (auto p : planets) {
        p.axisAu += centuries * p.axisRate;
        p.eccentricity += centuries * p.eccentricityRate;
        p.longitude += centuries * p.longitudeRate;
        p.perihelion += centuries * p.perihelionRate;
        const double anomaly = (p.longitude - p.perihelion) * kDegrees;
        if (std::string(p.name) != "Earth") {
            b.orbit(catalog(p.name), sun, p.axisAu * AU, p.eccentricity, p.perihelion * kDegrees, anomaly, p.tilt);
            continue;
        }
        // These elements describe the shared centre of the Earth and the Moon. The Moon's own orbit is not
        // stretched, or the Sun would pull it away.
        const ObjectPreset earth = catalog("Earth"), moon = catalog("Moon");
        const double mu = G * b.world.gravityScale * (sun.mass + earth.massKg + moon.massKg);
        const OrbitState centre = StateOnOrbit(mu, p.axisAu * AU * b.params.scaleMultiplier, p.eccentricity,
                                               p.perihelion * kDegrees, anomaly);
        b.pair(earth, moon, 3.844e8 / b.params.scaleMultiplier, centre, {5.145, 125.08 - 0.0529538 * days}, moonLongitude(days) * kDegrees);
        const uint64_t moonId = b.world.bodies.back().id, earthId = b.world.bodies[b.world.bodies.size() - 2].id;
        b.visuals[earthId].parentId = sun.id;
        b.visuals[moonId].parentId = earthId;
    }
    if (!b.params.includeAsteroidBelt) return;

    const auto small = [&](const char* name, double axisAu, double eccentricity, double perihelion, Tilt tilt) {
        b.orbit(catalog(name), sun, axisAu * AU, eccentricity, perihelion * kDegrees, b.random.Angle(), tilt);
    };
    small("Vesta", 2.3615, 0.0887, 254.9, {7.14, 103.8});
    small("Bennu", 1.1264, 0.2037, 68.3, {6.03, 2.1});
    small("Comet 67P", 3.4630, 0.6410, 62.9, {7.04, 50.1});
    for (int i = 0; i < 200; ++i) {
        const Body rock = b.orbit(tracerAsteroid(b.random, "Asteroid"), sun, b.random.Uniform(2.1, 3.3) * AU,
                                  b.random.Uniform(0.0, 0.15), b.random.Angle(), b.random.Angle(), scattered(b.random, 5.0));
        b.visuals[rock.id].isParticle = true;
    }
}

void exoplanetSystem(Builder& b) {
    const double starMass = b.random.Uniform(0.6, 1.3);
    const Body star = b.add(named(ObjectCatalog::MainSequenceStar(starMass), "Host star"), kAtRest);
    const int count = std::clamp(b.params.bodyCount, 1, 12), rocky = (count + 1) / 2;

    std::vector<ObjectPreset> planets;
    std::vector<double> axes;
    for (int i = 0; i < count; ++i) {
        const bool isRocky = i < rocky, isGas = !isRocky && i < rocky + (count - rocky + 1) / 2;
        ObjectPreset p = catalog(isRocky ? "Earth" : isGas ? "Jupiter" : "Neptune");
        p.name = std::string("Planet ") + static_cast<char>('b' + i);  // exoplanets are lettered from b
        p.modelingKind = ModelingKind::Approximate;
        p.massKg *= isRocky ? b.random.Uniform(0.4, 4.0) : b.random.Uniform(0.4, 1.8);
        p.densityKgM3 *= b.random.Uniform(0.8, 1.15);
        const float tint = static_cast<float>(b.random.Uniform(0.0, 1.0));
        if (isRocky) p.color = {0.9f - 0.6f * tint, 0.6f, 0.35f + 0.55f * tint, 1.0f};
        p.modelPath.clear();
        double ratio = b.random.Uniform(1.35, 1.65);
        if (i > 0) {
            // Neighbours stay at least 10 mutual Hill radii apart, which keeps them from ever meeting.
            const double q = 5.0 * std::cbrt((planets.back().massKg + p.massKg) / (3.0 * star.mass));
            ratio = std::max(ratio, (1.0 + q) / (1.0 - q));
        }
        axes.push_back(i == 0 ? 1.0 : axes.back() * ratio);
        planets.push_back(p);
    }
    // The middle rocky planet goes to the centre of the habitable zone.
    const double habitable = 1.2 * AU * std::sqrt(std::pow(starMass, 3.5));
    const double scale = habitable / axes[static_cast<std::size_t>(rocky / 2)];
    for (std::size_t i = 0; i < planets.size(); ++i) {
        b.orbit(planets[i], star, axes[i] * scale, b.random.Uniform(0.0, 0.02), b.random.Angle(), b.random.Angle(), scattered(b.random, 1.0));
    }
}

void binaryStar(Builder& b) {
    const double ratio = std::clamp(b.params.massRatio, 0.01, 1.0), distance = 0.5 * AU;
    const ObjectPreset first = named(ObjectCatalog::MainSequenceStar(1.1), "Star A");
    const ObjectPreset second = named(ObjectCatalog::MainSequenceStar(1.1 * ratio), "Star B");
    b.pair(first, second, distance);
    if (!b.params.includeCircumbinaryPlanet) return;
    Body both;  // stands in for the two stars
    both.mass = first.massKg + second.massKg;
    ObjectPreset planet = named(catalog("Saturn"), "Circumbinary planet");
    planet.modelingKind = ModelingKind::Approximate;
    b.orbit(planet, both, 5.0 * distance);  // inside about 3 separations no orbit is stable
}

void tripleStar(Builder& b) {
    const ObjectPreset a = named(ObjectCatalog::MainSequenceStar(1.1), "Star A");
    const ObjectPreset c = named(ObjectCatalog::MainSequenceStar(0.9), "Star B");
    b.pair(a, c, 0.4 * AU);
    Body both;
    both.mass = a.massKg + c.massKg;
    b.orbit(named(ObjectCatalog::MainSequenceStar(0.6), "Star C"), both, 5.0 * AU);
}

// Chenciner and Montgomery's solution, in units where G, the masses and the length scale are 1.
void figureEight(Builder& b) {
    ObjectPreset star = catalog("Sun");
    star.modelingKind = ModelingKind::Approximate;
    const double length = AU * b.params.scaleMultiplier;
    const double speed = std::sqrt(G * b.world.gravityScale * star.massKg / length);
    const glm::dvec3 position(0.97000435669734, -0.24308753153583, 0.0), velocity(-0.93240737144104, -0.86473146092102, 0.0);
    b.add(named(star, "Star A"), {length * position, -0.5 * speed * velocity});
    b.add(named(star, "Star B"), {-length * position, -0.5 * speed * velocity});
    b.add(named(star, "Star C"), {glm::dvec3(0.0), speed * velocity});
}

void gasGiantMoons(Builder& b, bool isJupiter) {
    struct MoonData { const char* name; double axisKm, massKg, density; glm::vec4 color; double phaseDeg; };
    // Io, Europa and Ganymede start in their real 1:2:4 resonance, where they never all line up.
    static const std::vector<MoonData> jupiter = {
        {"Io", 421800.0, 8.932e22, 3528.0, {0.95f, 0.85f, 0.45f, 1.0f}, 0.0},
        {"Europa", 671100.0, 4.800e22, 3013.0, {0.85f, 0.8f, 0.72f, 1.0f}, 0.0},
        {"Ganymede", 1070400.0, 1.4819e23, 1936.0, {0.65f, 0.6f, 0.55f, 1.0f}, 90.0},
        {"Callisto", 1882700.0, 1.0759e23, 1834.0, {0.5f, 0.45f, 0.42f, 1.0f}, 200.0}};
    static const std::vector<MoonData> saturn = {
        {"Enceladus", 237950.0, 1.080e20, 1610.0, {0.95f, 0.97f, 1.0f, 1.0f}, 0.0},
        {"Tethys", 294619.0, 6.175e20, 984.0, {0.85f, 0.85f, 0.85f, 1.0f}, 140.0},
        {"Dione", 377396.0, 1.095e21, 1478.0, {0.8f, 0.8f, 0.82f, 1.0f}, 0.0},
        {"Rhea", 527108.0, 2.307e21, 1236.0, {0.75f, 0.74f, 0.72f, 1.0f}, 250.0},
        {"Titan", 1221870.0, 1.3452e23, 1880.0, {0.95f, 0.7f, 0.3f, 1.0f}, 80.0}};
    const std::vector<MoonData>& moons = isJupiter ? jupiter : saturn;
    const Body planet = b.add(catalog(isJupiter ? "Jupiter" : "Saturn"), kAtRest);
    const Tilt equator{b.visuals[planet.id].axialTiltDeg, b.visuals[planet.id].poleAzimuthDeg};  // moons circle over it, like the rings
    const std::size_t count = static_cast<std::size_t>(std::clamp(b.params.bodyCount, 1, static_cast<int>(moons.size())));
    for (std::size_t i = 0; i < count; ++i) {
        const MoonData& m = moons[i];
        ObjectPreset moon = named(catalog("Moon"), m.name);
        moon.massKg = m.massKg;
        moon.densityKgM3 = m.density;
        moon.color = m.color;
        moon.modelPath.clear();
        b.orbit(moon, planet, m.axisKm * 1000.0, 0.0, 0.0, m.phaseDeg * kDegrees, equator);
    }
}

void rocks(Builder& b, const Body& star, const char* name, int count, double minAu, double maxAu, double maxEccentricity, double typicalTiltDeg,
           const std::vector<double>& gapsAu = {}) {
    for (int i = 0; i < count; ++i) {
        double axis = 0.0;
        do axis = b.random.Uniform(minAu, maxAu);
        while (std::any_of(gapsAu.begin(), gapsAu.end(), [axis](double gap) { return std::abs(axis - gap) < 0.03; }));
        const Body rock = b.orbit(tracerAsteroid(b.random, name), star, axis * AU, b.random.Uniform(0.0, maxEccentricity),
                                  b.random.Angle(), b.random.Angle(), scattered(b.random, typicalTiltDeg));
        b.visuals[rock.id].isParticle = true;
    }
}

void asteroidBelt(Builder& b) {
    const Body sun = b.add(catalog("Sun"), kAtRest);
    b.orbit(catalog("Mars"), sun, 1.5237 * AU, 0.0934, -23.9 * kDegrees, 0.3, {1.850, 49.560});
    b.orbit(catalog("Jupiter"), sun, 5.2029 * AU, 0.0484, 14.7 * kDegrees, 0.3, {1.304, 100.474});
    b.orbit(catalog("Ceres"), sun, 2.7660 * AU, 0.0786, 153.9 * kDegrees, b.random.Angle(), {10.59, 80.3});
    b.orbit(catalog("Vesta"), sun, 2.3615 * AU, 0.0887, 254.9 * kDegrees, b.random.Angle(), {7.14, 103.8});
    // The Kirkwood gaps, which Jupiter has emptied: 3, 5/2, 7/3 and 2 orbits for each of Jupiter's.
    rocks(b, sun, "Asteroid", 1500, 2.1, 3.3, 0.15, 5.0, {2.502, 2.825, 2.958, 3.279});
}

void kuiperBelt(Builder& b) {
    const Body sun = b.add(catalog("Sun"), kAtRest);
    b.orbit(catalog("Jupiter"), sun, 5.2029 * AU, 0.0484, 14.7 * kDegrees, 0.3, {1.304, 100.474});
    b.orbit(catalog("Saturn"), sun, 9.5367 * AU, 0.0539, 92.6 * kDegrees, 5.5, {2.486, 113.662});
    b.orbit(catalog("Uranus"), sun, 19.189 * AU, 0.0473, 171.0 * kDegrees, 2.5, {0.773, 74.017});
    b.orbit(catalog("Neptune"), sun, 30.070 * AU, 0.0086, 45.0 * kDegrees, 4.5, {1.770, 131.784});
    b.orbit(catalog("Pluto"), sun, 39.482 * AU, 0.2488, 224.1 * kDegrees, 14.5 * kDegrees, {17.14, 110.3});
    rocks(b, sun, "Kuiper belt object", 1300, 42.0, 47.5, 0.08, 2.5);
}

// Comets on orbits in every direction, so together they make a shell.
void oortCloud(Builder& b) {
    const Body sun = b.add(catalog("Sun"), kAtRest);
    for (int i = 0; i < 2000; i += 2) {
        const double r = 2000.0 * std::pow(50.0, b.random.Uniform());
        ObjectPreset comet = tracerAsteroid(b.random, "Oort cloud comet");
        comet.color = {0.62f, 0.78f, 0.95f, 1.0f};
        const Tilt tilt{std::acos(b.random.Uniform(-1.0, 1.0)) / kDegrees, 360.0 * b.random.Uniform()};
        const Body one = b.orbit(comet, sun, r * AU, b.random.Uniform(0.0, 0.3), b.random.Angle(), b.random.Angle(), tilt);
        // Each has a twin on the opposite side. Comets pull on nothing here, so nothing else would balance their momentum.
        const uint64_t twin = b.add(comet, {-one.position, -one.velocity}).id;
        b.visuals[one.id].isParticle = b.visuals[twin].isParticle = true;
        b.visuals[twin].parentId = sun.id;
    }
}

struct CustomPlanet { double axisAu, eccentricity, massKg; };
struct CustomPlan {
    std::vector<ObjectPreset> stars;
    double pairDistance = 0.0;  // m
    double thirdDistance = 0.0;
    std::vector<CustomPlanet> planets;  // from the inside out
};

CustomPlan planCustom(const CustomSystemParams& p, Random& random) {
    CustomPlan plan;
    const double first = random.Uniform(0.8, 1.3);
    const double masses[] = {first, first * random.Uniform(0.6, 1.0), first * random.Uniform(0.3, 0.6)};
    for (int i = 0; i < p.stars; ++i) {
        plan.stars.push_back(named(ObjectCatalog::MainSequenceStar(masses[i]), std::string("Star ") + static_cast<char>('A' + i)));
    }
    if (p.stars > 1) {
        const double radii = 7.0e8 * (std::pow(masses[0], 0.8) + std::pow(masses[1], 0.8));
        plan.pairDistance = std::max(p.minDistanceAu * (1.0 - p.maxEccentricity) * AU / 5.0, 3.0 * radii);
        plan.thirdDistance = 6.0 * p.maxDistanceAu * (1.0 + p.maxEccentricity) * AU;
    }
    const double ratio = p.maxDistanceAu / p.minDistanceAu;
    for (int i = 0; i < p.planets; ++i) {
        // Even steps in the logarithm of the distance, as real systems roughly have, a little off to look natural.
        const double wobble = i > 0 && i < p.planets - 1 ? random.Uniform(-0.08, 0.08) : 0.0;
        const double at = p.planets > 1 ? (i + wobble) / (p.planets - 1) : 0.5;
        const double mass = p.minMassEarths * std::pow(p.maxMassEarths / p.minMassEarths, random.Uniform());
        plan.planets.push_back({p.minDistanceAu * std::pow(ratio, at), random.Uniform(p.minEccentricity, p.maxEccentricity), mass * EARTH_MASS});
    }
    return plan;
}

void customSystem(Builder& b) {
    const CustomSystemParams p = Sanitized(b.params.custom);
    const CustomPlan plan = planCustom(p, b.random);
    Body centre;  // stands in for one or two stars
    if (p.stars == 1) {
        centre = b.add(plan.stars[0], kAtRest);
    } else {
        b.pair(plan.stars[0], plan.stars[1], plan.pairDistance);
        centre.mass = plan.stars[0].massKg + plan.stars[1].massKg;
    }

    double inside = centre.mass;
    for (std::size_t i = 0; i < plan.planets.size(); ++i) {
        const CustomPlanet& q = plan.planets[i];
        const double earths = q.massKg / EARTH_MASS;
        ObjectPreset preset = named(catalog(earths < 3.0 ? "Earth" : earths < 50.0 ? "Neptune" : "Jupiter"), "Planet " + std::to_string(i + 1));
        preset.modelingKind = ModelingKind::Approximate;
        preset.massKg = q.massKg;
        preset.modelPath.clear();
        const float tint = static_cast<float>(b.random.Uniform());
        if (earths < 3.0) preset.color = {0.9f - 0.6f * tint, 0.6f, 0.35f + 0.55f * tint, 1.0f};
        else preset.color = glm::mix(preset.color, glm::vec4(0.9f, 0.75f, 0.6f, 1.0f), 0.6f * tint);
        const Tilt tilt{b.random.Uniform(0.0, p.maxInclinationDeg), 360.0 * b.random.Uniform()};
        Body planet = b.orbit(preset, centre, q.axisAu * AU, q.eccentricity, b.random.Angle(), b.random.Angle(), tilt);
        const double speed = p.speedScale * (1.0 + p.speedVariation * b.random.Uniform(-1.0, 1.0));
        planet.velocity *= speed;  // the star is at rest
        b.world.bodies.back().velocity = planet.velocity;
        inside += q.massKg;

        // Moons stay well inside the region where the planet's pull wins, also when it is closest to the star.
        const double hill = q.axisAu * AU * (1.0 - q.eccentricity) * std::cbrt(q.massKg / (3.0 * centre.mass));
        const double nearest = std::max(0.06 * hill, 3.0 * planet.radius), farthest = 0.25 * hill;
        for (int m = 0; m < p.moonsPerPlanet && nearest < farthest; ++m) {
            ObjectPreset moon = named(catalog("Moon"), preset.name + static_cast<char>('a' + m));
            moon.modelingKind = ModelingKind::Approximate;
            moon.massKg = q.massKg * 1.0e-5 * std::pow(10.0, b.random.Uniform());
            moon.modelPath.clear();
            const double at = p.moonsPerPlanet > 1 ? static_cast<double>(m) / (p.moonsPerPlanet - 1) : 0.5;
            b.orbit(moon, planet, nearest * std::pow(farthest / nearest, at) / b.params.scaleMultiplier, 0.0, 0.0, b.random.Angle(), tilt);
        }
    }
    if (p.stars < 3) return;
    centre.mass = inside;
    b.orbit(plan.stars[2], centre, plan.thirdDistance, 0.0, 0.0, b.random.Angle());
}

void lagrangeTrojans(Builder& b) {
    const ObjectPreset star = catalog("Sun"), planet = catalog("Jupiter");
    const double distance = 5.2 * AU, d = distance * b.params.scaleMultiplier;
    b.pair(star, planet, distance);
    const glm::dvec3 starPosition = b.world.bodies[b.world.bodies.size() - 2].position;
    const double rate = std::sqrt(G * b.world.gravityScale * (star.massKg + planet.massKg) / (d * d * d));
    for (const double side : {60.0, -60.0}) {
        for (int i = 0; i < 10 * std::clamp(b.params.bodyCount, 1, 50); ++i) {
            // The planet lies along +x. The spread keeps them well inside the stable region.
            const double angle = (side + b.random.Uniform(-8.0, 8.0)) * kDegrees;
            const double r = d * b.random.Uniform(0.997, 1.003);
            const glm::dvec3 position = starPosition + r * glm::dvec3(std::cos(angle), std::sin(angle), 0.02 * b.random.Uniform(-1.0, 1.0));
            const Body rock = b.add(tracerAsteroid(b.random, side > 0.0 ? "Trojan (L4)" : "Trojan (L5)"),
                                    {position, rate * glm::dvec3(-position.y, position.x, 0.0)});
            b.visuals[rock.id].isParticle = true;
        }
    }
}

// One prototype unit is read as 100 km: that puts the Moon at its true distance, and gives the prototype's
// 1500 m/s planets a bound orbit instead of placing them inside the central body.
void legacyThreeBody(Builder& b) {
    ObjectPreset central = catalog("Sun"), planet = catalog("Earth");
    central.name = "Legacy star";
    planet.name = "Legacy planet";
    central.modelingKind = planet.modelingKind = ModelingKind::Approximate;
    central.massKg = 1.989e25;
    planet.massKg = 5.97219e22;
    central.densityKgM3 = planet.densityKgM3 = 5515.0;
    central.color = {1.0f, 0.929f, 0.176f, 1.0f};
    planet.color = {0.0f, 1.0f, 1.0f, 1.0f};
    central.modelPath.clear();
    planet.modelPath.clear();
    const double distance = 5000.0 * 1.0e5 * b.params.scaleMultiplier;
    const double speed = 1500.0 / std::sqrt(b.params.scaleMultiplier);
    b.add(central, kAtRest);
    b.add(planet, {{-distance, 0.0, 0.0}, {0.0, speed, 0.0}});
    b.add(planet, {{distance, 0.0, 0.0}, {0.0, -speed, 0.0}});
}

void compactBinary(Builder& b) {
    ObjectPreset hole = catalog("Stellar Black Hole");
    hole.modelPath.clear();  // its disc would cover the partner
    const double touching = 2.0 * SchwarzschildRadius(hole.massKg);
    b.world.softeningLength = std::min(b.world.softeningLength, 0.01 * touching);
    b.pair(named(hole, "Black hole A"), named(hole, "Black hole B"), 20.0 * touching);
}

// An encounter is easiest to describe at its closest point. This takes the bodies from `first` on back in time from
// there, by running the simulation with every velocity turned round.
void rewind(Builder& b, std::size_t first, double seconds) {
    PhysicsWorld past;
    past.softeningLength = b.world.softeningLength;
    past.gravityScale = b.world.gravityScale;
    past.bodies.assign(b.world.bodies.begin() + static_cast<std::ptrdiff_t>(first), b.world.bodies.end());
    for (Body& body : past.bodies) body.velocity = -body.velocity;
    for (double left = seconds; left > 0.0;) {
        const double dt = std::min(left, Integrator::StableStep(past, seconds / 2000.0));
        Integrator::Step(past, dt);
        left -= dt;
    }
    for (std::size_t i = 0; i < past.bodies.size(); ++i) {
        b.world.bodies[first + i].position = past.bodies[i].position;
        b.world.bodies[first + i].velocity = -past.bodies[i].velocity;
    }
}

ObjectPreset probe(const char* name) {
    ObjectPreset p = named(catalog("Bennu"), name);
    p.type = CelestialType::Custom;
    p.modelingKind = ModelingKind::Approximate;
    p.massKg = 1000.0;
    p.densityKgM3 = 100.0;
    p.color = {0.55f, 1.0f, 0.75f, 1.0f};
    p.modelPath.clear();
    return p;
}

void threeBody(Builder& b) {
    const double unit = AU * b.params.scaleMultiplier;
    // Let go at rest, as in the original problem, they nearly touch, which no ordinary step size can follow.
    const double turning = 0.25 * std::sqrt(G * b.world.gravityScale * 0.2 * SOLAR_MASS / (unit * unit * unit));
    const struct { double mass, x, y; const char* name; } stars[] = {{0.6, 1.0, 3.0, "Mass 3"}, {0.8, -2.0, -1.0, "Mass 4"}, {1.0, 1.0, -1.0, "Mass 5"}};
    for (const auto& s : stars) {
        ObjectPreset star = named(catalog("Sirius B"), s.name);  // small enough to pass each other closely
        star.modelingKind = ModelingKind::Approximate;
        star.massKg = s.mass * SOLAR_MASS;
        b.add(star, {unit * glm::dvec3(s.x, s.y, 0.0), unit * turning * glm::dvec3(-s.y, s.x, 0.0)});
    }
}

void restrictedThreeBody(Builder& b) {
    static constexpr double kShare = 0.012277471, kStart = 0.994, kSpeed = -2.00158510637908252240537862224, kPeriod = 17.0652165601579625588917206249;  // Arenstorf, 1963
    const double distance = 3.844e8, d = distance * b.params.scaleMultiplier;
    ObjectPreset earth = catalog("Earth"), moon = catalog("Moon");
    moon.modelingKind = ModelingKind::Approximate;
    moon.massKg = earth.massKg * kShare / (1.0 - kShare);  // the orbit closes for this mass only, 1% above the Moon's
    b.world.softeningLength = std::min(b.world.softeningLength, 1.0);
    const std::size_t first = b.world.bodies.size();
    b.pair(earth, moon, distance);
    const double rate = std::sqrt(G * b.world.gravityScale * (earth.massKg + moon.massKg) / (d * d * d));
    b.add(probe("Probe"), {{kStart * d, 0.0, 0.0}, {0.0, (kSpeed + kStart) * rate * d, 0.0}});
    for (const double side : {1.0, -1.0}) {
        const glm::dvec3 at = d * glm::dvec3(0.5 - kShare, side * std::sqrt(0.75), 0.0);
        b.add(probe(side > 0.0 ? "Probe at L4" : "Probe at L5"), {at, rate * glm::dvec3(-at.y, at.x, 0.0)});
    }
    // The formula starts next to the Moon, where the smallest error grows fastest. Going on from there with great care
    // to a calmer place lets the probe keep to its path for almost two loops.
    PhysicsWorld later;
    later.softeningLength = b.world.softeningLength;
    later.gravityScale = b.world.gravityScale;
    later.bodies.assign(b.world.bodies.begin() + static_cast<std::ptrdiff_t>(first), b.world.bodies.end());
    for (double left = 0.17 * kPeriod / rate; left > 0.0;) {
        const double dt = std::min(left, Integrator::StableStep(later, 1.0e-4 * kPeriod / rate) / 16.0);
        Integrator::Step(later, dt, IntegratorType::RK4);
        left -= dt;
    }
    std::copy(later.bodies.begin(), later.bodies.end(), b.world.bodies.begin() + static_cast<std::ptrdiff_t>(first));
}

// The probe passes behind Jupiter, whose pull drags it along. Seen from Jupiter it only changes direction.
void slingshot(Builder& b) {
    const ObjectPreset star = catalog("Sun"), planet = catalog("Jupiter");
    const double scale = b.params.scaleMultiplier, g = G * b.world.gravityScale;
    const std::size_t first = b.world.bodies.size();
    b.pair(star, planet, 5.2 * AU);
    const Body jupiter = b.world.bodies.back();
    const double far = 8.2e3 / std::sqrt(scale), closest = 4.0e8 * scale, angle = 13.0 * kDegrees;
    const double speed = std::sqrt(far * far + 2.0 * g * planet.massKg / closest);
    const glm::dvec3 ahead(std::cos(angle), std::sin(angle), 0.0), behind(ahead.y, -ahead.x, 0.0);
    b.add(probe("Probe"), {jupiter.position + closest * behind, jupiter.velocity + speed * ahead});
    rewind(b, first, 1.3 * 365.25 * 86400.0 * std::pow(scale, 1.5));
}

void asteroidApproach(Builder& b) {
    const ObjectPreset earth = catalog("Earth");
    const double scale = b.params.scaleMultiplier, closest = 3.8e7 * scale, far = 5.9e3 / std::sqrt(scale);
    const std::size_t first = b.world.bodies.size();
    b.pair(earth, catalog("Moon"), 3.844e8);
    const Body planet = b.world.bodies[first];
    ObjectPreset rock = named(catalog("Bennu"), "Asteroid like Apophis");
    rock.modelingKind = ModelingKind::Approximate;
    rock.massKg = 6.1e10;
    rock.densityKgM3 = 2960.0;  // 340 m across
    rock.modelPath.clear();
    const double speed = std::sqrt(far * far + 2.0 * G * b.world.gravityScale * earth.massKg / closest);
    b.add(rock, {planet.position - glm::dvec3(closest, 0.0, 0.0), planet.velocity + glm::dvec3(0.0, speed, 0.0)});
    rewind(b, first, 0.85 * 86400.0 * std::pow(scale, 1.5));
}

void planetaryCollision(Builder& b) {
    ObjectPreset young = named(catalog("Earth"), "Young Earth"), theia = named(catalog("Mars"), "Theia");
    young.modelingKind = theia.modelingKind = ModelingKind::Approximate;
    young.massKg *= 0.9;
    young.color = {0.85f, 0.42f, 0.25f, 1.0f};
    theia.color = {0.65f, 0.55f, 0.5f, 1.0f};
    young.modelPath.clear();
    theia.modelPath.clear();
    const std::size_t first = b.world.bodies.size();
    const double touching = 1.001 * (ComputeRadiusFromMassDensity(young.massKg, young.densityKgM3) + ComputeRadiusFromMassDensity(theia.massKg, theia.densityKgM3));
    const double total = young.massKg + theia.massKg, speed = 1.05 * std::sqrt(2.0 * G * b.world.gravityScale * total / touching);
    const glm::dvec3 apart(touching, 0.0, 0.0), velocity = speed * std::sqrt(0.5) * glm::dvec3(-1.0, 1.0, 0.0);  // a 45 degree hit
    b.add(young, {-theia.massKg / total * apart, -theia.massKg / total * velocity});
    b.add(theia, {young.massKg / total * apart, young.massKg / total * velocity});
    rewind(b, first, 12.0 * 3600.0 * b.params.scaleMultiplier);
}

void orbitalInstability(Builder& b) {
    const Body star = b.add(named(catalog("Sun"), "Star"), kAtRest);
    ObjectPreset giant = catalog("Jupiter");
    giant.modelingKind = ModelingKind::Approximate;
    giant.modelPath.clear();
    // 2.5 mutual Hill radii apart. Two planets need 3.5 to be safe, and five need far more.
    const double q = 1.25 * std::cbrt(2.0 * giant.massKg / (3.0 * star.mass)), ratio = (1.0 + q) / (1.0 - q);
    double axis = AU;
    for (int i = 0; i < 5; ++i, axis *= ratio) {
        giant.name = std::string("Planet ") + static_cast<char>('b' + i);
        const float tint = 0.2f * static_cast<float>(i);
        giant.color = {0.95f - 0.6f * tint, 0.7f, 0.4f + 0.6f * tint, 1.0f};
        b.orbit(giant, star, axis, 0.0, 0.0, b.random.Angle(), scattered(b.random, 0.5));
    }
}

}

CustomSystemParams Sanitized(CustomSystemParams p) {
    const auto range = [](double& low, double& high, double least, double most) {
        low = std::isfinite(low) ? std::clamp(low, least, most) : least;
        high = std::isfinite(high) ? std::clamp(high, least, most) : most;
        if (low > high) std::swap(low, high);
    };
    const auto one = [](double& value, double least, double most, double standard) {
        value = std::isfinite(value) ? std::clamp(value, least, most) : standard;
    };
    p.stars = std::clamp(p.stars, 1, 3);
    p.planets = std::clamp(p.planets, 0, 20);
    p.moonsPerPlanet = std::clamp(p.moonsPerPlanet, 0, 5);
    range(p.minDistanceAu, p.maxDistanceAu, 0.05, 200.0);
    range(p.minMassEarths, p.maxMassEarths, 0.01, 4000.0);
    range(p.minEccentricity, p.maxEccentricity, 0.0, 0.8);
    one(p.maxInclinationDeg, 0.0, 90.0, 0.0);
    one(p.speedScale, 0.3, 1.6, 1.0);
    one(p.speedVariation, 0.0, 0.5, 0.0);
    return p;
}

std::vector<std::string> CustomSystemWarnings(const CustomSystemParams& params, uint32_t seed) {
    const CustomSystemParams p = Sanitized(params);
    Random random(seed);
    const CustomPlan plan = planCustom(p, random);
    std::vector<std::string> list;
    double mass = plan.stars[0].massKg;
    if (p.stars > 1) mass += plan.stars[1].massKg;
    int close = 0;
    for (std::size_t i = 1; i < plan.planets.size(); ++i) {
        const CustomPlanet &a = plan.planets[i - 1], &b = plan.planets[i];
        const double hill = 0.5 * (a.axisAu + b.axisAu) * std::cbrt((a.massKg + b.massKg) / (3.0 * mass));
        close += b.axisAu * (1.0 - b.eccentricity) - a.axisAu * (1.0 + a.eccentricity) < 8.0 * hill;
    }
    if (close > 0) {
        list.push_back(std::to_string(close) + (close == 1 ? " pair of neighbouring planets comes" : " pairs of neighbouring planets come") +
                       " close enough to throw each other off course. Use fewer or lighter planets, rounder orbits or a wider range.");
    }
    if (p.stars > 1 && p.planets > 0 && p.minDistanceAu * (1.0 - p.maxEccentricity) * AU < 4.0 * plan.pairDistance) {
        list.push_back("The inner planets come too close to the pair of stars. Move the nearest distance out.");
    }
    const double fastest = p.speedScale * (1.0 + p.speedVariation), slowest = p.speedScale * (1.0 - p.speedVariation);
    if (p.planets > 0 && fastest * fastest * (1.0 + p.maxEccentricity) >= 2.0) list.push_back("Some planets may be fast enough to escape.");
    if (p.planets > 0 && slowest < 0.6) list.push_back("Some planets are slow enough to fall close to the star.");
    return list;
}

void GenerateSystem(SystemPresetType type, const SystemGenParams& params, PhysicsWorld& world, VisualsMap& visuals) {
    if (!(params.scaleMultiplier > 0.0)) throw std::invalid_argument("scaleMultiplier must be positive");
    const std::size_t first = world.bodies.size();
    Builder b{params, world, visuals, Random(params.seed)};
    switch (type) {
        case SystemPresetType::SolarSystem: solarSystem(b); break;
        case SystemPresetType::ExoplanetSystem: exoplanetSystem(b); break;
        case SystemPresetType::BinaryStar: binaryStar(b); break;
        case SystemPresetType::TripleStarHierarchical: tripleStar(b); break;
        case SystemPresetType::FigureEightThreeBody: figureEight(b); break;
        case SystemPresetType::GasGiantMoonSystem: gasGiantMoons(b, params.seed % 2 == 0); break;
        case SystemPresetType::JupiterSystem: gasGiantMoons(b, true); break;
        case SystemPresetType::SaturnSystem: gasGiantMoons(b, false); break;
        case SystemPresetType::AsteroidBelt: asteroidBelt(b); break;
        case SystemPresetType::KuiperBelt: kuiperBelt(b); break;
        case SystemPresetType::OortCloud: oortCloud(b); break;
        case SystemPresetType::ThreeBody: threeBody(b); break;
        case SystemPresetType::RestrictedThreeBody: restrictedThreeBody(b); break;
        case SystemPresetType::Slingshot: slingshot(b); break;
        case SystemPresetType::AsteroidApproach: asteroidApproach(b); break;
        case SystemPresetType::PlanetaryCollision: planetaryCollision(b); break;
        case SystemPresetType::OrbitalInstability: orbitalInstability(b); break;
        case SystemPresetType::Custom: customSystem(b); break;
        case SystemPresetType::LagrangeTrojans: lagrangeTrojans(b); break;
        case SystemPresetType::LegacyThreeBody: legacyThreeBody(b); break;
        case SystemPresetType::LegacyEarthMoon: b.pair(catalog("Earth"), catalog("Moon"), 3844.0 * 1.0e5); break;
        case SystemPresetType::CompactBinary: compactBinary(b); break;
    }

    glm::dvec3 weighted{0.0, 0.0, 0.0};
    double mass = 0.0;
    for (std::size_t i = first; i < world.bodies.size(); ++i) {
        if (!world.bodies[i].affectsGravity) continue;
        weighted += world.bodies[i].mass * world.bodies[i].position;
        mass += world.bodies[i].mass;
    }
    const glm::dvec3 shift = params.origin - weighted / mass;
    for (std::size_t i = first; i < world.bodies.size(); ++i) world.bodies[i].position += shift;
    ZeroSystemMomentum(world);
}

}
