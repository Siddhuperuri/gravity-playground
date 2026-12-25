#pragma once

#include <glm/vec2.hpp>
#include <glm/vec4.hpp>
#include <vector>

#include "astronomy/CelestialTypes.hpp"
#include "physics/Body.hpp"
#include "rendering/Camera3D.hpp"
#include "rendering/Shader.hpp"

namespace gravity {

// False for types whose overlay replaces the plain circle.
constexpr bool DrawsAsCircle(CelestialType type) {
    return type != CelestialType::Nebula && type != CelestialType::BlackHole;
}

// Uploaded to the GPU as is.
struct OverlayInstance {
    enum Kind { Nebula, CometTail, PulsarBeams, MagneticField, BlackHole };  // matches overlay.frag

    glm::vec2 relPosPx;
    float halfSizePx;  // of the square that is drawn
    float radiusPx;    // of the body, as drawn
    float angle;       // radians; the local +x axis points along it
    float kind;
    glm::vec4 color;
    float param;  // nebula: noise seed; comet: dust tail bend
    float depth;  // Camera3D::Depth of the body's nearest point
};

// Overlays in drawing order. Reads the bodies and never changes them.
std::vector<OverlayInstance> BuildOverlays(const std::vector<Body>& bodies, const VisualsMap& visuals,
                                           const Camera3D& camera);

class CelestialOverlayRenderer {
public:
    CelestialOverlayRenderer();
    // Draw before the circles, so bodies appear on top of their own tails, beams and fields.
    void Draw(const std::vector<Body>& bodies, const VisualsMap& visuals, const Camera3D& camera);

private:
    Shader shader_;
    GlHandle<GlObject::VertexArray> vao_;
    GlHandle<GlObject::Buffer> quad_;
    GlHandle<GlObject::Buffer> instances_;
    GlHandle<GlObject::Texture> noise_;  // for the clouds; far cheaper than computing noise per pixel
};

}
