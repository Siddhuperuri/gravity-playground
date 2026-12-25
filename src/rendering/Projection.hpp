#pragma once

#include "rendering/Camera3D.hpp"
#include "rendering/Shader.hpp"

namespace gravity {

// The uniforms of assets/shaders/project.glsl. The shader must be in use.
inline void SetProjection(const Shader& shader, const Camera3D& camera) {
    shader.SetMat4("uProjection", camera.GetProjection());
    shader.SetFloat("uEyePx", static_cast<float>(camera.EyeDistancePx()));
}

}
