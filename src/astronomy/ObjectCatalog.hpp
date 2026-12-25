#pragma once

#include <cstdint>
#include <glm/vec3.hpp>
#include <glm/vec4.hpp>
#include <string>
#include <string_view>
#include <vector>

#include "astronomy/CelestialTypes.hpp"
#include "physics/Body.hpp"

namespace gravity {

struct ObjectPreset {
    std::string name;
    std::string category;  // heading for menus
    CelestialType type;
    ModelingKind modelingKind;
    double massKg;
    double densityKgM3;  // mean density; the radius is derived from it
    glm::vec4 color;
    float glowIntensity;
    double temperatureK;    // surface or effective; Hawking temperature for black holes
    std::string modelPath;  // file name inside assets/models
    float axialTiltDeg;
    float spinRateRadPerSec;
    bool affectsGravity = true;
    bool hasRings = false;
    float modelBodyFraction = 1.0f;
};

namespace ObjectCatalog {

const std::vector<ObjectPreset>& All();
const ObjectPreset* Find(std::string_view name);  // nullptr if there is no such preset

// An ordinary star of this mass, with size, temperature and colour from rough main-sequence scaling laws.
ObjectPreset MainSequenceStar(double solarMasses);

Body MakeBody(const ObjectPreset& preset, glm::dvec3 position = {0.0, 0.0, 0.0}, glm::dvec3 velocity = {0.0, 0.0, 0.0});
// Changes the 3D model (empty for none) together with the proportions that belong to it.
void AssignModel(CelestialVisuals& visuals, const std::string& modelPath);

CelestialVisuals MakeVisuals(const ObjectPreset& preset, uint64_t bodyId);

}
}
