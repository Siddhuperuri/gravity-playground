#pragma once

#include "rendering/Camera3D.hpp"
#include "rendering/Shader.hpp"

namespace gravity {

// Decorative stars behind everything. They turn with the camera but never come closer.
class StarfieldRenderer {
public:
    StarfieldRenderer();
    void Draw(const Camera3D& camera, float scale = 1.0f);  // fills the bound target's viewport; call first

private:
    Shader shader_;
    GlHandle<GlObject::VertexArray> emptyVao_;
};

}
