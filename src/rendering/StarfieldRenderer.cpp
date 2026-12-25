#include "rendering/StarfieldRenderer.hpp"

#include <GL/glew.h>

#include "rendering/GlCheck.hpp"

namespace gravity {

StarfieldRenderer::StarfieldRenderer()
    : shader_(Shader::LoadFromFiles("fullscreen.vert", "starfield.frag")),
      emptyVao_(GlHandle<GlObject::VertexArray>::Create()) {}

void StarfieldRenderer::Draw(const Camera3D& camera, float scale) {
    shader_.Use();
    shader_.SetFloat("uScale", scale);
    shader_.SetVec2("uViewSize", {camera.viewportWidth, camera.viewportHeight});
    // Without perspective every pixel would look the same way, so the sky keeps that of an ordinary lens.
    shader_.SetFloat("uEyePx", static_cast<float>(camera.perspective ? camera.EyeDistancePx() : camera.viewportHeight * 50.0 / 24.0));
    shader_.SetMat4("uAxes", glm::mat4(glm::mat3(camera.axes())));
    glBindVertexArray(emptyVao_.id());
    GL_DRAW(glDrawArrays(GL_TRIANGLES, 0, 3));
    glBindVertexArray(0);
}

}
