#pragma once

#include <filesystem>
#include <memory>
#include <string>
#include <vector>

#include "astronomy/CelestialTypes.hpp"
#include "physics/Body.hpp"
#include "rendering/Camera3D.hpp"
#include "rendering/InstancedCircleRenderer.hpp"
#include "rendering/ModelManager.hpp"
#include "rendering/Shader.hpp"

namespace gravity {

// Draws bodies that are large enough on screen as 3D models and hands the rest over as circles.
class ModelRenderer {
public:
    static constexpr float kMinModelRadiusPx = 6.0f;
    // The circle fades out over the model up to this radius, so the switch does not pop.
    static constexpr float kFullModelRadiusPx = 9.0f;  // at the standard minimum; it scales with minRadiusPx

    float minRadiusPx = kMinModelRadiusPx;
    float textureBias = 0.0f;
    float particleSize = 1.0f, particleGlow = 1.0f;
    bool shadows = true;  // of bodies on each other, from the nearest star

    ModelRenderer();

    // Reads the file now, so the first zoom onto a body does not stall.
    void Preload(const CelestialVisuals& visuals);

    // The same without waiting, on another thread. Preload then finishes it.
    void Prepare(const std::string& modelPath) { models_.Prepare(folder_ / std::filesystem::u8path(modelPath)); }
    bool ready(const std::string& modelPath) const { return models_.ready(folder_ / std::filesystem::u8path(modelPath)); }

    // Needs a target with a cleared depth buffer. Appends to circles, from far to near; draw those afterwards.
    void Draw(const std::vector<Body>& bodies, const VisualsMap& visuals, const Camera3D& camera,
              std::vector<CircleInstance>& circles);

private:
    std::shared_ptr<Model3D> load(const std::string& modelPath);

    Shader shader_;
    ModelManager models_;
    std::filesystem::path folder_;
};

}
