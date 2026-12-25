#include "rendering/InstancedCircleRenderer.hpp"

#include <GL/glew.h>

#include <algorithm>
#include <cstddef>

#include "rendering/GlCheck.hpp"

namespace gravity {
namespace {

void instanceAttribute(GLuint index, GLint components, std::size_t offset) {
    glEnableVertexAttribArray(index);
    glVertexAttribPointer(index, components, GL_FLOAT, GL_FALSE, sizeof(CircleInstance),
                          reinterpret_cast<const void*>(offset));
    glVertexAttribDivisor(index, 1);
}

}

InstancedCircleRenderer::InstancedCircleRenderer()
    : shader_(Shader::LoadFromFiles("circle.vert", "circle.frag")),
      vao_(GlHandle<GlObject::VertexArray>::Create()),
      quad_(GlHandle<GlObject::Buffer>::Create()),
      instances_(GlHandle<GlObject::Buffer>::Create()) {
    glBindVertexArray(vao_.id());

    const float corners[] = {-1.0f, -1.0f, 1.0f, -1.0f, -1.0f, 1.0f, 1.0f, 1.0f};
    glBindBuffer(GL_ARRAY_BUFFER, quad_.id());
    glBufferData(GL_ARRAY_BUFFER, sizeof(corners), corners, GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, nullptr);

    glBindBuffer(GL_ARRAY_BUFFER, instances_.id());
    instanceAttribute(1, 2, offsetof(CircleInstance, relPosPx));
    instanceAttribute(2, 1, offsetof(CircleInstance, radiusPx));
    instanceAttribute(3, 4, offsetof(CircleInstance, color));
    instanceAttribute(4, 1, offsetof(CircleInstance, glowIntensity));
    instanceAttribute(5, 1, offsetof(CircleInstance, depth));
    glBindVertexArray(0);
}

void InstancedCircleRenderer::Draw(const std::vector<CircleInstance>& instances, const Camera3D& camera) {
    if (instances.empty()) return;
    // Asking for the same size without data lets the driver swap in idle memory, so the upload never waits
    // for a frame that is still being drawn.
    const std::size_t bytes = instances.size() * sizeof(CircleInstance);
    if (bytes > capacityBytes_) capacityBytes_ = std::max(bytes, 2 * capacityBytes_);
    glBindBuffer(GL_ARRAY_BUFFER, instances_.id());
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(capacityBytes_), nullptr, GL_STREAM_DRAW);
    glBufferSubData(GL_ARRAY_BUFFER, 0, static_cast<GLsizeiptr>(bytes), instances.data());

    shader_.Use();
    shader_.SetMat4("uProjection", camera.GetProjection());
    glBindVertexArray(vao_.id());
    GL_DRAW(glDrawArraysInstanced(GL_TRIANGLE_STRIP, 0, 4, static_cast<GLsizei>(instances.size())));
    glBindVertexArray(0);
}

}
