#pragma once

#include <cstdint>
#include <glm/vec4.hpp>
#include <string>
#include <unordered_map>
#include <vector>

#include "physics/Body.hpp"

namespace gravity {

enum class CelestialType {
    Asteroid, Comet, Meteoroid, Moon, TerrestrialPlanet, GasGiant, IceGiant, DwarfPlanet,
    Star, RedGiant, Supergiant, WhiteDwarf, NeutronStar, Pulsar, Magnetar, BlackHole, Nebula, Custom
};

inline constexpr const char* kCelestialTypeIds[] = {  // in files: never rename
    "Asteroid", "Comet", "Meteoroid", "Moon", "TerrestrialPlanet", "GasGiant", "IceGiant", "DwarfPlanet", "Star",
    "RedGiant", "Supergiant", "WhiteDwarf", "NeutronStar", "Pulsar", "Magnetar", "BlackHole", "Nebula", "Custom"};
inline const char* CelestialTypeId(CelestialType type) { return kCelestialTypeIds[static_cast<int>(type)]; }

// How far to trust an object: measured values, rough or simplified ones, or decoration only.
enum class ModelingKind { Physical, Approximate, ProceduralVisual };

// Bodies hot and bright enough to push a comet's tail away.
constexpr bool IsLuminousStar(CelestialType type) {
    return type == CelestialType::Star || type == CelestialType::RedGiant ||
           type == CelestialType::Supergiant || type == CelestialType::WhiteDwarf;
}

// Collapsed objects that disrupt others and lose orbital energy to gravitational waves.
constexpr bool IsCompactObject(CelestialType type) {
    return type == CelestialType::NeutronStar || type == CelestialType::Pulsar || type == CelestialType::Magnetar ||
           type == CelestialType::BlackHole;
}

// Everything about a body that physics does not need, linked by bodyId.
struct CelestialVisuals {
    uint64_t bodyId = 0;
    std::string name;
    CelestialType type = CelestialType::Custom;
    ModelingKind modelingKind = ModelingKind::Approximate;
    glm::vec4 color{1.0f};
    float glowIntensity = 1.0f;  // 0 for bodies that only reflect light
    double temperatureK = 300.0;
    std::string modelPath;  // file name inside assets/models; empty if there is no model
    float axialTiltDeg = 0.0f;    // of the pole away from +z, towards -y
    float poleAzimuthDeg = 0.0f;  // turns the tilted pole around z
    float spinRateRadPerSec = 0.0f;  // real rate
    float spinAngleRad = 0.0f;       // what is drawn; see AdvanceSpin
    bool hasRings = false;
    float modelBodyFraction = 1.0f;  // body radius / model radius; below 1 if the model includes rings or a disc
    bool isParticle = false;  // one dot of many, such as belt asteroids or galaxy stars: drawn small, skipped by Tab
    bool hidden = false;      // not drawn, but still simulated
    bool locked = false;      // cannot be picked, moved, edited or deleted by hand
    std::string group;        // collection in the Outliner, such as the system it was made with
    uint64_t parentId = 0;    // the body it is filed under in the Outliner; 0 for none. Has no effect on physics.
    float visualScale = 1.0f;     // drawn size / real size
    // Only for bodies drawn as 3D models.
    glm::vec3 stretch{1.0f};      // of the model; z is along its poles
    float tint = 0.0f;            // how far color replaces the model's own colours, 0 to 1
    float emission = 0.0f;        // light of its own, on top of what a star gives it
    float lightIntensity = 1.0f;  // of a star, on the models around it
};

using VisualsMap = std::unordered_map<uint64_t, CelestialVisuals>;

std::vector<const Body*> LuminousStars(const std::vector<Body>& bodies, const VisualsMap& visuals);
const Body* NearestStar(const glm::dvec3& position, const std::vector<const Body*>& stars);  // nullptr if none

// Colour of a glowing body at this temperature, brightest channel 1.
glm::vec4 BlackbodyColor(double temperatureK);

// Smallest drawn radius, so that bodies stay visible from far away.
float MinPixelRadius(CelestialType type);

// Turns the drawn angle. The displayed speed is capped, because a pulsar at 30 turns per second, or any
// planet under time warp, would only flicker.
void AdvanceSpin(CelestialVisuals& visuals, double simSeconds, double realSeconds);

}
