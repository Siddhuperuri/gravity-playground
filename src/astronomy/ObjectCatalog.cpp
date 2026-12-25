#include "astronomy/ObjectCatalog.hpp"

#include <algorithm>
#include <cmath>
#include <glm/geometric.hpp>
#include <limits>

#include "physics/Constants.hpp"

namespace gravity {

std::vector<const Body*> LuminousStars(const std::vector<Body>& bodies, const VisualsMap& visuals) {
    std::vector<const Body*> stars;
    for (const Body& body : bodies) {
        const auto it = visuals.find(body.id);
        if (it != visuals.end() && IsLuminousStar(it->second.type)) stars.push_back(&body);
    }
    return stars;
}

const Body* NearestStar(const glm::dvec3& position, const std::vector<const Body*>& stars) {
    const Body* nearest = nullptr;
    double nearestDistance = std::numeric_limits<double>::infinity();
    for (const Body* star : stars) {
        const double distance = glm::length(position - star->position);
        if (distance < nearestDistance) {
            nearest = star;
            nearestDistance = distance;
        }
    }
    return nearest;
}

// Tanner Helland's fit to the blackbody colour curve.
glm::vec4 BlackbodyColor(double temperatureK) {
    const double t = std::clamp(temperatureK, 1000.0, 40000.0) / 100.0;
    const double r = t <= 66.0 ? 255.0 : 329.698727446 * std::pow(t - 60.0, -0.1332047592);
    const double g = t <= 66.0 ? 99.4708025861 * std::log(t) - 161.1195681661
                               : 288.1221695283 * std::pow(t - 60.0, -0.0755148492);
    const double b = t >= 66.0 ? 255.0 : t <= 19.0 ? 0.0 : 138.5177312231 * std::log(t - 10.0) - 305.0447927307;
    const auto channel = [](double value) { return static_cast<float>(std::clamp(value / 255.0, 0.0, 1.0)); };
    return {channel(r), channel(g), channel(b), 1.0f};
}

float MinPixelRadius(CelestialType type) {
    switch (type) {
        case CelestialType::Star:
        case CelestialType::RedGiant:
        case CelestialType::Supergiant: return 9.0f;
        case CelestialType::BlackHole: return 7.0f;
        case CelestialType::GasGiant:
        case CelestialType::IceGiant:
        case CelestialType::WhiteDwarf:
        case CelestialType::NeutronStar:
        case CelestialType::Pulsar:
        case CelestialType::Magnetar: return 5.0f;
        case CelestialType::TerrestrialPlanet: return 4.0f;
        default: return 2.5f;
    }
}

void AdvanceSpin(CelestialVisuals& visuals, double simSeconds, double realSeconds) {
    static constexpr double kMaxDisplayRate = 1.5;  // radians per real second
    const double limit = kMaxDisplayRate * realSeconds;
    const double turn = std::clamp(visuals.spinRateRadPerSec * simSeconds, -limit, limit);
    visuals.spinAngleRad = static_cast<float>(std::fmod(visuals.spinAngleRad + turn, 2.0 * PI));
}

namespace ObjectCatalog {
namespace {

constexpr double SOLAR_RADIUS = 6.957e8;  // m
constexpr double HOUR = 3600.0;
constexpr double DAY = 86400.0;

float spin(double periodSeconds) { return static_cast<float>(2.0 * PI / periodSeconds); }

// For objects whose radius is better known than their density.
double densityFor(double massKg, double radiusM) {
    return 3.0 * massKg / (4.0 * PI * radiusM * radiusM * radiusM);
}

// A black hole is given the size of its event horizon, 2GM/c^2.
double horizonDensity(double massKg) { return densityFor(massKg, SchwarzschildRadius(massKg)); }

double hawkingTemperature(double massKg) { return 6.17e-8 * SOLAR_MASS / massKg; }

std::vector<ObjectPreset> build() {
    using T = CelestialType;
    static constexpr auto Physical = ModelingKind::Physical;
    static constexpr auto Approximate = ModelingKind::Approximate;

    // name, category, type, kind, mass, density, colour, glow, temperature, model, tilt, spin
    // A tilt above 90 degrees means retrograde rotation.
    std::vector<ObjectPreset> list = {
        {"Sun", "Stars", T::Star, Physical, 1.989e30, 1408.0, {1.0f, 0.78f, 0.35f, 1.0f}, 1.8f, 5772.0,
         "Sun_1_1391000.glb", 7.25f, spin(25.05 * DAY)},
        {"BP Tauri", "Stars", T::Star, Approximate, 0.49 * SOLAR_MASS,
         densityFor(0.49 * SOLAR_MASS, 1.95 * SOLAR_RADIUS), {1.0f, 0.62f, 0.35f, 1.0f}, 5.0f, 4055.0,
         "", 0.0f, spin(7.6 * DAY)},  // young T Tauri star; BP Tauri.glb is a cutaway of its surroundings, not a globe
        {"Aldebaran", "Stars", T::RedGiant, Approximate, 1.16 * SOLAR_MASS,
         densityFor(1.16 * SOLAR_MASS, 45.1 * SOLAR_RADIUS), {1.0f, 0.5f, 0.22f, 1.0f}, 5.0f, 3900.0, "", 0.0f,
         spin(520.0 * DAY)},
        {"Betelgeuse", "Stars", T::Supergiant, Approximate, 16.5 * SOLAR_MASS,
         densityFor(16.5 * SOLAR_MASS, 764.0 * SOLAR_RADIUS), {1.0f, 0.36f, 0.16f, 1.0f}, 6.0f, 3600.0, "", 0.0f,
         spin(36.0 * 365.25 * DAY)},

        {"Mercury", "Planets", T::TerrestrialPlanet, Physical, 3.3011e23, 5427.0, {0.62f, 0.58f, 0.54f, 1.0f}, 0.0f,
         440.0, "Mercury_1_4878.glb", 0.034f, spin(1407.6 * HOUR)},
        {"Venus", "Planets", T::TerrestrialPlanet, Physical, 4.8675e24, 5243.0, {0.93f, 0.8f, 0.55f, 1.0f}, 0.0f,
         737.0, "Venus_1_12103.glb", 177.36f, spin(5832.5 * HOUR)},
        {"Earth", "Planets", T::TerrestrialPlanet, Physical, 5.97219e24, 5515.0, {0.3f, 0.65f, 1.0f, 1.0f}, 0.0f,
         288.0, "EarthClouds_1_12756.glb", 23.44f, spin(23.9345 * HOUR)},
        {"Mars", "Planets", T::TerrestrialPlanet, Physical, 6.4171e23, 3934.0, {0.95f, 0.45f, 0.25f, 1.0f}, 0.0f,
         210.0, "24881_Mars_1_6792.glb", 25.19f, spin(24.6229 * HOUR)},
        {"Jupiter", "Planets", T::GasGiant, Physical, 1.89813e27, 1326.0, {0.85f, 0.72f, 0.56f, 1.0f}, 0.0f, 165.0,
         "Jupiter_1_142984.glb", 3.13f, spin(9.925 * HOUR)},
        {"Saturn", "Planets", T::GasGiant, Physical, 5.6832e26, 687.0, {0.9f, 0.8f, 0.6f, 1.0f}, 0.0f, 134.0,
         "Saturn_1_120536.glb", 26.73f, spin(10.656 * HOUR), true, true, 0.429f},
        {"Uranus", "Planets", T::IceGiant, Physical, 8.6811e25, 1270.0, {0.62f, 0.85f, 0.88f, 1.0f}, 0.0f, 76.0,
         "Uranus_1_51118.glb", 97.77f, spin(17.24 * HOUR)},
        {"Neptune", "Planets", T::IceGiant, Physical, 1.02409e26, 1638.0, {0.35f, 0.5f, 0.95f, 1.0f}, 0.0f, 72.0,
         "Neptune_1_49528.glb", 28.32f, spin(16.11 * HOUR)},

        {"Moon", "Moons", T::Moon, Physical, 7.34767309e22, 3344.0, {0.75f, 0.74f, 0.72f, 1.0f}, 0.0f, 250.0,
         "Moon_NASA_LRO_15k_Grid_Small.glb", 6.68f, spin(655.72 * HOUR)},

        {"Pluto", "Dwarf Planets", T::DwarfPlanet, Physical, 1.303e22, 1854.0, {0.8f, 0.68f, 0.56f, 1.0f}, 0.0f, 44.0,
         "", 122.53f, spin(153.2935 * HOUR)},
        {"Ceres", "Dwarf Planets", T::DwarfPlanet, Physical, 9.3839e20, 2162.0, {0.55f, 0.53f, 0.5f, 1.0f}, 0.0f,
         168.0, "", 4.0f, spin(9.074 * HOUR)},

        {"Vesta", "Small Bodies", T::Asteroid, Physical, 2.590e20, 3456.0, {0.68f, 0.64f, 0.58f, 1.0f}, 0.0f, 200.0,
         "Vesta_1_100.glb", 29.0f, spin(5.342 * HOUR)},
        {"Bennu", "Small Bodies", T::Asteroid, Physical, 7.329e10, 1190.0, {0.42f, 0.42f, 0.44f, 1.0f}, 0.0f, 260.0,
         "Bennu_1_1.glb", 177.6f, spin(4.296 * HOUR)},
        {"Comet 67P", "Small Bodies", T::Comet, Physical, 9.982e12, 533.0, {0.6f, 0.75f, 0.85f, 1.0f}, 0.0f, 200.0,
         "esa_rosetta_-_comet_67p_3d_printable.glb", 52.0f, spin(12.4043 * HOUR)},
        {"Halley's Comet", "Small Bodies", T::Comet, Approximate, 2.2e14, 600.0, {0.65f, 0.85f, 0.95f, 1.0f}, 0.0f,
         200.0, "", 0.0f, spin(52.8 * HOUR)},
        {"Chelyabinsk Meteoroid", "Small Bodies", T::Meteoroid, Approximate, 1.2e7, 3300.0,
         {0.6f, 0.5f, 0.42f, 1.0f}, 0.0f, 280.0, "", 0.0f, 0.0f},

        {"Sirius B", "Compact Objects", T::WhiteDwarf, Physical, 1.018 * SOLAR_MASS,
         densityFor(1.018 * SOLAR_MASS, 5.84e6), {0.75f, 0.86f, 1.0f, 1.0f}, 7.0f, 25000.0, "", 0.0f, 0.0f},
        {"RX J1856.5-3754", "Compact Objects", T::NeutronStar, Approximate, 1.4 * SOLAR_MASS,
         densityFor(1.4 * SOLAR_MASS, 1.2e4), {0.65f, 0.75f, 1.0f, 1.0f}, 8.0f, 4.3e5, "", 0.0f, spin(7.055)},
        {"Crab Pulsar", "Compact Objects", T::Pulsar, Approximate, 1.4 * SOLAR_MASS,
         densityFor(1.4 * SOLAR_MASS, 1.2e4), {0.55f, 0.78f, 1.0f, 1.0f}, 8.0f, 1.6e6, "", 0.0f, spin(0.0335)},
        {"Magnetar SGR 1806-20", "Compact Objects", T::Magnetar, Approximate, 1.4 * SOLAR_MASS,
         densityFor(1.4 * SOLAR_MASS, 1.2e4), {0.85f, 0.55f, 1.0f, 1.0f}, 8.0f, 7.0e6, "", 0.0f, spin(7.55)},
        {"Stellar Black Hole", "Compact Objects", T::BlackHole, Approximate, 10.0 * SOLAR_MASS,
         horizonDensity(10.0 * SOLAR_MASS), {1.0f, 0.7f, 0.4f, 1.0f}, 0.0f, hawkingTemperature(10.0 * SOLAR_MASS),
         "black_hole.glb", 0.0f, 0.0f, true, false, 0.119f},
        {"Sagittarius A*", "Compact Objects", T::BlackHole, Approximate, 4.297e6 * SOLAR_MASS,
         horizonDensity(4.297e6 * SOLAR_MASS), {1.0f, 0.62f, 0.3f, 1.0f}, 0.0f,
         hawkingTemperature(4.297e6 * SOLAR_MASS), "black_hole.glb", 0.0f, 0.0f, true, false, 0.119f},

        // Decoration: about 2000 solar masses of gas in a 12 light-year radius, but it exerts no gravity.
        {"Orion-style Nebula", "Nebulae", T::Nebula, ModelingKind::ProceduralVisual, 2000.0 * SOLAR_MASS,
         densityFor(2000.0 * SOLAR_MASS, 1.135e17), {0.95f, 0.35f, 0.55f, 1.0f}, 0.0f, 10000.0, "", 0.0f, 0.0f,
         false},
    };
    return list;
}

}

const std::vector<ObjectPreset>& All() {
    static const std::vector<ObjectPreset> list = build();
    return list;
}

const ObjectPreset* Find(std::string_view name) {
    const auto it = std::find_if(All().begin(), All().end(), [name](const ObjectPreset& p) { return p.name == name; });
    return it == All().end() ? nullptr : &*it;
}

ObjectPreset MainSequenceStar(double solarMasses) {
    ObjectPreset star = *Find("Sun");
    star.name = "Star";
    star.modelingKind = ModelingKind::Approximate;
    star.massKg = solarMasses * SOLAR_MASS;
    star.densityKgM3 = densityFor(star.massKg, SOLAR_RADIUS * std::pow(solarMasses, 0.8));
    star.temperatureK = 5772.0 * std::pow(solarMasses, 0.55);
    star.color = BlackbodyColor(star.temperatureK);
    star.glowIntensity = 3.0f;
    star.modelPath.clear();  // the model shows the Sun's own surface
    return star;
}

Body MakeBody(const ObjectPreset& preset, glm::dvec3 position, glm::dvec3 velocity) {
    Body body;
    body.position = position;
    body.velocity = velocity;
    body.mass = preset.massKg;
    body.density = preset.densityKgM3;
    body.radius = ComputeRadiusFromMassDensity(preset.massKg, preset.densityKgM3);
    body.affectsGravity = preset.affectsGravity;
    body.isBlackHole = preset.type == CelestialType::BlackHole;
    body.collides = preset.type != CelestialType::Nebula;  // thin gas; it would absorb everything inside it
    return body;
}

void AssignModel(CelestialVisuals& visuals, const std::string& modelPath) {
    const auto it = std::find_if(All().begin(), All().end(), [&](const ObjectPreset& p) { return !modelPath.empty() && p.modelPath == modelPath; });
    visuals.modelPath = modelPath;
    visuals.modelBodyFraction = it == All().end() ? 1.0f : it->modelBodyFraction;
    visuals.hasRings = it != All().end() && it->hasRings;
}

CelestialVisuals MakeVisuals(const ObjectPreset& preset, uint64_t bodyId) {
    CelestialVisuals v;
    v.bodyId = bodyId;
    v.name = preset.name;
    v.type = preset.type;
    v.modelingKind = preset.modelingKind;
    v.color = preset.color;
    v.glowIntensity = preset.glowIntensity;
    v.temperatureK = preset.temperatureK;
    v.modelPath = preset.modelPath;
    v.axialTiltDeg = preset.axialTiltDeg;
    v.spinRateRadPerSec = preset.spinRateRadPerSec;
    v.hasRings = preset.hasRings;
    v.modelBodyFraction = preset.modelBodyFraction;
    return v;
}

}
}
