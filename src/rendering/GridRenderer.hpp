#pragma once

#include <glm/vec4.hpp>
#include <vector>

#include "physics/Body.hpp"
#include "rendering/Camera3D.hpp"
#include "rendering/Shader.hpp"

namespace gravity {

struct GridSpacing {
    double step;      // m between minor lines; always a power of 10
    float minorFade;  // 0 to 1; minor lines reach full strength just as they become the major lines
};
GridSpacing ComputeGridSpacing(double zoom);

// One well per vec4: position from the centre in pixels, pull in pixels, Schwarzschild radius in pixels.
constexpr int kMaxGravityWells = 16;
std::vector<glm::vec4> ComputeGravityWells(const std::vector<Body>& bodies, const Camera3D& camera, const glm::dvec3& centre);

class GridRenderer {
public:
    bool deform = false;  // bend the grid towards massive bodies
    glm::vec4 color{0.35f, 0.55f, 0.9f, 0.35f};

    GridRenderer();
    void Draw(const std::vector<Body>& bodies, const Camera3D& camera);

private:
    Shader shader_;
    GlHandle<GlObject::VertexArray> vao_;
    GlHandle<GlObject::Buffer> lines_;
};

}
