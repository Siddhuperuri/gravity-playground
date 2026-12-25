#pragma once

#include <algorithm>
#include <cstddef>
#include <glm/vec2.hpp>
#include <glm/vec4.hpp>
#include <vector>

#include "physics/Body.hpp"
#include "rendering/Camera3D.hpp"
#include "rendering/Shader.hpp"

namespace gravity {

// Uploaded to the GPU as is.
struct CircleInstance {
    glm::vec2 relPosPx;
    float radiusPx;
    glm::vec4 color;
    float glowIntensity;  // 0 for ordinary bodies; above about 1 the body blooms
    float depth = 0.0f;   // Camera3D::Depth of its nearest point
};

// minPixelRadius keeps distant bodies visible without touching body.radius.
inline CircleInstance MakeCircleInstance(const Body& body, const Camera3D& camera, glm::vec4 color,
                                         float glowIntensity = 0.0f, float minPixelRadius = 2.5f) {
    const Camera3D::Point p = camera.Project(body.position);
    const double radius = body.radius * camera.zoom;
    return {p.relPx, std::max(static_cast<float>(radius * p.scale), minPixelRadius), color, glowIntensity, camera.Depth(p.z + radius)};
}

class InstancedCircleRenderer {
public:
    InstancedCircleRenderer();
    void Draw(const std::vector<CircleInstance>& instances, const Camera3D& camera);  // one draw call

private:
    Shader shader_;
    GlHandle<GlObject::VertexArray> vao_;
    GlHandle<GlObject::Buffer> quad_;
    GlHandle<GlObject::Buffer> instances_;
    std::size_t capacityBytes_ = 0;
};

}
