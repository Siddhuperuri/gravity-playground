#pragma once

#include <glm/vec2.hpp>
#include <vector>

#include "astronomy/CelestialTypes.hpp"
#include "physics/Body.hpp"
#include "rendering/Camera3D.hpp"
#include "rendering/Framebuffer.hpp"
#include "rendering/Shader.hpp"

namespace gravity {

// Radii are fractions of the view's height.
struct LensSource {
    glm::vec2 screenUV;  // (0, 0) is bottom-left
    float einsteinRadiusUV;
    float schwarzschildRadiusUV;
};

// Black holes that can affect the view, largest first, at most LensingPass::MAX_LENS_SOURCES.
// The real Einstein radius depends on distances along the line of sight, which a flat scene lacks, so it is
// set to three times the drawn horizon.
std::vector<LensSource> BuildLensSources(const std::vector<Body>& bodies, const VisualsMap& visuals, const Camera3D& camera);

// APPROXIMATE gravitational lensing: bends the finished picture with the point-lens equation. No light rays
// are traced and no spacetime curvature is computed.
class LensingPass {
public:
    static constexpr int MAX_LENS_SOURCES = 8;

    LensingPass();
    // Returns the picture to continue with: the scene itself, untouched, if there are no sources.
    const Framebuffer& Apply(const Framebuffer& scene, const std::vector<LensSource>& sources);

private:
    Shader shader_;
    Framebuffer target_{true};  // with depth, because black holes and their discs are drawn on top
    GlHandle<GlObject::VertexArray> emptyVao_;
};

}
