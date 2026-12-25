#pragma once

#include <filesystem>
#include <glm/vec3.hpp>
#include <optional>
#include <string>
#include <vector>

#include "animation/Animation.hpp"
#include "astronomy/CelestialTypes.hpp"
#include "astronomy/PhenomenaManager.hpp"
#include "core/TimeStep.hpp"
#include "physics/PhysicsOptions.hpp"
#include "physics/PhysicsWorld.hpp"

namespace gravity {

// Everything needed to carry on exactly where a scene was left.
// How the free view is turned.
struct CameraAngles {
    double rotationDeg = 0.0, elevationDeg = 90.0;
    bool perspective = false;
};

struct SceneState {
    PhysicsWorld world;
    VisualsMap visuals;  // a body without an entry is collision debris
    std::vector<PhenomenonInstance> phenomena;
    TimeStep time;
    PhysicsOptions physics;
    glm::dvec3 cameraPosition{0.0, 0.0, 0.0};  // m
    double cameraZoom = 1.0e-9;           // pixels per metre
    CameraAngles cameraAngles;
    bool backgroundStars = true;
    AnimationClip animation;
};

// Scenes are JSON files, *.gplay.json. Nothing here throws on bad files: outError says what is wrong, in words
// meant for the user. Files may come from strangers, so every value is checked.
namespace SceneSerializer {

inline constexpr int kSchemaVersion = 2;  // 1 was flat: its positions have two numbers

std::string SerializeToJsonString(const SceneState& state);
std::optional<SceneState> DeserializeFromJsonString(const std::string& text, std::string& outError);

// Leaves an existing file alone if anything fails.
bool SaveToFile(const std::filesystem::path& path, const SceneState& state, std::string& outError);
std::optional<SceneState> LoadFromFile(const std::filesystem::path& path, std::string& outError);

// One row per body, SI units.
bool ExportToCSV(const std::filesystem::path& path, const PhysicsWorld& world, const VisualsMap& visuals, std::string& outError);

}
}
