#include "rendering/PhenomenaRenderer.hpp"

#include <GL/glew.h>

#include <algorithm>
#include <cmath>

#include "rendering/GlCheck.hpp"

namespace gravity {

PhenomenaRenderer::PhenomenaRenderer()
    : shader_(Shader::LoadFromFiles("phenomenon.vert", "phenomenon.frag")),
      emptyVao_(GlHandle<GlObject::VertexArray>::Create()) {}

void PhenomenaRenderer::Draw(const std::vector<PhenomenonInstance>& phenomena, const Camera3D& camera) {
    if (phenomena.empty()) return;
    shader_.Use();
    shader_.SetMat4("uProjection", camera.GetProjection());
    glBlendFunc(GL_SRC_ALPHA, GL_ONE);
    glBindVertexArray(emptyVao_.id());
    for (const PhenomenonInstance& p : phenomena) {
        const Camera3D::Point at = camera.Project(p.originM);
        if (!at.inFront) continue;
        const double radius = p.maxRadiusM * camera.zoom;
        // The jets lie in the xy plane, so they look shorter from the side. Round shapes look the same from everywhere.
        const glm::dvec3 jet = glm::dvec3(std::cos(p.jetAngleRad), std::sin(p.jetAngleRad), 0.0) * camera.axes();
        const double length = p.type == PhenomenonType::GammaRayBurst ? std::max(std::hypot(jet.x, jet.y), 0.25) : 1.0;
        shader_.SetVec2("uCenterPx", at.relPx);
        shader_.SetFloat("uDepth", camera.Depth(at.z + radius));  // its light reaches the viewer from the near side
        shader_.SetFloat("uHalfSizePx", std::max(static_cast<float>(radius * at.scale * length), 24.0f));  // never invisible
        shader_.SetFloat("uAngle", static_cast<float>(std::atan2(jet.y, jet.x)));
        shader_.SetFloat("uProgress", static_cast<float>(std::clamp(p.elapsedS / p.durationS, 0.0, 1.0)));
        shader_.SetInt("uType", static_cast<int>(p.type));
        shader_.SetVec4("uColor", p.color);
        shader_.SetFloat("uIntensity", p.intensity);
        GL_DRAW(glDrawArrays(GL_TRIANGLE_STRIP, 0, 4));
    }
    glBindVertexArray(0);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
}

}
