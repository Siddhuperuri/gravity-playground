#pragma once

#include <map>
#include <string>
#include <vector>

#include <glm/gtc/quaternion.hpp>
#include <glm/vec3.hpp>

#include "animation/Animation.hpp"
#include "export/Gltf.hpp"

namespace gravity {

struct BodySample {
    glm::dvec3 position{0.0, 0.0, 0.0}, velocity{0.0, 0.0, 0.0};  // m, m/s
    double mass = 0.0, radius = 0.0;                    // kg, m
    float spin = 0.0f, tiltDeg = 0.0f, azimuthDeg = 0.0f, scale = 1.0f, light = 1.0f;
    glm::vec3 stretch{1.0f};  // z along the poles; 1 for bodies without a model
    bool present = false;  // false before a body is born and after it is gone
};

glm::quat BodyTurn(const BodySample& sample);  // turns a model whose axis is +y the way the viewport shows it

struct ExportBody {
    Body first;             // as it first appears
    CelestialVisuals look;
    std::vector<BodySample> samples;   // one per exported frame
    std::vector<glm::vec4> colors;     // colour and glow, only if keyframes change them
};

struct ExportCamera {
    SceneCamera camera;
    std::vector<SceneCamera> samples;  // with keys applied and the tracked body added
};

// Everything the writers need, already simulated. One unit is a comfortable size for 3D programs, not a metre.
struct ExportScene {
    std::string title;
    int startFrame = 1, endFrame = 1, fps = 30;
    double secondsPerFrame = 1.0;       // simulated
    std::vector<int> frames;            // that were sampled
    std::vector<double> elapsed;        // s, of each
    std::vector<ExportBody> bodies;
    std::vector<ExportCamera> cameras;  // the first is the free view
    std::vector<CameraCut> cuts;        // by index into cameras
    std::vector<Marker> markers;
    std::map<std::string, ModelData> models;  // by file name
    double metresPerUnit = 1.0, metresPerPixel = 0.0;  // the latter 0 draws every body at its real size
    glm::dvec3 origin{0.0, 0.0, 0.0};        // m, what is at 0, 0, 0

    // In units: x right, y up, z towards the viewer.
    glm::dvec3 Place(std::size_t body, std::size_t sample) const;
    glm::dvec3 CameraPlace(const SceneCamera& camera) const;
    double CameraDistance(const SceneCamera& camera) const;  // to what it turns around
    double DrawnRadius(std::size_t body, std::size_t sample) const;
};

}
